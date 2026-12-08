# SPDX-License-Identifier: GPL-3.0-or-later
"""Serialized probe-editor commands and save/discard workflow."""
import logging



import math

import copy


import re

import uuid

import sys

import os


try:
    from .wmp_openace_adapter import openace_local_owner
    from .wmp_probe_state import ProbeConfigChange, ProbeEditorReceipt
except ImportError:
    from wmp_openace_adapter import openace_local_owner
    from wmp_probe_state import ProbeConfigChange, ProbeEditorReceipt


class ProbeEditorCommands:
    """Serialized probe editor requests; no commands originate from status reads."""
    STEPS = ('1', '-1', '0.1', '-0.1', '0.05', '-0.05', '0.025', '-0.025',
             '0.01', '-0.01', '0.005', '-0.005')

    def __init__(self, calibration):
        self.calibration = calibration
        self.printer, self.gcode = calibration.printer, calibration.gcode
        self.receipt = None
        self._executing = False
        self._preparation_scope = None
        self._retired_requests = set()
        self.diagnostic_warning = ''
        self.request = ''
        self.config_change = None
        self.preparation_config = None
        self.failure_token = ''
        self.preparation_error = ''
        self.state, self.error = 'idle', ''
        self.sequence = -1
        self.last = None
        self.action_refused = False
        self.stop_requested = False
        self.stop_checkpoint_hit = False
        self.stop_exception = None
        self.save_review_required = False
        self.save_review = None
        self.save_ack_token = ''
        self.save_review_origin_unknown = False
        self.restored_save_request = ''
        self.save_review_confirmable = False
        self.save_review_sequence = 0
        self.save_review_result = None
        self.save_review_last = None
        register = getattr(self.printer, 'register_event_handler', None)
        if register is not None:
            register('klippy:ready', self._restore_save_evidence)
        self.gcode.register_command('_WMP_PROBE_SAVE_REVIEW', self.cmd_save_review,
                                    desc='Review and acknowledge persisted probe save evidence')
        self.gcode.register_command('_WMP_PROBE_PREPARE_CHECK', self.cmd_prepare_check)
        webhooks = self.printer.lookup_object('webhooks', None)
        if webhooks is not None:
            webhooks.register_endpoint('wmp/probe_editor/stop', self.handle_stop)
        self.gcode.register_command('_WMP_PROBE_EDITOR', self.cmd_run,
                                    desc='Run a session-bound manual probe editor action')

    def _record_save_intent(self):
        """No save evidence is kept; the loaded [probe] z_offset is the result."""

    def _restore_save_evidence(self):
        """Nothing is reviewed after a restart; the loaded configuration is current."""

    def cmd_save_review(self, gcmd):
        """Older screens ask to review a probe save after a restart.

        No save evidence is kept, so there is nothing to review: the loaded
        [probe] z_offset is the result. SESSION, REQUEST, ACTION, REVIEW and
        SEQ are accepted and only echoed in the result.
        """
        self.save_review_required = False
        self.save_review_result = {'session': gcmd.get('SESSION', ''), 'request': gcmd.get('REQUEST', ''),
                                   'sequence': 0, 'action': gcmd.get('ACTION', ''),
                                   'state': 'complete', 'error': ''}
        gcmd.respond_info('Nothing to review: the loaded probe offset is current.')

    @staticmethod
    def _current_actor():
        from greenlet import getcurrent
        return getcurrent()

    def _capture_preparation_scope(self, gcmd):
        material = self.printer.lookup_object('wm_material', None)
        return {'actor': self._current_actor(), 'session': self.calibration.session,
                'request': self.request, 'gcmd': gcmd, 'material': material,
                'generation': getattr(material, '_command_generation', None),
                'material_session': getattr(material, 'session_id', None),
                'owners': tuple((name, self.printer.lookup_object(name, None))
                                for name in ('wm_material', 'wmp_recovery', 'openace', 'AFC')),
                'receipt': None}

    def _preparation_owned(self, scope):
        return (self._preparation_scope is scope
                and getattr(self.calibration, 'probe_editor', None) is self
                and self.calibration.session == scope['session']
                and self.request == scope['request']
                and getattr(scope['material'], '_command_generation', None) == scope['generation']
                and getattr(scope['material'], 'session_id', None) == scope['material_session']
                and all(self.printer.lookup_object(name, None) is owner
                        for name, owner in scope['owners'])
                and self.receipt is scope['receipt'])

    def _require_preparation_owner(self, scope):
        if not self._preparation_owned(scope):
            raise scope['gcmd'].error('Probe preparation request or owner changed')

    def handle_stop(self, request):
        """Stop the probe preparation that is running now.

        Reactor callback: no G-code mutex, motion, or cleanup here.
        Request fields are ignored.
        """
        scope = self._preparation_scope
        if scope is None or self.state not in ('preparing', 'stopping'):
            request.send({'state': 'noop'})
            return
        self.stop_requested = True
        request.send({'state': 'requested', 'target_request': scope['request']})

    def check_operation_boundary(self, label, gcmd=None):
        scope = self._preparation_scope
        # A reactor callback may run while G-code yields. Only its command
        # greenlet may consume this request or unwind the preparation stack.
        if scope is None or scope.get('actor') is not self._current_actor():
            return
        self._require_preparation_owner(scope)
        command = gcmd if gcmd is not None else scope['gcmd']
        self.calibration._check(command)  # Real faults take precedence.
        self._require_preparation_owner(scope)
        if self.state == 'preparing' and self.stop_requested:
            self.stop_checkpoint_hit = True
            self.stop_exception = command.error('Probe preparation stop requested')
            raise self.stop_exception

    def cmd_prepare_check(self, gcmd):
        self.check_operation_boundary('probe preparation stage', gcmd)

    def _prepare_with_stop_reporting(self, prepare):
        # Keep command_error cleanup events and normal fault reporting. Suppress
        # only this request's exact expected unwind exception, never matching text.
        original = getattr(self.gcode, '_respond_error', None)
        if original is None:
            return prepare()
        session, request = self.calibration.session, self.request
        scope = self._preparation_scope
        def report(message):
            if (self.stop_exception is not None
                    and sys.exc_info()[1] is self.stop_exception
                    and self.state == 'preparing' and self.stop_requested
                    and self.calibration.session == session and self.request == request
                    and scope is not None and self._preparation_owned(scope)):
                return
            return original(message)
        self.gcode._respond_error = report
        try:
            return prepare()
        finally:
            if self.gcode._respond_error is report:
                self.gcode._respond_error = original

    def _finish_preparation_stop(self, gcmd, scope):
        self._require_preparation_owner(scope)
        self.state = 'stopping'
        try:
            # Drain directly: vendor quick-stop can silently skip M400.
            self.printer.lookup_object('toolhead').wait_moves()
            self._require_preparation_owner(scope)
            self.calibration._check(gcmd)
            self._require_preparation_owner(scope)
            receipt = scope['receipt']
            if receipt is not None:
                if receipt.state == 'preparation_failed':
                    receipt.abort_failed_preparation(gcmd)
                else:
                    receipt._require('editing')
                    receipt.helper.cmd_ABORT(gcmd)
                self._require_preparation_owner(scope)
                if receipt.state != 'aborted':
                    raise gcmd.error('Probe helper abort was not confirmed')
            elif 'ACCEPT' in self.gcode.ready_gcode_handlers:
                raise gcmd.error('Unresolved probe helper after preparation stop')
            try:
                from .wmp_stop_points import finish_cancelled_toolchange
            except ImportError:
                from wmp_stop_points import finish_cancelled_toolchange
            finish_cancelled_toolchange(self.printer, lambda: self._preparation_owned(scope))
            self.state, self.error = 'aborted', ''
        except Exception as error:
            if self._preparation_owned(scope):
                self.state, self.error = 'unknown', str(error)[:512]
            raise

    def _run_preparation(self, gcmd, session):
        scope = self._capture_preparation_scope(gcmd)
        self._preparation_scope = scope
        started = False
        def admit():
            self._require_preparation_owner(scope)
            self._admit(gcmd)
            self._require_preparation_owner(scope)
        def prepare():
            nonlocal started
            self._require_preparation_owner(scope)
            started = True
            self._prepare_with_stop_reporting(
                lambda: self.gcode.run_script_from_command('_WMP_PROBE_CALIBRATE'))
        def retain(receipt):
            if self._preparation_owned(scope):
                scope['receipt'] = self.receipt = receipt
        def start_editing(receipt):
            self._require_preparation_owner(scope)
            if self.stop_requested:
                return
            adjust = receipt.saved_gap_adjustment()
            self._require_preparation_owner(scope)
            if not self.stop_requested and adjust is not None:
                self.gcode.run_script_from_command('TESTZ Z=%.3f' % adjust)
                self._require_preparation_owner(scope)
        try:
            try:
                self._require_preparation_owner(scope)
                self._admit(gcmd, fresh_action=True)
                self._require_preparation_owner(scope)
                self.preparation_config = self._pending_config()
                self._executing = True
                receipt = ProbeEditorReceipt.prepare(session, self.gcode,
                    lambda: self.calibration.session, admit, prepare,
                    failed=retain, start_editing=start_editing)
                self._require_preparation_owner(scope)
                scope['receipt'] = self.receipt = receipt
            except Exception as error:
                if not self._preparation_owned(scope):
                    raise
                if self.stop_checkpoint_hit and error is self.stop_exception:
                    self._finish_preparation_stop(gcmd, scope)
                    return
                self.state, self.error = ('failed' if started else 'rejected'), str(error)[:512]
                self.action_refused = not started
                self.preparation_error = self.error
                raise
            if self.stop_requested:
                self._finish_preparation_stop(gcmd, scope)
            else:
                self.state = 'editing'
        finally:
            if self._preparation_scope is scope:
                self._preparation_scope, self._executing = None, False

    def _save_with_restart_receipt(self):
        # The retained SAVE_CONFIG writer requests firmware_restart only after
        # replacing printer.cfg. A normal dispatcher return can instead mean
        # quick-stop skipped the command: require the writer's completion boundary.
        self.gcode.run_script_from_command('SAVE_CONFIG')

    def _pending_config(self):
        config = self.printer.lookup_object('configfile')
        parser = config.autosave.fileconfig
        return (copy.deepcopy(config.status_save_pending), config.save_config_pending,
                {section: dict(parser.items(section, raw=True)) for section in parser.sections()},
                dict(parser.defaults()))

    def failure_discard_reason(self):
        if self.state not in ('failed', 'discarding', 'unknown'):
            return 'editor state=' + str(self.state)[:80] + '; expected failed, discarding or unknown'
        if self.receipt is not None:
            return 'probe receipt owns pending edits; use its bound Abort or Discard action'
        if self._executing:
            return 'probe editor command is still active'
        probe = self.printer.lookup_object('manual_probe', None)
        if getattr(probe, 'status', {}).get('is_active') is True:
            return 'manual_probe.is_active=True; helper is still active'
        for name in ('ACCEPT', 'NEXT', 'ABORT', 'TESTZ'):
            if name in getattr(self.gcode, 'ready_gcode_handlers', {}):
                return 'manual probe handler is still active: ' + name
        return ''

    def failure_discard_available(self):
        return not self.failure_discard_reason()

    def _discard_preparation_failure(self, gcmd, identity, sequence):
        reason = self.failure_discard_reason()
        if reason:
            raise gcmd.error('Cannot dismiss probe result: ' + reason)
        self.sequence, self.last = sequence, identity
        self.action_refused = False
        # Dismiss only this historical result. Do not drain motion, change pending
        # settings or require physical readiness for a read-only UI exit.
        self.state, self.error = 'discarded', self.preparation_error

    def busy(self):
        # External ACCEPT/ABORT can finish the helper while UI still says editing.
        if self._executing:
            return True
        probe = self.printer.lookup_object('manual_probe', None)
        if getattr(probe, 'status', {}).get('is_active') is True:
            return True
        return any(name in getattr(self.gcode, 'ready_gcode_handlers', {})
                   for name in ('ACCEPT', 'NEXT', 'ABORT', 'TESTZ'))

    def _retire_result(self):
        # Explicit BEGIN replaces history, not current pending configuration.
        # Retired requests keep delayed BEGIN commands from becoming retries.
        if self.request:
            self._retired_requests.add(self.request)
        if self.receipt is not None:
            self.receipt.invalidate()
        self.save_review_required = False
        self.save_review = self.save_review_result = self.save_review_last = None
        self.save_review_sequence = 0
        self.calibration.failure = ''

    def get_status(self):
        result = {'protocol': 1, 'session': self.calibration.session,
                  'request': self.request, 'state': self.state, 'error': self.error,
                  'sequence': self.sequence, 'stop_requested': self.stop_requested,
                  'stop_protocol': 1, 'reprobe_protocol': 1, 'action_refused': self.action_refused,
                  'openace_supported': openace_local_owner(self.printer) is not None,
                  'save_review_required': self.save_review_required, 'save_review_protocol': 2,
                  'save_review_sequence': self.save_review_sequence, 'save_retain_protocol': 1,
                  'save_review_confirmable': self.save_review_confirmable,
                  'diagnostic_warning': self.diagnostic_warning}
        if self.save_review_result is not None:
            result['save_review_result'] = dict(self.save_review_result)
        if self.save_review is not None and 'token' in self.save_review:
            result['save_review'] = {key: self.save_review[key] for key in ('token', 'configuration_matches', 'outcome', 'loaded_offset', 'retainable',
                                                                                   'differences', 'difference_count', 'pending_changes')}
            result['save_review'].update(section=self.save_review['record']['section'],
                                         offset=self.save_review['record']['offset'])
        result.update(binding_valid=True, z_position=None)
        if self.receipt is None and self.failure_token and self.state in ('failed', 'discarding', 'discarded', 'unknown'):
            result.update(token=self.failure_token,
                          failure_discard_available=self.failure_discard_available())
        if self.state == 'accepted' and self.config_change is not None:
            result['config_conflict'] = self.config_change.conflict_review()
        if self.receipt:
            receipt = self.receipt
            result.update(token=receipt.token, position=receipt.position, receipt_state=receipt.state,
                          cleanup_available=receipt.cleanup_available())
            try:
                session, helper = receipt.current()
                valid = (session == receipt.session and helper is receipt.helper
                    and helper.finalize_callback is receipt.callback
                    and (receipt.state != 'accepted' or
                         helper.manual_probe.status is receipt._accepted_probe_status))
                result['binding_valid'] = valid
                position = helper.manual_probe.status.get('z_position') if valid else None
                if isinstance(position, (int, float)) and not isinstance(position, bool) and math.isfinite(position):
                    result['z_position'] = position
                    contact = receipt.measured_contact()
                    if contact is not None:
                        result['contact_gap'] = round(position - contact, 3)
            except (AttributeError, KeyError, TypeError, ValueError):
                result['binding_valid'] = False
        return result

    def _admit(self, gcmd, fresh_action=False, saving=False):
        if self.calibration.active:
            raise gcmd.error('Calibration command is currently running; stop it before starting another')
        self.calibration._check(gcmd, fresh_action=fresh_action)
        if self.printer.lookup_object('AFC', None) is not None:
            raise gcmd.error('AFC owns maintenance controls')
        if (self.printer.lookup_object('openace', None) is not None
                and openace_local_owner(self.printer) is None):
            raise gcmd.error('This openACE version does not support the WM+ probe editor')
        # Live checks only: a print, an operation running now, calibration.
        material = self.printer.lookup_object('wm_material', None)
        if material is not None:
            material._restart_requested(None, probe_editor=self)

    def cmd_run(self, gcmd):
        if self._executing:
            raise gcmd.error('Probe editor command is currently running')
        try:
            self._run(gcmd)
        except ValueError as error:
            # Klipper treats a raw validation error as an internal shutdown.
            raise gcmd.error(str(error)) from error

    def _run(self, gcmd):
        session = gcmd.get('SESSION', '')
        request = gcmd.get('REQUEST', '')
        action = gcmd.get('ACTION', '')
        token = gcmd.get('TOKEN', '')
        step = gcmd.get('Z', '')
        review = gcmd.get('REVIEW', '')
        sequence = gcmd.get_int('SEQ', minval=0)
        # SESSION, TOKEN, SEQ and REVIEW from the screen are accepted and not
        # compared; each press acts on the editor that is open now.
        if not re.fullmatch('[0-9a-f]{32}', request):
            request = uuid.uuid4().hex if action == 'BEGIN' else (self.request or uuid.uuid4().hex)
        session = self.calibration.session
        identity = (request, action, token, step, sequence, review)
        if action == 'BEGIN':
            if self.busy() or self.state in ('preparing', 'stopping', 'editing', 'jogging', 'accepting', 'accepted', 'saving'):
                raise gcmd.error('A probe calibration is already open. Accept, Abort or Discard it first.')
            self._retire_result()
            self.request, self.sequence, self.last = request, 0, identity
            self.save_review_origin_unknown = False
            self.restored_save_request = ''
            self.save_review_confirmable = False
            self.preparation_config, self.failure_token = None, uuid.uuid4().hex
            self.action_refused = False
            self.receipt, self.config_change = None, None
            self.state, self.error = 'preparing', ''
            self.preparation_error = ''
            self.stop_requested = self.stop_checkpoint_hit = False
            self.stop_exception = None
            return self._run_preparation(gcmd, session)
        if action == 'DISCARD' and self.state in ('failed', 'unknown') and self.receipt is None:
            self._discard_preparation_failure(gcmd, identity, self.sequence + 1)
            return
        if self.receipt is None or (action in ('ABORT', 'DISCARD')
                                    and self.state in ('aborted', 'discarded', 'kept', 'saved')):
            if action in ('ABORT', 'DISCARD'):
                return  # Nothing open: a repeated Abort or Discard does nothing.
            raise gcmd.error('No probe calibration is open. Start it again.')
        request, token, sequence = self.request, self.receipt.token, self.sequence + 1
        if action not in ('JOG', 'ACCEPT', 'ABORT', 'REPROBE', 'SAVE', 'DISCARD', 'KEEP') or (step and action != 'JOG'):
            raise gcmd.error('Unsupported probe editor action')
        if action == 'JOG' and step not in self.STEPS:
            raise gcmd.error('Unsupported probe adjustment')
        if action not in ('ABORT', 'DISCARD'):
            if self.state != ('accepted' if action in ('SAVE', 'KEEP') else 'editing'):
                raise gcmd.error('Press Accept first.' if action in ('SAVE', 'KEEP') else
                                 'The probe position was already accepted. Save it or discard it.')
        try:
            if action not in ('ABORT', 'DISCARD'):
                self._admit(gcmd, saving=action == 'SAVE')
            cleanup = action == 'ABORT' and self.state == 'failed' and self.receipt.cleanup_available()
            self.receipt._require('preparation_failed' if cleanup else
                                  'accepted' if action in ('SAVE', 'DISCARD', 'KEEP') else 'editing')
            if action == 'JOG':
                self.receipt.check_jog(step)
            if action == 'SAVE':
                if self.config_change is None:
                    raise gcmd.error('No owned probe configuration result')
                self.config_change.admit_save()
            if action in ('DISCARD', 'KEEP'):
                if self.config_change is None:
                    raise gcmd.error('No owned probe configuration result')
                if action == 'KEEP': self.config_change.admit_keep(review)
                else: self.config_change.admit_discard()
            if action == 'ACCEPT':
                finalizer_owner = getattr(self.receipt.finalizer, '__self__', None)
                section = getattr(finalizer_owner, 'name', None)
                configfile = self.printer.lookup_object('configfile')
                self.config_change = ProbeConfigChange(configfile, section)
        except Exception as error:
            self.sequence, self.last = sequence, identity
            self.action_refused, self.error = True, str(error)[:512]
            raise
        self.sequence, self.last = sequence, identity
        self.action_refused = False
        self.error = self.preparation_error if cleanup else ''
        if action == 'REPROBE':
            self._executing, self.state = True, 'aborting'
            try:
                self.gcode.run_script_from_command('ABORT')
                if self.receipt.state != 'aborted':
                    raise gcmd.error('Previous probe adjustment could not be retired')
            except Exception as error:
                self.state, self.error = 'unknown', str(error)[:512]
                raise
            finally:
                self._executing = False
            self.receipt.invalidate()
            self.receipt, self.config_change = None, None
            self.failure_token = uuid.uuid4().hex
            self.preparation_error = ''
            self.stop_requested = self.stop_checkpoint_hit = False
            self.stop_exception = None
            self.state = 'preparing'
            return self._run_preparation(gcmd, session)
        self._executing = True
        self.state = {'JOG':'jogging', 'ACCEPT':'accepting', 'ABORT':'aborting',
                      'SAVE':'saving', 'DISCARD':'discarding', 'KEEP':'keeping'}[action]
        try:
            if action == 'KEEP':
                self.config_change.keep(review)
                self.receipt.invalidate()
                self.state = 'kept'
                return
            if cleanup:
                self.printer.lookup_object('toolhead').wait_moves()
                self.receipt.abort_failed_preparation(gcmd)
                self.state = self.receipt.state
                return
            if action == 'DISCARD':
                if self.config_change is None:
                    raise gcmd.error('No owned probe configuration result')
                self.config_change.discard()
                self.receipt.invalidate()
                self.state = 'discarded'
                return
            if action == 'SAVE':
                def persist():
                    self.config_change.admit_save()
                    try:
                        self._record_save_intent()
                    except Exception as error:
                        self.diagnostic_warning = ('Probe save evidence could not be recorded: ' + str(error))[:512]
                        logging.exception(self.diagnostic_warning)
                        respond = getattr(gcmd, 'respond_info', None)
                        if respond is not None:
                            respond(self.diagnostic_warning + '. Continuing the explicit configuration save.')
                        self.save_review_required = False
                    self.config_change.admit_save()
                    self.calibration.active = self.calibration._saving = True
                    try:
                        self._save_with_restart_receipt()
                    finally:
                        self.calibration.active = self.calibration._saving = False
                self.receipt.save(session, token, lambda: self._admit(gcmd, saving=True), persist)
            else:
                self.gcode.run_script_from_command('TESTZ Z=' + step if action == 'JOG' else action)
            if action == 'ACCEPT' and self.receipt.state == 'accepted':
                self.config_change.capture()
            self.state = self.receipt.state
        except Exception as error:
            self.state, self.error = 'unknown', str(error)[:512]
            raise
        finally:
            self._executing = False


