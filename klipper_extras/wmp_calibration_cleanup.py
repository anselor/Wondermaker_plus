# SPDX-License-Identifier: GPL-3.0-or-later
"""Calibration heater ownership, cancellation and failed-attempt cleanup."""
import logging
import re
from contextlib import contextmanager

try:
    from . import wmp_calibration_outcome
    from .wmp_openace_adapter import openace_local_owner
except ImportError:
    import wmp_calibration_outcome
    from wmp_openace_adapter import openace_local_owner


class CalibrationHeaterOwnership:
    """Observe target mutations without changing heater API semantics.

    A suspended calibration's reactor callbacks do not share its greenlet.
    PID alter_target calls may retain ownership through the current control,
    but an intervening external target write (even the same value) revokes it.
    """
    def __init__(self, heaters, current_actor):
        self.current_actor = current_actor
        self.contexts, self.records = {}, []
        self.enabled = False
        for heater in heaters.values():
            if any(not callable(getattr(heater, method, None))
                   for method in ('set_temp', 'set_control', 'alter_target')):
                raise ValueError('Heater target API is unavailable')
            if getattr(heater, '_wmp_calibration_target_tracker', None) is not None:
                raise ValueError('Heater target API already has a calibration tracker')
        for heater in heaters.values():
            record = {'heater': heater, 'owner': None, 'control_owner': None,
                      'control': None, 'version': 0}
            self.records.append(record)
            for method in ('set_temp', 'set_control', 'alter_target'):
                original = getattr(heater, method)
                setattr(heater, method, self._wrap(record, method, original))
            heater._wmp_calibration_target_tracker = self
        self.enabled = True

    def _wrap(self, record, method, original):
        def observed(*args, **kwargs):
            if not self.enabled:
                return original(*args, **kwargs)
            actor = self.contexts.get(self.current_actor())
            owner = actor
            if (method == 'alter_target' and owner is None
                    and record['owner'] == record['control_owner']
                    and record['control'] is getattr(record['heater'], 'control', None)):
                owner = record['control_owner']
            record['version'] += 1
            version = record['version']
            previous_target = getattr(record['heater'], 'target_temp', None)
            try:
                result = original(*args, **kwargs)
            except Exception:
                # Retain the original error. A setter which changed its target
                # before failing still changed ownership; a clean validation
                # refusal does not steal the prior operation's heater.
                if (record['version'] == version and previous_target !=
                        getattr(record['heater'], 'target_temp', None)):
                    record['owner'] = owner
                raise
            if record['version'] == version:
                record['owner'] = owner
                if method == 'set_control':
                    record['control'] = getattr(record['heater'], 'control', None)
                    record['control_owner'] = owner
            return result
        return observed

    @contextmanager
    def executing(self, owner):
        actor = self.current_actor()
        previous = self.contexts.get(actor)
        self.contexts[actor] = owner
        try:
            yield
        finally:
            if previous is None:
                self.contexts.pop(actor, None)
            else:
                self.contexts[actor] = previous

    def release(self, owner):
        for record in self.records:
            if record['owner'] == owner:
                record['owner'] = None
            if record['control_owner'] == owner:
                record['control_owner'] = None

    def cool(self, owner):
        errors = []
        for record in self.records:
            if record['owner'] != owner:
                continue
            heater = record['heater']
            try:
                if heater.target_temp:
                    heater.set_temp(0.)
            except Exception as error:
                errors.append(str(error))
        self.release(owner)
        if errors:
            raise RuntimeError('Owned calibration heater cleanup failed: ' + '; '.join(errors))


class CalibrationCleanup:
    """Cancel and cleanup methods for CalibrationCommands (mixin)."""

    def handle_cancel(self, request):
        """Stop the calibration that is running now.

        Records intent on the reactor; cleanup belongs to the command owner.
        ``request`` (optional) names a run whose first stage has not arrived
        yet, so a queued Start stops before it begins. Other request fields
        are ignored.
        """
        identity = request.get_str('request', '')
        if self.printer.lookup_object('AFC', None) is not None:
            raise request.error('AFC owns maintenance controls')
        if self._saving:
            request.send({'state': 'noop', 'message': 'Calibration settings are being saved.'})
            return
        attempt = self.executing or self._current_attempt
        if attempt is not None and attempt['state'] == 'pending':
            target = (attempt['session'], attempt['request'])
            attempt['cancel_requested'] = True
            callback = getattr(self.printer.get_reactor(), 'register_callback', None)
            if (not self.active and callable(callback) and attempt['state'] == 'pending'
                    and not attempt.get('cancel_callback_pending', False)):
                attempt['cancel_callback_pending'] = True
                callback(lambda eventtime: self._idle_cancel_callback(target))
        elif re.fullmatch('[0-9a-f]{32}', identity) and identity not in self._attempts:
            # Stop may arrive before the run's first stage is admitted.
            target = self._pending_cancel = (self.session, identity)
        else:
            request.send({'state': 'noop'})
            return
        request.send({'state': 'requested', 'target_request': target[1]})

    def _cancel_before_execution(self, attempt):
        self._current_attempt = self.attempt_result = attempt
        self.failure = ('Homing' if attempt.get('operation') == 'home' else 'Calibration') + ' cancelled before its first command'
        attempt.update(state='failed', error=self.failure, cancel_phase='before first command',
                       cancel_cleanup={'state': 'complete', 'offsets': 'not_needed',
                                       'park': 'not_moved', 'error': ''})

    def _idle_cancel_callback(self, selected):
        try:
            self._finish_idle_cancel(selected)
        except Exception as error:
            logging.exception('Calibration cancellation callback could not finish')
            attempt = self._current_attempt
            if attempt is not None and selected == (self.session, attempt['request']):
                self.failure = 'Calibration cancellation cleanup unconfirmed: ' + str(error)[:256]
                attempt.update(state='failed', error=self.failure,
                               cancel_cleanup={'state': 'incomplete', 'offsets': 'unconfirmed',
                                               'park': 'unconfirmed', 'error': self.failure})
        finally:
            attempt = self._current_attempt
            if attempt is not None and selected == (self.session, attempt['request']):
                attempt['cancel_callback_pending'] = False

    def _finish_idle_cancel(self, selected):
        # Called later, not in the webhook. A running command can unwind first;
        # recheck the complete binding after acquiring G-code ownership.
        with self.gcode.get_mutex():
            attempt = self._current_attempt
            if (self.active or attempt is None or attempt['state'] != 'pending'
                    or not attempt.get('cancel_requested')
                    or selected != (self.session, attempt['request'])):
                return
            if not attempt['executed']:
                self._cancel_before_execution(attempt)
                return
            if (self.printer.is_shutdown() or getattr(self.printer, 'quick_stop_flag', False)
                    or (self.printer.lookup_object('AFC', None) is not None
                        or (self.printer.lookup_object('openace', None) is not None
                            and openace_local_owner(self.printer) is None))):
                self.failure = 'Printer state or tool owner changed; cancellation cleanup was not run'
                attempt.update(state='failed', error=self.failure,
                               cancel_cleanup={'state': 'incomplete', 'offsets': 'unconfirmed',
                                               'park': 'not_attempted', 'error': self.failure})
                return
            self.active, self.executing = True, attempt
            self.failure = 'Calibration cancellation requested; stopped between commands'
            wmp_calibration_outcome.fail_attempt(attempt, self.failure)
            try:
                self._cleanup_failed_heaters(attempt['request'])
                self._cleanup_cancelled_attempt(attempt)
            finally:
                self.active, self.executing = False, None
                self.progress.idle()

    def check_cancel(self, label, attempt=None):
        # Call only outside atomic pickup/dock strokes and outside G28's
        # motor-off-on-command-error handler. The wrapper owns cleanup.
        implicit = attempt is None
        attempt = self.executing if implicit else attempt
        if attempt is None or not attempt.get('cancel_requested'):
            return
        if implicit:
            # A reactor callback may run while the command greenlet yields.
            # Its unrelated motion must not consume this operation's stop.
            tracker = self._heater_ownership
            if (tracker is None or not tracker.enabled or
                    tracker.contexts.get(tracker.current_actor()) != attempt['request']):
                return
        if (attempt is self.executing and
                attempt.get('cancel_cleanup', {}).get('state') == 'running'):
            return  # Only the synchronous cleanup owner may finish its park.
        if attempt.get('operation') == 'home':
            self._check()  # A concurrent physical fault takes precedence over Cancel.
        attempt['cancel_phase'] = label[:160]
        error = getattr(self.printer, 'command_error', RuntimeError)
        name = 'Homing' if attempt.get('operation') == 'home' else 'Calibration'
        raise error(name + ' cancellation requested; stopped ' + label[:160])

    def _initialize_heater_ownership(self):
        if self._heater_ownership is not None:
            return  # Ready may be delivered more than once; never wrap twice.
        try:
            import greenlet
            heaters = self.printer.lookup_object('heaters').heaters
            self._heater_ownership = CalibrationHeaterOwnership(heaters, greenlet.getcurrent)
            self._heater_ownership_error = ''
        except Exception as error:
            self._heater_ownership_error = str(error)
            logging.warning('Calibration heater ownership unavailable: %s; selective failure cleanup cannot be confirmed', error)

    @contextmanager
    def _heater_execution(self, owner):
        tracker = self._heater_ownership
        if tracker is None:
            yield
        else:
            with tracker.executing(owner):
                yield

    def _cool_failed_attempt(self, owner):
        if self._heater_ownership is None:
            logging.warning('Calibration failure heater cleanup unavailable: %s; check heater targets', self._heater_ownership_error)
            return
        self._heater_ownership.cool(owner)

    def _cleanup_failed_heaters(self, owner):
        self.nozzle_scrub.attempt_failed(self.failure)
        self.progress.idle()
        try:
            self._cool_failed_attempt(owner)
        except Exception:
            logging.exception('Unable to turn off owned calibration heaters')
            self.printer.invoke_shutdown(
                'Calibration failed and heater cleanup failed. Check the preceding errors before restarting.')

    def _clear_owned_mesh_progress(self, command, attempt):
        """Clear G29's runtime marker when its normal trailing command is skipped."""
        if (not re.fullmatch(r'G29(?: BED=[0-9]{2,3})?', command) or attempt is None
                or attempt is not self._current_attempt
                or attempt is not self.executing or not self.active
                or (self.printer.lookup_object('AFC', None) is not None
                        or (self.printer.lookup_object('openace', None) is not None
                            and openace_local_owner(self.printer) is None))):
            return
        macro = self.printer.lookup_object('gcode_macro G29', None)
        variables = getattr(macro, 'variables', None)
        if isinstance(variables, dict) and 'bed_leveling' in variables:
            # Match SET_GCODE_VARIABLE's copy-on-write semantics. This is not
            # a saved setting or a successful calibration notification.
            macro.variables = dict(variables, bed_leveling=False)

    def _cleanup_cancelled_attempt(self, attempt):
        """No reactor callback calls this. Only the unwound command owner does.

        Never home or force a position for cleanup. A doubtful mount/reference
        leaves the head in place with an explicit incomplete result. No motor
        disable or restart is used, and no unfinished calibration is saved.
        """
        if (attempt is not self._current_attempt or not attempt.get('cancel_requested')
                or attempt.get('cancel_cleanup') is not None):
            return
        result = {'state': 'running', 'offsets': 'not_needed', 'park': 'not_attempted', 'error': ''}
        attempt['cancel_cleanup'] = result
        errors = []
        if attempt.get('cancel_motion_error'):
            errors.append(attempt['cancel_motion_error'])
        if self._heater_ownership is None:
            errors.append('Owned heater cool-down could not be confirmed')
        if attempt.get('offset_stage'):
            snapshot = self.offset_snapshot
            if snapshot.request == attempt['request'] and snapshot.restore():
                result['offsets'] = 'restored'
            else:
                result['offsets'] = 'unconfirmed'
                errors.append('Stored offsets could not be restored; inspect before printing')
        printer = self.printer
        material_owner = printer.lookup_object('wm_material', None)
        material_session = getattr(material_owner, 'session_id', None)
        generation = getattr(material_owner, '_command_generation', 0)
        def finish_toolchange():
            saved = printer.lookup_object('save_variables', None)
            variables = saved.get_status(printer.get_reactor().monotonic()).get('variables', {}) if saved is not None else {}
            if variables.get('changing_tool') is None or variables.get('changing_tool') == 0:
                return
            try:
                from .wmp_stop_points import finish_cancelled_toolchange
            except ImportError:
                from wmp_stop_points import finish_cancelled_toolchange
            result['toolchange'] = 'unconfirmed'
            result['toolchange'] = finish_cancelled_toolchange(printer, lambda:
                attempt is self._current_attempt and attempt is self.executing and self.active
                and getattr(printer.lookup_object('wmp_recovery', None), 'calibration', None) is self
                and printer.lookup_object('wm_material', None) is material_owner
                and getattr(material_owner, 'session_id', None) == material_session
                and getattr(material_owner, '_command_generation', 0) == generation)
        try:
            toolhead = printer.lookup_object('toolhead', None)
            wait = getattr(toolhead, 'wait_moves', None)
            if not callable(wait):
                raise ValueError('Motion completion unavailable; automatic park skipped')
            wait()  # Includes an admitted travel even when every head is docked.
            if attempt.get('operation') == 'home':
                if not attempt.get('cancel_phase'):
                    # A real native G28 fault can disable motors. A concurrent
                    # Cancel alone is not evidence of a safe held boundary.
                    raise ValueError('Homing failed before a confirmed cancellation boundary; motor holding is unconfirmed')
                if printer.is_shutdown() or getattr(printer, 'quick_stop_flag', False):
                    raise ValueError('Printer is stopped; homing hold could not be confirmed')
                if any(printer.lookup_object(owner, None) is not None for owner in ('openace', 'AFC')):
                    raise ValueError('Tool owner changed; homing hold could not be confirmed')
                if errors:
                    raise ValueError('; '.join(errors))
                finish_toolchange()
                result.update(state='complete', park='held', error='')
                return
            if attempt.get('cancel_motion_error'):
                raise ValueError('Vibration cleanup unconfirmed; automatic park skipped')
            if printer.is_shutdown() or getattr(printer, 'quick_stop_flag', False):
                raise ValueError('Printer is stopped; automatic park skipped')
            if (printer.lookup_object('AFC', None) is not None
                    or (printer.lookup_object('openace', None) is not None
                        and openace_local_owner(printer) is None)):
                raise ValueError('Tool owner changed; automatic park skipped')
            ace_owner = printer.lookup_object('openace', None)
            if ace_owner is not None:
                variables = printer.lookup_object('save_variables').get_status(printer.get_reactor().monotonic())['variables']
                if variables.get('changing_tool', 0) or variables.get('fail_flag', 0):
                    errors.append('Check the head coupling before using the printer')
                # Stop owns the drained calibration only. Docking a loaded
                # head would require a separate openACE-coordinated operation.
                result.update(state='incomplete' if errors else 'complete',
                              park='held', error='; '.join(errors)[:512])
                self.nozzle_scrub.cancel_cleanup_result(attempt['request'], not errors, result['error'])
                return
            now = printer.get_reactor().monotonic()
            material = printer.lookup_object('wm_material', None)
            observe = getattr(material, '_attachment', None)
            if not callable(observe):
                raise ValueError('Head attachment unavailable; automatic park skipped')
            attachment = observe(now)
            variables = printer.lookup_object('save_variables').get_status(now)['variables']
            if variables.get('fail_flag', 0) != 0:
                raise ValueError('Coupling fault unresolved; automatic park skipped')
            if attachment == {'state': 'empty', 'head': ''}:
                if variables.get('current_extruder') != 99:
                    raise ValueError('Saved head and attachment disagree; automatic park skipped')
                result['park'] = 'already_docked'
            else:
                toolhead = printer.lookup_object('toolhead')
                if any(axis not in toolhead.get_status(now)['homed_axes'] for axis in 'xyz'):
                    raise ValueError('Homing incomplete; automatic park skipped')
                recovery = printer.lookup_object('wmp_recovery', None)
                if recovery is None or not recovery.get_status(now).get('z_reference_valid', False):
                    raise ValueError('Z reference unverified; automatic park skipped')
                variables = printer.lookup_object('save_variables').get_status(now)['variables']
                head = variables.get('current_extruder')
                if (type(head) is not int or head not in range(4)
                        or attachment != {'state': 'attached', 'head': 'h%d' % head}
                        or variables.get('fail_flag', 0) != 0):
                    raise ValueError('Head attachment or coupling fault unverified; automatic park skipped')
                # The existing shared dock path keeps its guards and atomic
                # lock/unlock strokes. It must not silently home for cleanup.
                self.gcode.run_script_from_command('PARK_CURRENT_TOOL')
                toolhead.wait_moves()
                now = printer.get_reactor().monotonic()
                saved = printer.lookup_object('save_variables').get_status(now)['variables']
                if (observe(now) != {'state': 'empty', 'head': ''}
                        or saved.get('current_extruder') != 99 or saved.get('fail_flag', 0) != 0):
                    raise ValueError('Docking did not confirm an empty carriage and clear coupling state')
                result['park'] = 'parked'
            finish_toolchange()
        except Exception as error:
            result['park'] = 'unconfirmed'
            errors.append(str(error)[:256])
        result['error'] = '; '.join(errors)[:512]
        result['state'] = 'incomplete' if errors else 'complete'
        self.nozzle_scrub.cancel_cleanup_result(attempt['request'], not errors, result['error'])
