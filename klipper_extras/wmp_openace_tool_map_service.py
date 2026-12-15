# SPDX-License-Identifier: GPL-3.0-or-later
"""WM+ request receipts for the public openACE atomic routing port."""
import copy
import json
import os
import re

try:
    from .wmp_openace_adapter import OpenAceAdapter
    from .wmp_request_store import write_json
    from .wmp_observation import copy_status
except ImportError:
    from wmp_openace_adapter import OpenAceAdapter
    from wmp_request_store import write_json
    from wmp_observation import copy_status


class ToolMapService:
    LIMIT = 128

    def __init__(self, owner):
        self.owner = owner
        self.ace = OpenAceAdapter(owner.printer, None)
        self.path = os.path.join(os.path.dirname(owner.profile_path), 'wmp_tool_maps.json')
        self.records, self.result, self.journal_error = {}, {}, ''
        try:
            with open(self.path) as stream:
                payload = stream.read(1048577)
            if len(payload) > 1048576:
                raise ValueError('Tool map journal is too large')
            saved = json.loads(payload)
            if (saved.get('version') != 1 or not isinstance(saved.get('records'), dict)
                    or len(saved['records']) > self.LIMIT):
                raise ValueError('Invalid tool map journal')
            for key, record in saved['records'].items():
                if key != self._key(record['session'], record['id']):
                    raise ValueError('Invalid tool map request identity')
                self._validate(record['request'])
                if (record['state'] not in ('pending', 'complete', 'refused', 'unknown')
                        or type(record.get('readback_allowed')) is not bool):
                    raise ValueError('Invalid tool map receipt')
                if record['state'] == 'pending':
                    record.update(state='unknown', readback_allowed=False,
                                  reason='Printer restarted during mapping save')
            self.records = saved['records']
            self.result = self.records[saved['latest']] if saved['latest'] else {}
        except FileNotFoundError:
            pass
        except (ValueError, KeyError, TypeError, AttributeError, OSError) as error:
            self.records, self.result, self.journal_error = {}, {}, str(error)
        gcode = owner.printer.lookup_object('gcode')
        gcode.register_command('WMP_TOOL_MAP_APPLY', self.command)
        gcode.register_command('WMP_TOOL_MAP_REFRESH', self.refresh_command)

    @staticmethod
    def _key(session, request_id):
        if not all(isinstance(value, str) and re.fullmatch(r'[A-Za-z0-9_-]{1,96}', value)
                   for value in (session, request_id)):
            raise ValueError('Invalid tool map request identity')
        return session + ':' + request_id

    @staticmethod
    def _validate(request):
        if (not isinstance(request, dict)
                or set(request) not in (
                    {'backend_session', 'config_revision', 'adopt'},
                    {'backend_session', 'config_revision', 'before', 'after'},
                    {'backend_session', 'config_revision', 'before', 'slots'},
                    {'backend_session', 'config_revision', 'before', 'slots', 'physical_before'},
                    {'backend_session', 'config_revision', 'before', 'slots', 'physical_before', 'registration'})
                or type(request['backend_session']) is not int
                or type(request['config_revision']) is not int or request['config_revision'] < 0):
            raise ValueError('Invalid tool map review context')
        if 'adopt' in request:
            candidate = request['adopt']
            if not isinstance(candidate, dict) or set(candidate) not in (
                    {'usb_serial', 'name', 'slots'}, {'usb_path', 'name', 'slots'}):
                raise ValueError('Invalid reviewed adoption')
            identity = candidate.get('usb_serial', candidate.get('usb_path'))
            name, slots = candidate['name'], candidate['slots']
            if (not isinstance(identity, str) or not 1 <= len(identity) <= 256
                    or not isinstance(name, str) or len(name.encode('utf-8')) > 64
                    or any(ord(char) < 32 or ord(char) == 127 for char in name)
                    or not isinstance(slots, list) or not 1 <= len(slots) <= 4):
                raise ValueError('Invalid reviewed unit settings')
            for index, row in enumerate(slots):
                if (not isinstance(row, dict) or set(row) != {'slot', 'head'}
                        or type(row['slot']) is not int or row['slot'] != index
                        or row['head'] not in (None, 'h0', 'h1', 'h2', 'h3')):
                    raise ValueError('Invalid reviewed adoption slots')
            return
        for table in (request['before'], request.get('after', {})):
            if not isinstance(table, dict) or len(table) > 256:
                raise ValueError('Invalid reviewed tool table')
            for tool, route in table.items():
                if (not isinstance(tool, str) or not re.fullmatch(r'0|[1-9][0-9]{0,5}', tool)
                        or not isinstance(route, dict) or set(route) != {'head', 'unit', 'slot'}
                        or route['head'] not in ('h0', 'h1', 'h2', 'h3')):
                    raise ValueError('Invalid reviewed tool route')
                if route['unit'] is None:
                    if route['slot'] is not None:
                        raise ValueError('Direct route cannot name a slot')
                elif (not isinstance(route['unit'], str)
                        or not re.fullmatch(r'[A-Za-z0-9_-]{1,64}', route['unit'])
                        or type(route['slot']) is not int or not 0 <= route['slot'] < 4):
                    raise ValueError('Invalid reviewed ACE source')
        if 'slots' in request:
            slots = request['slots']
            if not isinstance(slots, list) or not 1 <= len(slots) <= 4:
                raise ValueError('Invalid reviewed slot assignments')
            addresses = set()
            for row in slots:
                if (not isinstance(row, dict) or set(row) != {'head', 'unit', 'slot'}
                        or row['head'] not in (None, 'h0', 'h1', 'h2', 'h3')
                        or not isinstance(row['unit'], str)
                        or not re.fullmatch(r'[A-Za-z0-9_-]{1,64}', row['unit'])
                        or type(row['slot']) is not int or not 0 <= row['slot'] < 4):
                    raise ValueError('Invalid reviewed slot assignment')
                addresses.add((row['unit'], row['slot']))
            if len(addresses) != len(slots) or len({unit for unit, _ in addresses}) != 1:
                raise ValueError('Slot assignments must name distinct slots of one unit')
            if 'physical_before' in request:
                physical = request['physical_before']
                unit = slots[0]['unit']
                if (not isinstance(physical, dict)
                        or not set(physical) <= {'%s:%d' % (unit, i) for i in range(4)}
                        or not {'%s:%d' % address for address in addresses} <= set(physical)
                        or any(head not in (None, 'h0', 'h1', 'h2', 'h3') for head in physical.values())):
                    raise ValueError('Invalid reviewed physical assignments')
            if 'registration' in request:
                registration = request['registration']
                if (not isinstance(registration, dict) or set(registration) != {'field', 'value'}
                        or registration['field'] not in ('usb_serial', 'usb_path')
                        or not isinstance(registration['value'], str)
                        or not 1 <= len(registration['value']) <= 256):
                    raise ValueError('Invalid reviewed ACE registration')
        elif not request['before'] and not request['after']:
            raise ValueError('No slot assignments to save')

    def _persist(self):
        latest = self._key(self.result['session'], self.result['id']) if self.result else ''
        payload = dict(version=1, records=self.records, latest=latest)
        if len(json.dumps(payload)) > 1048576:
            raise ValueError('Tool map journal is too large')
        write_json(self.path, payload)

    def _finish(self, record, **fields):
        record.update(fields)
        try:
            self._persist()
        except (ValueError, OSError) as error:
            self.journal_error = str(error)
            record.update(state='unknown', reason='Could not persist mapping result: ' + str(error))
        return copy.deepcopy(record)

    def status(self):
        unresolved = any(r['state'] == 'pending' for r in self.records.values())
        return dict(tool_map_protocol=1,
                    tool_map_available=self.ace.tool_maps_available and not unresolved,
                    slot_assignment_available=self.ace.slot_assignments_available and not unresolved,
                    atomic_adoption_available=self.ace.unit_adoption_available and not unresolved,
                    tool_map_operation=copy_status(self.result))  # JSON record; read 4x/s (WM-75)

    def submit(self, session, request_id, request):
        key = self._key(session, request_id)
        self._validate(request)
        if key in self.records:
            record = self.records[key]
            if record['request'] != request:
                raise ValueError('Mapping request identity was reused for a different edit')
            return copy.deepcopy(record)
        if any(r['state'] == 'pending' for r in self.records.values()):
            raise ValueError('Resolve the previous mapping save before another edit')
        if len(self.records) >= self.LIMIT:
            self.records = {k: r for k, r in self.records.items() if r['session'] == session}
            if len(self.records) >= self.LIMIT:
                raise ValueError('Mapping receipt capacity reached; restart before another edit')
        record = dict(session=session, id=request_id, request=copy.deepcopy(request),
                      state='pending', reason='Saving slot assignments', readback_allowed=False)
        self.records[key] = self.result = record
        try:
            self._persist()
            self.journal_error = ''
        except (ValueError, OSError) as error:
            self.journal_error = str(error)
            record.update(state='refused', reason='Could not record mapping request: ' + str(error))
            return copy.deepcopy(record)
        try:
            if self.owner.printer.lookup_object('AFC', None) is not None:
                raise ValueError('Another manager owns filament settings')
            snapshot = self.ace.tool_map_snapshot()
            if 'adopt' in request:
                result = self.ace.adopt_unit(request['backend_session'], request['config_revision'],
                                             request['adopt'])
            elif 'slots' in request:
                result = self._apply_slots(request, snapshot)
            else:
                if snapshot['table'] != request['before']:
                    raise ValueError('Tool map changed; review current assignments.')
                result = self._apply_routes(request)
        except (ValueError, AttributeError, TypeError) as error:
            return self._finish(record, state='refused', reason=str(error))
        state = {'committed': 'complete', 'refused': 'refused', 'unknown': 'unknown'}[result['state']]
        # Persist the distinction before permitting reconciliation. If the
        # process dies before this write, the original conservative receipt
        # survives and cannot turn storage uncertainty into success.
        fields = dict(state=state, reason=result['reason'],
                      config_revision=result['config_revision'],
                      readback_allowed='after' in request and not result['reply_received'])
        if state == 'refused' and result.get('code'):
            fields['code'] = result['code']
        if 'unit' in result:
            fields['unit'] = result['unit']
            fields['detail'] = result.get('detail', '')
        return self._finish(record, **fields)

    def _apply_slots(self, request, snapshot):
        session, revision = request['backend_session'], request['config_revision']
        if session != snapshot['session']:
            raise ValueError('Printer session changed; review current assignments.')
        slots = request['slots']
        baseline = request.get('physical_before')
        unit = slots[0]['unit']
        registration = request.get('registration')

        def matches(candidate_revision):
            return baseline is not None and registration is not None and self.ace.physical_assignment_snapshot(unit, registration) == (
                session, candidate_revision, baseline)

        if snapshot['config_revision'] != revision:
            current = snapshot['config_revision']
            if current <= revision or not matches(current):
                raise ValueError('Slot assignments changed; review current assignments.')
            # The first request has not reached openACE. Admit it against the
            # current revision only when every reviewed physical slot agrees.
            return self.ace.apply_slot_assignments(session, current, slots)

        if snapshot['table'] != request['before']:
            raise ValueError('Tool map changed; review current assignments.')
        result = self.ace.apply_slot_assignments(session, revision, slots)
        if result.get('code') == 'stale_revision':
            current = result['config_revision']
            if current > revision and matches(current):
                return self.ace.apply_slot_assignments(session, current, slots)
        return result

    def _apply_routes(self, request):
        # Compute the complete delta from the reviewed tables. No sequential
        # MAP/UNMAP commands, and no frontend rollback after a partial save.
        changes = []
        for tool in sorted(set(request['before']) | set(request['after']), key=int):
            if tool not in request['after']:
                changes.append(dict(tool=int(tool), remove=True))
            elif request['before'].get(tool) != request['after'][tool]:
                changes.append(dict(tool=int(tool), **request['after'][tool]))
        if not changes:
            # A new deliberate review may reaffirm the current table after
            # a storage repair. It does not settle an older unknown request.
            changes = [dict(tool=int(tool), **route)
                       for tool, route in sorted(request['after'].items(), key=lambda item: int(item[0]))]
        return self.ace.apply_tool_map(request['backend_session'], request['config_revision'], changes)

    def refresh(self, session, request_id):
        key = self._key(session, request_id)
        if key not in self.records:
            raise ValueError('Mapping request receipt is unavailable')
        record = self.records[key]
        self.result = record
        if record['state'] != 'unknown' or not record['readback_allowed']:
            return copy.deepcopy(record)
        snapshot = self.ace.tool_map_snapshot()
        request = record['request']
        if (snapshot['session'] == request['backend_session']
                and snapshot['config_revision'] > request['config_revision']
                and snapshot['table'] == request.get('after')):
            return self._finish(record, state='complete', reason='Reviewed assignments confirmed by readback',
                                config_revision=snapshot['config_revision'])
        return copy.deepcopy(record)

    def command(self, gcmd):
        try:
            encoded = gcmd.get('REQUEST')
            if len(encoded) > 65536 or not re.fullmatch(r'[0-9a-fA-F]+', encoded):
                raise ValueError('Invalid mapping request payload')
            request = json.loads(bytes.fromhex(encoded).decode('utf-8'))
            result = self.submit(gcmd.get('SESSION'), gcmd.get('ID'), request)
        except (ValueError, UnicodeError) as error:
            raise gcmd.error(str(error))
        gcmd.respond_info('Tool map %s: %s' % (result['id'], result['state']))

    def refresh_command(self, gcmd):
        try:
            result = self.refresh(gcmd.get('SESSION'), gcmd.get('ID'))
        except ValueError as error:
            raise gcmd.error(str(error))
        gcmd.respond_info('Tool map %s: %s' % (result['id'], result['state']))
