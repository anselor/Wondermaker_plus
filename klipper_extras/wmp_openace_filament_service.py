# SPDX-License-Identifier: GPL-3.0-or-later
"""Forward screen Load/Unload presses to the public openACE filament service.

openACE owns the physical work and its own records. WM+ keeps the current
request in memory so the screen can show progress, Stop and Continue. Nothing
is saved or restored across a restart, and older screens' session, id, token
and continuation fields are accepted without being checked.
"""
import copy
import hashlib
import json
import logging
import uuid

try:
    from .wmp_printer_motion import PausedHeadState
except ImportError:
    from wmp_printer_motion import PausedHeadState


class FilamentCommandContext:
    """Live printer checks before openACE moves filament."""
    def __init__(self, owner, request_key=None):
        self.owner, self.printer = owner, owner.printer
        self.request_key = request_key
        now = self.printer.get_reactor().monotonic()
        self.paused = (PausedHeadState(self.printer)
                       if self.printer.lookup_object('print_stats').get_status(now).get('state') == 'paused'
                       else None)
        self.check()

    def check(self, locked=False):
        owner, printer = self.owner, self.printer
        now = printer.get_reactor().monotonic()
        sd = printer.lookup_object('virtual_sdcard')
        if printer.is_shutdown() or getattr(printer, 'quick_stop_flag', False):
            raise ValueError('The printer is stopped. Restart it before loading or unloading.')
        if printer.lookup_object('AFC', None) is not None:
            raise ValueError('AFC owns filament service; use its controls.')
        if sd.is_active() or sd.is_cmd_from_sd():
            raise ValueError('A print is running. Pause it before loading or unloading.')
        if owner._print_cancel_active():
            raise ValueError('The print is being cancelled. Wait for it to stop.')
        if owner._recovery_attempt_active():
            raise ValueError('A saved print is being continued. Wait for it to finish.')
        if owner._identification_pending(now):
            raise ValueError('Head identification is running. Wait for it to finish.')
        for operation, text in ((owner.filament_operation, 'Load or Unload'),
                                (owner.toolhead_operation, 'the head change'),
                                (owner._extruder_service.result, 'the extrusion')):
            if operation.get('state') in ('pending', 'running'):
                raise ValueError('Wait for %s to finish.' % text)
        if self.paused is not None:
            self.paused.check()
        elif not owner._idle_for_filament_settings(now, filament_request=self.request_key):
            raise ValueError(getattr(owner, '_idle_settings_refusal', '')
                             or 'Load and Unload are available when the printer is idle or paused.')


class FilamentService:
    def __init__(self, owner, adapter, capture_context=None):
        self.owner, self.adapter = owner, adapter
        self.capture_context = capture_context
        self.records, self.current = {}, None
        # Kept for status compatibility; no journal exists any more.
        self.journal_error = ''
        self._reviews = {}

    # Status ---------------------------------------------------------------

    def screen_record(self):
        """Borrow the current record for synchronous ScreenState publication."""
        return self.records.get(self.current, {})

    def status(self):
        return copy.deepcopy(self.screen_record())

    def unresolved(self, except_key=None):
        """True only while a Load/Unload from this process is running now."""
        return any(key != except_key and record['state'] in ('running', 'waiting')
                   for key, record in self.records.items())

    # Endpoints ------------------------------------------------------------

    @staticmethod
    def _request(web_request):
        def text(name, default=''):
            try:
                value = web_request.get_str(name, default)
            except Exception:
                value = default
            return value if isinstance(value, str) else default
        session = text('session') or 'screen'
        request_id = text('id') or uuid.uuid4().hex
        return session, request_id, text('head'), text('action')

    def handle_review(self, web_request):
        try:
            session, request_id, head, action = self._request(web_request)
            source = web_request.get('source', None, types=(str, type(None)))
            web_request.send(self.review(session, request_id, head, action, source))
        except Exception as error:
            raise web_request.error(str(error))

    def handle_refresh(self, web_request):
        try:
            session, request_id, head, unused = self._request(web_request)
            web_request.send(self.refresh(session, request_id, head))
        except Exception as error:
            raise web_request.error(str(error))

    def handle_recover(self, web_request):
        """Older screens offered recovery after a restart; nothing needs it now."""
        record = self.screen_record()
        if record and record['state'] not in ('running', 'waiting'):
            record.update(state='recovered', reason='Ready for a new Load or Unload.')
        web_request.send(copy.deepcopy(record))

    def handle_cancel(self, web_request):
        # Independent control transport: never acquire the G-code mutex here.
        try:
            web_request.send(self.cancel())
        except Exception as error:
            raise web_request.error(str(error))

    def handle_submit(self, web_request):
        """Run the pressed Load/Unload on the reactor; the token is not checked."""
        try:
            session, request_id, head, action = self._request(web_request)
            def dispatch(callback):
                def execute(eventtime):
                    try:
                        with self.owner.printer.lookup_object('gcode').get_mutex():
                            callback()
                    except Exception as error:
                        record = self.records.get(session + ':' + request_id)
                        if record is not None and record['state'] == 'running' and record.get('result') is None:
                            record.update(state='refused', reason=str(error))
                        logging.exception('WM+ Load/Unload execution failed')
                self.owner.printer.get_reactor().register_callback(execute)
            web_request.send(self.submit_review(session, request_id, head, action, dispatch=dispatch))
        except Exception as error:
            raise web_request.error(str(error))

    def handle_continue(self, web_request):
        """Forward the person's Continue press to openACE's current prompt."""
        try:
            session, request_id, head, unused = self._request(web_request)
            continuation_id = web_request.get_str('continuation_id', '') or uuid.uuid4().hex
            record = self._record(session, request_id)
            if not record:
                raise ValueError('Nothing is waiting for you to continue.')
            def execute(eventtime):
                try:
                    with self.owner.printer.lookup_object('gcode').get_mutex():
                        self.continue_operation(session, request_id, head, continuation_id)
                except Exception as error:
                    record['reason'] = str(error)
                    logging.exception('WM+ filament continuation failed')
            self.owner.printer.get_reactor().register_callback(execute)
            web_request.send(copy.deepcopy(record))
        except Exception as error:
            raise web_request.error(str(error))

    # Operations -----------------------------------------------------------

    def _record(self, session=None, request_id=None, head=None):
        return self.records.get('%s:%s' % (session, request_id)) or self.screen_record()

    @staticmethod
    def _review_token(review):
        return hashlib.sha256(json.dumps(review, sort_keys=True, allow_nan=False,
                                         separators=(',', ':')).encode()).hexdigest()

    def review(self, session, request_id, head, action, source=None):
        """Describe what openACE would do; nothing is reserved."""
        if head not in ('h0', 'h1', 'h2', 'h3') or action not in ('load', 'unload'):
            raise ValueError('Select a head and Load or Unload.')
        prepared = self.adapter.prepare_filament(session, request_id, head, action, source)
        self._reviews = {session + ':' + request_id: prepared}
        plan = prepared[2]
        return dict(plan=copy.deepcopy(plan), token=self._review_token(plan))

    def submit_review(self, session, request_id, head, action, token=None, dispatch=None, before_execute=None):
        if head not in ('h0', 'h1', 'h2', 'h3') or action not in ('load', 'unload'):
            raise ValueError('Select a head and Load or Unload.')
        key = session + ':' + request_id
        if self.unresolved(except_key=key):
            raise ValueError('Wait for the running Load or Unload to finish.')
        existing = self.records.get(key)
        if existing is not None and existing['state'] in ('running', 'waiting'):
            return copy.deepcopy(existing)
        context = self.capture_context(session, request_id) if self.capture_context is not None else None
        prepared = self._reviews.pop(key, None)
        if prepared is None or (prepared[1].head, prepared[1].action) != (head, action):
            source = getattr(prepared[1], 'source', None) if prepared is not None else None
            prepared = self.adapter.prepare_filament(session, request_id, head, action, source)
        def check():
            if before_execute is not None:
                before_execute()
            if context is not None:
                context.check(locked=True)
        return self.submit(prepared, dispatch=dispatch, before_execute=check)

    def submit(self, prepared, dispatch=None, before_execute=None):
        """Record the request, then run it (on ``dispatch`` when given)."""
        _, request, review = prepared
        key = request.client_session + ':' + request.request_id
        if not review.get('allowed'):
            raise ValueError(review.get('reason') or 'openACE cannot run this Load or Unload now.')
        record = dict(session=request.client_session, id=request.request_id, head=request.head,
            action=request.action, request_source=request.source, source=review.get('selected_source'),
            review=copy.deepcopy(review), state='running', reason='', cancel_requested=False,
            result=None, continuations={}, receipt_revision=0)
        self.records = {key: record}
        self.current = key
        if dispatch is not None:
            dispatch(lambda: self._execute(prepared, before_execute))
            return copy.deepcopy(record)
        return self._execute(prepared, before_execute)

    def _execute(self, prepared, before_execute):
        _, request, _ = prepared
        record = self.records.get(request.client_session + ':' + request.request_id)
        if record is None or record['state'] != 'running' or record.get('result') is not None:
            return copy.deepcopy(record or {})
        try:
            if record['cancel_requested']:
                raise ValueError('Stopped before it started.')
            if before_execute is not None:
                before_execute()
        except Exception as error:
            record.update(state='refused', reason=str(error))
            return copy.deepcopy(record)
        try:
            self._accept(record, self.adapter.run_filament(prepared))
            if record['cancel_requested'] and record['state'] in ('running', 'waiting'):
                return self.cancel()
        except Exception as error:
            record.update(state='failed', reason=str(error))
            raise
        return copy.deepcopy(record)

    @classmethod
    def _accept(cls, record, result):
        record['result'] = copy.deepcopy(result)
        record.update(state=result['state'], reason=result['reason'])
        record['receipt_revision'] = record.get('receipt_revision', 0) + 1
        ack = result.get('last_continuation')
        if ack and ack.get('request_id') in record['continuations']:
            record['continuations'][ack['request_id']].update(state='observed', outcome=ack.get('outcome'))

    def refresh(self, session=None, request_id=None, head=None):
        record = self._record(session, request_id, head)
        if not record or record['state'] not in ('running', 'waiting') or record.get('result') is None:
            return copy.deepcopy(record)
        try:
            result = self.adapter.lookup_filament(record['session'], record['id'], record['head'],
                record['action'], record['source'], record['review'].get('backend_session'),
                record['result'].get('operation_id'))
        except Exception as error:
            logging.exception('openACE Load/Unload lookup failed')
            record['reason'] = str(error)
            return copy.deepcopy(record)
        if result is not None:
            self._accept(record, result)
        return copy.deepcopy(record)

    def cancel(self, session=None, request_id=None, head=None):
        """Stop the Load/Unload running now."""
        record = self.screen_record()
        if not record or record['state'] not in ('running', 'waiting'):
            return copy.deepcopy(record) if record else {'state': 'noop'}
        record['cancel_requested'] = True
        if record.get('result') is not None:
            try:
                self._accept(record, self.adapter.cancel_filament(record['result']))
            except Exception as error:
                logging.exception('openACE Load/Unload stop failed')
                record['reason'] = str(error)
        return copy.deepcopy(record)

    def continue_operation(self, session, request_id, head, continuation_id):
        record = self._record(session, request_id, head)
        result = record.get('result') or {}
        if not record or record['state'] != 'waiting' or not result.get('waiting'):
            raise ValueError('Nothing is waiting for you to continue.')
        record['continuations'][continuation_id] = dict(offer=copy.deepcopy(result['waiting']), state='submitted')
        self._accept(record, self.adapter.continue_filament(result, continuation_id))
        return copy.deepcopy(record)
