# SPDX-License-Identifier: GPL-3.0-or-later
"""Public openACE print cancellation adapter and correlated receipt handling."""
import copy
import hashlib
import re
import uuid

class OpenACEPrintCancellation:
    """Reactor-only consumer of the public print_control port.

    The displayed opaque context is the authority. Never reconstruct it from a
    filename, acquire the G-code mutex, or dispatch a physical cancel fallback.
    """
    def __init__(self, owner):
        self.owner = owner
        self.latest = {}

    def api(self):
        host = self.owner.printer.lookup_object('openace', None)
        api = getattr(host, 'print_control', None)
        if api is None or not all(callable(getattr(api, name, None))
                                  for name in ('status', 'cancel', 'lookup')):
            raise ValueError('Installed openACE does not provide print cancellation')
        return api

    def observation(self):
        raw = self.api().status()
        if (not isinstance(raw, dict) or type(raw.get('active')) is not bool
                or not isinstance(raw.get('context'), str) or not raw['context']
                or len(raw['context']) > 4096 or not isinstance(raw.get('state'), str)):
            raise ValueError('Print cancellation context is unavailable')
        return copy.deepcopy(raw)

    @staticmethod
    def accept(record, raw):
        if (not isinstance(raw, dict) or raw.get('request_id') != record['request_id']
                or raw.get('context') != record['context']
                or raw.get('state') not in ('pending', 'dispatching', 'complete',
                                          'held', 'superseded', 'failed', 'no_op')
                or not isinstance(raw.get('reason'), str)):
            raise ValueError('Print cancellation receipt does not match the selected print')
        record['owner_result'] = copy.deepcopy(raw)
        # Retain the public state exactly; the native panel displays its reason.
        record['state'] = raw['state']
        record['message'] = raw['reason'] or {
            'pending': 'Cancellation requested', 'dispatching': 'Cancelling print',
            'complete': 'Print cancelled', 'held': 'Cancellation held; resolve the reported stop condition',
            'superseded': 'Print changed; replacement print was not cancelled',
            'failed': 'Cancellation failed; do not repeat automatically',
            'no_op': 'No active print to cancel'}[raw['state']]

    def refresh(self, record):
        if record.get('state') not in ('pending', 'dispatching', 'unknown'):
            return
        try:
            self.accept(record, self.api().lookup(record['request_id']))
        except Exception as error:
            record.update(state='unknown', message=str(error))

    def status(self):
        try:
            control = self.observation()
            control['protocol'] = 1
        except Exception as error:
            control = dict(protocol=0, active=False, reason=str(error))
        if self.latest:
            self.refresh(self.latest)
        return dict(openace_print_control=control,
                    openace_print_cancel=copy.deepcopy(self.latest))

    def request(self, web_request):
        """Identity fields are optional and never checked against the print."""
        request_id = web_request.get_str('id', '')
        if not re.fullmatch(r'[A-Za-z0-9_-]{1,96}', request_id or ''):
            request_id = 'cancel_' + uuid.uuid4().hex
        return dict(id=request_id, session=web_request.get_str('session', self.owner.session_id),
                    file=web_request.get_str('file', ''), context=web_request.get_str('context', ''))

    def review(self, web_request):
        """Compatibility echo for screens that still ask before cancelling."""
        request = self.request(web_request)
        request['token'] = uuid.uuid4().hex
        web_request.send(dict(request=copy.deepcopy(request)))

    def cancel(self, web_request):
        """Ask openACE to cancel the print that is active now."""
        request = self.request(web_request)
        request['token'] = web_request.get_str('token', '')
        context = request['context']
        try:
            context = self.observation()['context']
        except Exception:
            pass
        record = dict(request, context=context, state='pending', message='Cancellation requested',
                      request_id='wm-cancel-' + hashlib.sha256(
                          (request['session'] + ':' + request['id']).encode()).hexdigest())
        self.latest = record
        try:
            self.accept(record, self.api().cancel(request_id=record['request_id'], context=context))
        except Exception as error:
            record.update(state='unknown', message=str(error))
            self.refresh(record)
        web_request.send(copy.deepcopy(record))
