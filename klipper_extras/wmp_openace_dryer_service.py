# SPDX-License-Identifier: GPL-3.0-or-later
"""WM reactor endpoints for the public per-unit openACE dryer port."""
import copy
import re
import uuid
try:
    from .wmp_openace_adapter import openace_status, openace_screen_context
except ImportError:
    from wmp_openace_adapter import openace_status, openace_screen_context


class DryerService:
    def __init__(self, owner):
        self.owner = owner
        self.latest = {}

    def _api(self):
        host = self.owner.printer.lookup_object('openace', None)
        api = getattr(host, 'dryers', None)
        if api is None or not all(callable(getattr(api, name, None))
                                  for name in ('start', 'stop', 'lookup', 'status')):
            raise ValueError('Installed openACE does not provide dryer control')
        return api

    @staticmethod
    def _text(value):
        if not isinstance(value, str) or not re.fullmatch(r'[A-Za-z0-9_-]{1,96}', value):
            raise ValueError('Invalid dryer request identity')
        return value

    @staticmethod
    def _receipt(raw, record):
        if (not isinstance(raw, dict)
                or raw.get('state') not in ('pending', 'acknowledged', 'refused', 'unknown')):
            raise ValueError('The dryer did not answer.')
        result = copy.deepcopy(raw)
        if not isinstance(result.get('reason'), str):
            result['reason'] = ''
        return result

    def _observe(self, unit):
        value = self._api().status(unit)
        if (not isinstance(value, dict) or value.get('unit') != unit
                or type(value.get('session')) is not int
                or type(value.get('connected')) is not bool
                or type(value.get('supported')) is not bool):
            raise ValueError('Dryer status is unavailable')
        return copy.deepcopy(value)

    def _refresh(self, record):
        if record.get('result', {}).get('state') not in ('pending', 'unknown'):
            return
        try:
            raw = self._api().lookup(record['request_id'])
            if raw is None:
                raise ValueError('The dryer did not answer.')
            record['result'] = self._receipt(raw, record)
        except Exception as error:
            record['result'] = dict(state='unknown', reason=str(error))

    def screen_status(self, now, lifetime):
        """Use owner-published observations when the installed openACE exposes them."""
        publication = self.owner.printer.lookup_object('openace_dryer_state', None)
        if publication is None:
            observed = self.status()
            for row in observed['dryers'].values():
                row.pop('sample_age_s', None)
            return observed
        state = publication.get_status(now)
        rows = state.get('dryers') if isinstance(state, dict) else None
        if (not isinstance(lifetime, str) or not lifetime or not isinstance(rows, dict)
                or state.get('session_id') != lifetime):
            rows = {}
        return dict(dryers=rows, dryer_operations=self._operations())

    def _operations(self):
        for record in self.latest.values():
            self._refresh(record)
        return copy.deepcopy(self.latest)

    def status(self):
        """Read only. Command acknowledgements never replace device observations."""
        units = {}
        try:
            self._api()  # Older owners have no dryer observations to enumerate.
            now = self.owner.printer.get_reactor().monotonic()
            compact = openace_screen_context(self.owner.printer)
            registered = compact['units'] if compact is not None else openace_status(
                self.owner.printer, now, publication=True, read_only=True).get('units', [])
            for unit in registered:
                key = unit.get('id') if isinstance(unit, dict) else unit
                if not isinstance(key, str):
                    continue
                try:
                    units[key] = self._observe(key)
                except Exception as error:
                    units[key] = dict(unit=key, supported=False, connected=False,
                                      state='unknown', reason=str(error))
            return dict(dryers=units, dryer_operations=self._operations())
        except Exception:
            return dict(dryers=units, dryer_operations=copy.deepcopy(self.latest))

    def handle(self, web_request, action):
        """Start or stop one unit's dryer.

        ``session``, ``id`` and ``unit_session`` are accepted from older
        screens and not checked. Stop is always forwarded.
        """
        try:
            session = web_request.get_str('session', self.owner.session_id)
            request_id = web_request.get_str('id', '')
            if not re.fullmatch(r'[A-Za-z0-9_-]{1,96}', request_id or ''):
                request_id = uuid.uuid4().hex
            unit = self._text(web_request.get_str('unit'))
            request = dict(session=session, id=request_id, unit=unit,
                           unit_session=web_request.get_int('unit_session', 0), action=action)
            if action == 'start':
                request.update(temperature_c=web_request.get_int('temperature_c'),
                               duration_minutes=web_request.get_int('duration_minutes'))
                status = self._observe(unit)
                if not status['connected'] or not status['supported']:
                    raise ValueError('This ACE is disconnected or has no dryer.')
                limits = status['limits']
                if (not limits['minimum_c'] <= request['temperature_c'] <= limits['maximum_c']
                        or not 1 <= request['duration_minutes'] <= limits['maximum_minutes']):
                    raise ValueError('Choose dryer settings within the supported limits')
            public_id = 'wm-dryer-' + uuid.uuid4().hex
            record = dict(request, request_id=public_id, request=copy.deepcopy(request),
                          result=dict(state='pending', reason=''))
            self.latest[unit] = record
            try:
                api = self._api()
                raw = (api.start(request_id=public_id, unit=unit,
                       temperature_c=request['temperature_c'], duration_minutes=request['duration_minutes'])
                       if action == 'start' else api.stop(request_id=public_id, unit=unit))
                record['result'] = self._receipt(raw, record)
            except Exception as error:
                record['result'] = dict(state='pending', reason=str(error))
                self._refresh(record)
            web_request.send(copy.deepcopy(record))
        except Exception as error:
            raise web_request.error(str(error))

    def handle_start(self, web_request):
        self.handle(web_request, 'start')

    def handle_stop(self, web_request):
        self.handle(web_request, 'stop')
