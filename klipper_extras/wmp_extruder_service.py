# Copyright (C) 2026 WonderMaker+ contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""WM+-owned bounded physical E and manual dispatch; openACE supplies assist only."""
import copy
import logging
import os
import re
import uuid

try:
    from .wmp_printer_motion import PrinterMotion
    from .wmp_openace_adapter import OpenAceAdapter, openace_local_owner, openace_status
except ImportError:
    from wmp_printer_motion import PrinterMotion
    from wmp_openace_adapter import OpenAceAdapter, openace_local_owner, openace_status


class ExtruderService:
    def __init__(self, owner):
        self.owner = owner
        self.printer = owner.printer
        self.records = {}
        self.result = {}
        self.motion = PrinterMotion(self.printer, owner._attachment)
        self.ace = OpenAceAdapter(self.printer, self.motion,
            head_change=getattr(owner, '_execute_physical_head_change', None),
            head_attachment=owner._attachment, head_change_paused=True,
            withdrawal=getattr(owner, '_withdrawal_motion', None))
        # Kept for status compatibility; nothing is saved or restored.
        self.journal_error = ''
        self.printer.register_event_handler('klippy:ready', self._ready)
        self.printer.lookup_object('gcode').register_command('WMP_EXTRUDER_SERVICE', self.command)
        webhooks = self.printer.lookup_object('webhooks', None)
        if webhooks is not None:
            webhooks.register_endpoint('wmp/extruder/cancel', self._handle_cancel)
            webhooks.register_endpoint('wmp/extruder/refresh', self._handle_refresh)

    @staticmethod
    def _key(session, request_id):
        return session + ':' + request_id

    def _persist(self):
        """Extrusion results are kept in memory only."""

    def _ready(self):
        # Register after all ready handlers, independent of plugin loading order.
        self.printer.get_reactor().register_callback(self._register)

    def _register(self, eventtime):
        if openace_local_owner(self.printer) is not None:
            for record in self.records.values():
                if record['session'] != self.owner.session_id and record['state'] in ('running', 'unknown'):
                    record.update(state='interrupted', motion_settled=True,
                                  reason='Printer restarted during extrusion; the previous move was not repeated')
        try:
            self.ace.register()
        except Exception:
            # Optional integration readiness must not take down the printer's
            # standalone controls. No movement falls back to standalone here.
            logging.exception('WM+ could not register the openACE printer service')

    def _rebuild_idle(self, owner):
        # Read producer fields directly. openace_ui is a cached presentation.
        now = self.printer.get_reactor().monotonic()
        state = self.printer.lookup_object('print_stats').get_status(now).get('state')
        if state == 'error':
            pause = self.printer.lookup_object('pause_resume', None)
            sd = self.printer.lookup_object('virtual_sdcard', None)
            if (pause is None or pause.get_status(now).get('is_paused') is not False
                    or sd is None or sd.is_active() or sd.is_cmd_from_sd()
                    or getattr(sd, "current_file", None) is not None):
                return False
        return (openace_local_owner(self.printer) is owner and getattr(owner, 'operation', False) is None
                and getattr(owner, 'job_active', None) is False
                and state in ('standby', 'complete', 'cancelled', 'error'))

    def _rebuild_step_route(self, owner, head=None, *, publication=False, mm=None):
        now = self.printer.get_reactor().monotonic()
        if openace_local_owner(self.printer) is not owner or owner.operation is not None:
            return None, 'Wait for openACE to finish before moving filament'
        paused = self.printer.lookup_object('print_stats').get_status(now).get('state') == 'paused'
        if paused:
            sd = self.printer.lookup_object('virtual_sdcard', None)
            pause = self.printer.lookup_object('pause_resume', None)
            if (sd is None or sd.is_active() or sd.is_cmd_from_sd() or pause is None
                    or pause.get_status(now).get('is_paused') is not True):
                return None, 'Wait for the printer to finish pausing before moving filament'
        elif not self._rebuild_idle(owner):
            return None, 'Wait for the printer to become idle before moving filament'
        mounted = self.owner._attachment(now)
        if mounted.get('state') != 'attached' or (head is not None and mounted.get('head') != head):
            return None, 'Mount the selected head before moving filament'
        head = mounted.get('head')
        try:
            ace = openace_status(self.printer, now, publication=publication, read_only=True)
            if ace.get('operation') is not None:
                return None, 'Wait for openACE to finish before moving filament'
            feed = next((row.get('feed') for row in ace['heads'] if row.get('id') == head), None)
            loaded = ace.get('loaded', {}).get(head, {})
            destination = loaded.get('destination')
            ace_loaded = bool(destination and loaded.get('state') != 'empty'
                              and (destination.get('unit') is not None or destination.get('slot') is not None))
            if feed not in ('unit', 'direct'):
                return None, 'This openACE build does not report a supported head feed'
            if feed == 'unit' or ace_loaded:
                if self.ace.jog_available:
                    if mm is not None and mm < -10 and ace_loaded:
                        return None, 'Retract at most 10 mm at a time on a head holding ACE filament'
                    return 'openace', ''
                return None, 'This openACE version does not support jogging an ACE-fed head'
            if feed == 'direct':
                return 'local', ''
        except (AttributeError, KeyError, TypeError, ValueError):
            pass
        return None, 'The filament path for the mounted head is unavailable'

    def status(self):
        reverse_heads = {}
        reverse_reason = ''
        rebuild = openace_local_owner(self.printer)
        local = rebuild is not None and self._rebuild_step_route(rebuild, publication=True)[0] is not None
        if self.ace.present and rebuild is None:
            reverse_heads = {'h%d' % index: False for index in range(4)}
            if self.ace.ready:
                try:
                    attached = self.owner._attachment(self.printer.get_reactor().monotonic())
                    head = attached.get('head')
                    if attached.get('state') == 'attached' and head in reverse_heads:
                        plan = self.ace.reverse_plan(self.owner.session_id, head)
                        reverse_heads[head] = plan['supported'] and plan['allowed']
                        reverse_reason = plan['reason']
                except Exception as error:
                    reverse_reason = str(error)
        result = copy.deepcopy(self.result)
        if result:
            result['standalone_refresh_available'] = False  # Nothing needs reconciling.
        return {'extruder_service_protocol': 1,
                'extruder_service_ready': (
                    not self.ace.present or self.ace.ready or local),
                'extruder_service_reverse': not self.ace.present or local or any(reverse_heads.values()),
                'extruder_service_reverse_heads': reverse_heads,
                'extruder_service_reverse_reason': reverse_reason,
                'extruder_service': result}

    def _admit(self, head, mm, feed):
        filament = getattr(self.owner, '_filament_service', None)
        if filament is not None and filament.unresolved():
            raise ValueError('Wait for the openACE Load or Unload to finish.')
        if self.printer.lookup_object('AFC', None) is not None:
            raise ValueError('Another manager owns filament operations')
        now = self.printer.get_reactor().monotonic()
        state = self.printer.lookup_object('print_stats').get_status(now).get('state')
        rebuild = openace_local_owner(self.printer)
        terminal_error = state == 'error' and rebuild is not None and self._rebuild_idle(rebuild)
        if state not in ('standby', 'complete', 'cancelled', 'paused') and not terminal_error:
            raise ValueError('Manual extrusion requires an idle or paused printer')
        for operation, text in ((self.owner.filament_operation, 'Load or Unload'),
                                (self.owner.toolhead_operation, 'the head change')):
            if operation.get('state') in ('pending', 'running'):
                raise ValueError('Wait for %s to finish.' % text)
        return self.motion.check_move(head, mm, feed)

    def move(self, head, mm, feed, execution_id):
        # Compatibility for internal callers/tests; physical execution never
        # calls submit and therefore never recursively requests assistance.
        return self.motion.move(head, mm, feed, execution_id)

    def submit(self, session, request_id, head, mm):
        """Move filament once for this press. session and id only name the result."""
        if not isinstance(session, str) or not re.fullmatch(r'[A-Za-z0-9_-]{1,96}', session):
            session = self.owner.session_id
        if not isinstance(request_id, str) or not re.fullmatch(r'[A-Za-z0-9_-]{1,96}', request_id):
            request_id = uuid.uuid4().hex
        key = self._key(session, request_id)
        filament = getattr(self.owner, '_filament_service', None)
        if filament is not None and filament.unresolved():
            raise ValueError('Wait for the openACE Load or Unload to finish.')
        if any(record.get('state') == 'running' for record in self.records.values()):
            raise ValueError('Wait for the current extrusion to finish.')
        self.motion.validate_move(head, mm, 300)
        rebuild = openace_local_owner(self.printer)
        coordinated = self.ace.present and rebuild is None
        record = dict(id=request_id, session=session, head=head, requested_mm=mm,
                      state='running', settled_mm=None, reason='', coordinated=coordinated)
        # Only the latest result is kept, for the screen.
        self.records = {key: record}
        self.result = record
        try:
            self._admit(head, mm, 300)
            route = 'local'
            if rebuild is not None:
                route, reason = self._rebuild_step_route(rebuild, head, mm=mm)
                if reason:
                    raise ValueError(reason)
            if coordinated and not self.ace.ready:
                raise ValueError('openACE is not ready to move filament yet. Try again in a moment.')
            prepared = self.ace.prepare(session, request_id, head, mm) if coordinated else None
            if record.get('cancel_requested'):
                raise ValueError('Filament movement stopped before dispatch')
        except Exception as error:
            # Planning/admission have no physical side effects. Publish the
            # matching refusal so an HTTP error does not strand the UI in unknown.
            record.update(state='refused', reason=str(error), settled_mm=0,
                          motion_settled=True, assist_cleanup='not_needed')
            raise
        if not coordinated:
            self.owner._filament_checks.pop(head, None)
        try:
            if coordinated:
                result = self.ace.run(prepared)
                record.update(result)
            elif route == 'openace':
                self.ace.jog(head, mm)
                record.update(state='interrupted' if record.get('cancel_requested') else 'complete',
                              settled_mm=mm, motion_settled=True, assist_cleanup='confirmed')
            else:
                receipt = self.move(head, mm, 300, request_id)
                record.update(state='interrupted' if record.get('cancel_requested') else 'complete', settled_mm=receipt['settled_mm'], bounded_e=receipt,
                              motion_settled=True, assist_cleanup='not_needed')
            self._persist()
        except Exception as error:
            record.update(state='unknown', reason=str(error))
            receipt = getattr(error, 'motion_result', None)
            if not isinstance(receipt, dict):
                receipt = getattr(error, 'bounded_e_result', None)
            if (isinstance(receipt, dict) and (coordinated or receipt.get('execution_id') == request_id)
                    and receipt.get('head') == head and receipt.get('requested_mm') == mm):
                # A coordinated physical execution has its own backend-issued
                # ID. Keep its native partial evidence without using that alone
                # to settle the owner operation or its assistance obligations.
                record.update(bounded_e=receipt, settled_mm=receipt.get('settled_mm'))
                if (not coordinated and receipt.get('dispatch') in ('submitted', 'completed')
                        and receipt.get('barrier') == 'settled' and receipt.get('parser') == 'restored'):
                    # Cleanup can prove this attempt ended without proving how
                    # much filament moved. Retain the failed attempt and never
                    # replay it; a fresh deliberate request is admitted normally.
                    record.update(state='interrupted', motion_settled=True, assist_cleanup='not_needed')
            # A failed lookup or result write must not hide a native error.
            if coordinated:
                try:
                    record.update(self.ace.lookup(session, request_id, head, mm))
                except Exception:
                    pass
            raise
        return copy.deepcopy(record)

    def refresh(self, session=None, request_id=None, head=None):
        """Report the latest extrusion; a coordinated one is looked up. Never replays."""
        record = self.records.get(self._key(str(session), str(request_id))) or self.result
        if not record or record['state'] not in ('running', 'unknown') or not record.get('coordinated'):
            return copy.deepcopy(record or {})
        try:
            result = self.ace.lookup(record['session'], record['id'], record['head'], record['requested_mm'])
        except Exception as error:
            logging.exception('openACE extrusion lookup failed')
            record['reason'] = str(error)
            return copy.deepcopy(record)
        record.update(result)
        self.result = record
        return copy.deepcopy(record)

    def _handle_refresh(self, request):
        try:
            result = self.refresh()
        except ValueError as error:
            raise request.error(str(error))
        request.send(result)

    def cancel(self, session=None, request_id=None, head=None):
        """Stop the extrusion running now; the ids are ignored."""
        record = next((r for r in self.records.values() if r.get('state') == 'running'), None)
        if record is None:
            return {'state': 'noop'}
        record['cancel_requested'] = True
        session, request_id = record.get('session', session), record.get('id', request_id)
        if record.get('coordinated'):
            return self.ace.stop(session, request_id)
        # The single bounded move already queued must settle. Never interrupt
        # its barrier/parser cleanup or pretend this is an emergency brake.
        return {'state': 'accepted'}

    def _handle_cancel(self, request):
        try:
            result = self.cancel()
        except ValueError as error:
            raise request.error(str(error))
        request.send(result)

    def command(self, gcmd):
        try:
            result = self.submit(gcmd.get('SESSION', self.owner.session_id), gcmd.get('ID', uuid.uuid4().hex),
                                 'h%d' % gcmd.get_int('HEAD', minval=0, maxval=3),
                                 gcmd.get_float('MM'))
        except ValueError as error:
            raise gcmd.error(str(error))
        gcmd.respond_info('Extruder service %s: %s' % (result['id'], result['state']))
