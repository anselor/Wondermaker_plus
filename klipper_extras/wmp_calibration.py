# SPDX-License-Identifier: GPL-3.0-or-later
"""Calibration commands, attempts and heater ownership."""
import logging
from math import isfinite


import re

import uuid


import os


try:
    from . import wmp_calibration_outcome
    from .wmp_calibration_checkpoint import Checkpoints
    from .wmp_raw_homing import RawHoming
    from .wmp_calibration_progress import CalibrationProgress
    from .wmp_nozzle_scrub import NozzleScrubCommands
    from .wmp_nozzle_touch import NozzleTouch
    from .wmp_offset_snapshot import OffsetSnapshot
    from .wmp_probe_editor import ProbeEditorCommands
    from .wmp_openace_adapter import openace_local_owner, foreign_motion_owner
except ImportError:
    import wmp_calibration_outcome
    from wmp_calibration_checkpoint import Checkpoints
    from wmp_raw_homing import RawHoming
    from wmp_calibration_progress import CalibrationProgress
    from wmp_nozzle_scrub import NozzleScrubCommands
    from wmp_nozzle_touch import NozzleTouch
    from wmp_offset_snapshot import OffsetSnapshot
    from wmp_probe_editor import ProbeEditorCommands
    from wmp_openace_adapter import openace_local_owner, foreign_motion_owner


try:
    from .wmp_bed_level import BedLevelSweep
    from .wmp_bed_tramming import BedTrammingStages, needs_adjustment
except ImportError:
    from wmp_bed_level import BedLevelSweep
    from wmp_bed_tramming import BedTrammingStages, needs_adjustment

try:
    from .wmp_calibration_cleanup import CalibrationHeaterOwnership, CalibrationCleanup  # noqa: F401  re-exported
except ImportError:
    from wmp_calibration_cleanup import CalibrationHeaterOwnership, CalibrationCleanup  # noqa: F401  re-exported


class CalibrationCommands(CalibrationCleanup):
    """Keep separately queued calibration stages within their invocation.

    Sequenced Maintenance attempts can retire a refusal before any execution.
    Failures retire their attempt; a new bound request rechecks live conditions.
    Unbound legacy tails remain stopped until an explicit bound request starts.
    """
    COMMAND = re.compile(
        r'(?:G28|G29(?: BED=[0-9]{2,3})?|M400|M106 S255|G1 X150 Y150|SHAPER_CALIBRATE|'
        r'PARK_CURRENT_TOOL|SAVE_CONFIG|_WMP_CALIBRATION_TOOL T=[0-3]|'
        r'PID_CALIBRATE HEATER=extruder[1-3]? TARGET=220|'
        r'NOZZLE_PREPARE S=(?:[1-9][0-9]?|[12][0-9]{2}|300) T=[0-3]|'
        r'NOZZLE_CALIBRATE_TOOL_OFFSET T=[0-3]|RAPID_MODE T=[0-3]|'
        r'_WMP_SCRUB_HEAD T=[0-3]|_WMP_SCRUB_HEAT T=[0-3]|_WMP_SCRUB_COOL(?: T=[0-3])?|'
        r'_WMP_SCRUB_END|_WMP_SCRUB_ATTENTION VALUE=[01]|_WMP_OFFSETS_RESTORE)')
    RAPID_MODE = re.compile(r'RAPID_MODE T=([0-3])')

    def __init__(self, printer, gcode, config=None):
        self.printer, self.gcode = printer, gcode
        self.failure = ''
        self.session = uuid.uuid4().hex
        self.checkpoint = ''
        self.active = False
        self._saving = False
        self._early_save_admitted = False
        self.save_result = {'protocol': 1, 'state': 'unconfirmed', 'session': '', 'request': '', 'error': ''}
        self._save_requests = set()
        self._attempts = {}  # Legacy v1 tombstones; never evict replay protection.
        self._current_attempt = None
        self._pending_cancel = None  # A Stop for a run whose first stage has not arrived.
        self.executing = None  # The bound attempt whose command is executing.
        self.checkpoints = Checkpoints(self)
        self.raw_homing = RawHoming(self)
        self.attempt_result = {}
        self._heater_ownership = None
        self._heater_ownership_error = 'heater tracking not initialized'
        register = getattr(printer, 'register_event_handler', None)
        if callable(register):
            register('klippy:ready', self._restore_save_result)
            register('klippy:ready', self._initialize_heater_ownership)
            register('klippy:ready', self.raw_homing.install)
        gcode.register_command('_WMP_CALIBRATION_COMMAND', self.cmd_run,
                               desc='Execute a stock calibration stage with failure latching')
        gcode.register_command('_WMP_HOME_COMMAND', self.cmd_home,
                               desc='Execute one standalone homing request')
        gcode.register_command('WMP_XY_PROBE_HEIGHT', self.cmd_xy_probe_height,
                               desc='Show the active X/Y offset probing height without moving')
        self.progress = CalibrationProgress(self)
        self.nozzle_scrub = NozzleScrubCommands(self, config)
        self.nozzle_touch = NozzleTouch(self, config)
        self.offset_snapshot = OffsetSnapshot(self)
        self.probe_editor = ProbeEditorCommands(self)
        self.bed_level = BedLevelSweep(printer) if callable(register) else None
        self.bed_level_result = {}
        self.tramming = BedTrammingStages(printer, gcode, self.nozzle_scrub)
        self.tramming.expired = self._tramming_cooled
        gcode.register_command('_WMP_BED_LEVEL', self.cmd_bed_level,
                               desc='Measure bed screw tilt in a calibration')
        webhooks = self.printer.lookup_object('webhooks', None)
        if webhooks is not None:
            webhooks.register_endpoint('wmp/calibration/cancel', self.handle_cancel)
        gcode.register_command('_WMP_OPERATION_STOP_POINT', self.cmd_stop_point,
                               desc='Observe operation cancellation outside native homing strokes')

    def bed_level_status(self):
        return {
            'protocol': int(self.bed_level is not None and
                            self.printer.lookup_object('screws_tilt_adjust', None) is not None),
            'result': dict(self.bed_level_result),
        }

    def _tramming_cooled(self):
        if self.bed_level_result.get('state') == 'cleaning':
            self.bed_level_result = dict(self.bed_level_result, state='cooled')

    def cmd_bed_level(self, gcmd):
        printer = self.printer
        find = printer.lookup_object
        if self.bed_level is None or find('screws_tilt_adjust', None) is None:
            raise gcmd.error('Bed screw positions are not configured')
        material = find('wm_material', None)
        def foreign_owner():
            # The local openACE rebuild is allowed; _check refuses while it has an operation.
            return foreign_motion_owner(printer)
        if material is None or foreign_owner():
            raise gcmd.error('Bed tramming requires WM+ or local openACE motion ownership')
        if (self.active or self.probe_editor.busy()
                or self._current_attempt is not None and self._current_attempt['state'] == 'pending'):
            raise gcmd.error('Finish the current operation before bed tramming')
        # STAGE=clean heats the probing head at the front for a brush and
        # leaves it hot for the next measurement; the default stage measures.
        stage = gcmd.get('STAGE', None) or 'measure'
        if stage not in ('measure', 'clean'):
            raise gcmd.error('STAGE must be measure or clean')
        attempt = self._attempt(gcmd, 'bed_level')
        self._current_attempt = self.attempt_result = attempt
        result = self.bed_level_result = {
            'session': self.session, 'request': attempt['request'],
            'state': 'preparing', 'point': 0, 'total': 4, 'stage': stage,
        }
        if attempt.get('cancel_requested'):
            self._cancel_before_execution(attempt)
            result.update(state='stopped', error='Stopped before preparing the printer.')
            return

        def stopped():
            return bool(attempt.get('cancel_requested'))

        def check_ownership():
            self._check(gcmd)
            sd = find('virtual_sdcard', None)
            if ((sd is not None and (sd.is_active() or sd.is_cmd_from_sd()))
                    or foreign_owner()
                    or material._print_cancel_active() or material._recovery_attempt_active()
                    or any(material._material_operation_active(name)
                           for name in ('filament_operation', 'toolhead_operation'))):
                raise gcmd.error('Wait for the current print or physical service before bed tramming')

        def attached_head(now):
            attached = material._attachment(now)
            head = attached.get('head', '')
            if attached.get('state') != 'attached' or head not in ('h0', 'h1', 'h2', 'h3'):
                return None
            return int(head[1])

        self.active, self.executing = True, attempt
        try:
            check_ownership()
            self.bed_level.configured_screws()
            head = find('toolhead')
            mesh = find('bed_mesh', None)
            before_mesh = mesh.get_mesh() if mesh is not None else None
            now = printer.get_reactor().monotonic()
            with self._heater_execution(attempt['request']):
                try:
                    self.check_cancel('before bed-level preparation', attempt)
                    attempt['executed'] = True
                    if not all(axis in head.get_status(now)['homed_axes'] for axis in 'xyz') or attached_head(now) is None:
                        self.gcode.run_script_from_command('G28')
                    self.check_cancel('after bed-level preparation', attempt)
                    check_ownership()
                    ready_head = attached_head(printer.get_reactor().monotonic())
                    if ready_head is None:
                        raise gcmd.error('Could not confirm an attached probe head')
                    if stage == 'clean':
                        result.update(state='heating', head=ready_head)
                        temperature = self.tramming.clean(
                            ready_head, lambda label: self.check_cancel(label, attempt))
                        result.update(state='cleaning', temperature=temperature)
                        attempt.update(state='complete', error='')
                        return
                    if mesh is not None:
                        self.gcode.run_script_from_command('BED_MESH_CLEAR')
                    self.tramming.ready_to_measure(ready_head)
                    # Each screw is re-probed in place when its set does not
                    # repeat (BedLevelSweep.POINT_ATTEMPTS).
                    result.update(self.bed_level.run(
                        ready_head=ready_head, stop_requested=stopped,
                        report_progress=lambda point, total: result.update(
                            state='measuring', point=point, total=total)))
                    if (result.get('state') == 'complete' and not stopped()
                            and needs_adjustment(result.get('rows'))):
                        # The plate comes off to reach the screws.
                        self.tramming.lower_bed()
                        result['lowered'] = True
                finally:
                    if stage == 'measure':
                        self.tramming.cool()
                    if mesh is not None and not printer.is_shutdown() and mesh.get_mesh() is not before_mesh:
                        mesh.set_mesh(before_mesh)
                        find('gcode_move').reset_last_position()
            if result['state'] == 'complete':
                attempt.update(state='complete', error='')
            else:
                attempt.update(state='failed', error=result.get('error', 'Measurement did not finish'))
                if result['state'] == 'stopped':
                    attempt['cancel_cleanup'] = {'state': 'complete', 'offsets': 'not_needed',
                                                 'park': 'held', 'error': ''}
        except printer.command_error as error:
            result.update(state='stopped' if stopped() else 'failed', error=str(error))
            attempt.update(state='failed', error=str(error))
            if stopped():
                attempt['cancel_cleanup'] = {'state': 'complete', 'offsets': 'not_needed',
                                             'park': 'held', 'error': ''}
            raise
        finally:
            self.active, self.executing = False, None

    def xy_probe_height(self):
        calibrator = self.printer.lookup_object('tools_calibrate', None)
        read_position = getattr(calibrator, '_get_probe_position_var', None)
        if not callable(read_position):
            raise ValueError('X/Y offset probing height is unavailable')
        saved = self.printer.lookup_object('save_variables', None)
        entry = getattr(saved, 'allVariables', {}).get('probe_position')
        try:
            position = read_position()
            if len(position) != 5 or not all(isfinite(value) for value in position):
                raise ValueError('invalid tool-setter coordinates')
        except (TypeError, ValueError, OverflowError) as error:
            raise ValueError('Invalid X/Y offset probing position') from error
        source = 'saved probe_position' if isinstance(entry, (str, list, tuple)) else 'tools_calibrate configuration'
        return {'base_mm': position[2], 'source': source}

    def cmd_xy_probe_height(self, gcmd):
        try:
            observation = self.xy_probe_height()
        except ValueError as error:
            raise gcmd.error(str(error)) from error
        gcmd.respond_info('X/Y side-probing base height is %.3f mm (%s).'
                          % (observation['base_mm'], observation['source']))

    def cmd_stop_point(self, gcmd):
        phase = gcmd.get('PHASE', '')
        labels = {'before_z_homing': 'before Z homing',
                  'before_z_positioning': 'before Z homing positioning',
                  'tool_homed': 'after tool-service homing',
                  'tool_z_homed': 'after tool-service Z reference',
                  'before_tool_dock': 'before tool docking',
                  'tool_docked': 'after verified tool docking',
                  'before_tool_wipe': 'before nozzle wiping',
                  'tool_wiped': 'after nozzle wiping'}
        if phase not in labels:
            raise gcmd.error('Unknown operation stop point PHASE=' + str(phase)[:80])
        try:
            from .wmp_stop_points import check_operation_boundary
        except ImportError:
            from wmp_stop_points import check_operation_boundary
        check_operation_boundary(self.printer, labels[phase], phase)

    def _restore_save_result(self):
        """Nothing is restored; the loaded configuration shows what was saved."""

    def _discard_save_evidence(self, store):
        # Best effort: failure of a diagnostic cleanup must not replace the
        # actual SAVE_CONFIG error or veto a requested configuration write.
        if store is None:
            return ''
        try:
            store.discard()
        except Exception as error:
            logging.warning('Unable to discard calibration save evidence: %s', error)
            return '; previous diagnostic evidence could not be removed: ' + str(error)[:160]
        return ''

    def _save_evidence_warning(self, store, error):
        warning = ('Calibration save evidence unavailable: ' + str(error)[:256]
                   + self._discard_save_evidence(store))
        self.save_result.update(state='unconfirmed', error=warning)
        logging.warning('%s; configuration save result must be checked after restart', warning)

    def _prepare_save(self, gcmd, request):
        """Record the save for the screen. SAVE_CONFIG saves every pending change."""
        self.save_result.update(session=self.session, request=request, state='pending', error='')
        return None, None, False

    def _save_with_receipt(self, gcmd, store, record, evidence_ok, allow_fail_flag=False):
        self.gcode.run_script_from_command('SAVE_CONFIG')
        self.save_result.update(state='saved', error='')

    def _check(self, gcmd=None, fresh_action=False, allow_fail_flag=False):
        error = gcmd.error if gcmd is not None else getattr(self.printer, 'command_error', RuntimeError)
        if getattr(self, 'identification_blocked', False):
            raise error('Restart Klipper so the new head identification takes effect, then calibrate.')
        now = self.printer.get_reactor().monotonic()
        if self.printer.is_shutdown():
            raise error('Printer is shut down')
        if getattr(self.printer, 'quick_stop_flag', False):
            raise error('Printer quick-stop is active')
        state = self.printer.lookup_object('print_stats').get_status(now)['state']
        paused = self.printer.lookup_object('pause_resume').get_status(now)['is_paused']
        if state in ('printing', 'paused') or paused:
            raise error('Calibration requires an idle printer: ' + ('print_stats.state=' + str(state)[:80] if state in ('printing', 'paused') else 'pause_resume.is_paused=' + repr(paused)[:80]))
        rebuild = openace_local_owner(self.printer)
        if rebuild is not None and (rebuild.operation is not None or rebuild.job_active):
            raise error('Wait for the openACE operation to finish before calibrating')
        if fresh_action:
            material = self.printer.lookup_object('wm_material', None)
            begin = getattr(material, '_begin_explicit_physical_action', None)
            if begin is not None:
                begin('calibration')
        if allow_fail_flag:
            return  # Early save only; the flag is neither read nor written.
        variables = self.printer.lookup_object('save_variables').get_status(now)['variables']
        if int(variables.get('fail_flag', 0)) != 0:
            raise error('Tool change failed during calibration: fail_flag=%s' % repr(variables.get('fail_flag', 0))[:80])

    def _early_save_available(self, attempt):
        return wmp_calibration_outcome.early_save_available(attempt, self._current_attempt, self.printer)

    def save_admitted(self):
        """True only while this object executes a SAVE_CONFIG it admitted:
        the ordinary save (no failure latched) or the one early save of the
        current failed attempt. The restart gate asks nothing else."""
        return bool(self.active is True and self._saving is True
                    and (self.failure == '' or self._early_save_admitted is True))

    def attempt_status(self):
        return wmp_calibration_outcome.attempt_status(self.attempt_result, self._current_attempt, self.printer)

    def _admit_early_save(self, gcmd, attempt, sequence):
        return wmp_calibration_outcome.admit_early_save(
            gcmd, attempt, sequence, self._current_attempt, self.printer)

    def _attempt(self, gcmd, operation='calibration'):
        """Find or start the run this stage belongs to.

        REQUEST names the run; SEQUENCE 0 (or a REQUEST not seen before)
        starts it. Other request fields are ignored. Stages of a run that already stopped are skipped, so a
        queued stage never runs after a failure or Stop.
        """
        if operation == 'home' and foreign_motion_owner(self.printer):
            raise gcmd.error('Standalone homing is owned by another filament manager')
        sequence = gcmd.get('SEQUENCE', None)
        request = gcmd.get('REQUEST', '')
        if operation in ('home', 'bed_level') and (sequence is None or not re.fullmatch('[0-9a-f]{32}', request)):
            # Home and bed level are one command each; they need no stage binding.
            sequence, request = 0, uuid.uuid4().hex
        if sequence is None or not re.fullmatch('[0-9a-f]{32}', request):
            return None
        try:
            sequence = int(sequence)
        except ValueError:
            raise gcmd.error('SEQUENCE must be a whole number')
        attempt = self._attempts.get(request)
        if attempt is None or (sequence == 0 and attempt is not self.executing):
            if self.active:
                raise gcmd.error('Calibration command is already running')
            if len(self._attempts) >= 64:
                # Only the latest runs are kept, for status.
                for key in list(self._attempts)[:len(self._attempts) - 32]:
                    self._attempts.pop(key)
            attempt = wmp_calibration_outcome.new_attempt(self.session, request, operation=operation)
            self._attempts[request] = attempt
            if self._pending_cancel is not None and self._pending_cancel[1] == request:
                attempt['cancel_requested'] = True
            self._pending_cancel = None
        if self.active:
            raise gcmd.error('Calibration command is already running')
        if attempt['state'] != 'pending':
            if self._admit_early_save(gcmd, attempt, sequence):
                # Cleared when cmd_run ends, however it ends.
                self._early_save_admitted = True
                self.attempt_result = attempt
                attempt['next'] = sequence + 1
                return attempt
            raise gcmd.error('Calibration stopped: %s. Press Start to run it again.'
                             % (attempt['error'] or attempt['state']))
        self.attempt_result = attempt
        attempt['next'] = sequence + 1
        return attempt

    def _note_refused_save(self, gcmd, attempt, error):
        # A bound SAVE_CONFIG refused before its receipt was prepared still
        # names its run, so a screen waiting for that save can stop waiting.
        request = gcmd.get('REQUEST', '')
        if (attempt is None or attempt['request'] != request or gcmd.get('SESSION', '') != self.session
                or gcmd.get('HEX', '').lower() != b'SAVE_CONFIG'.hex()):
            return
        if self.save_result['state'] in ('pending', 'saved'):
            return  # A save is in progress or done; its receipt stands.
        self.save_result.update(session=self.session, request=request, state='unconfirmed',
                                error=str(error)[:512] or 'Calibration save was refused')

    def _reset_owners(self, request):
        """A new attempt is admitted. The scrub's cool-down may refuse the
        command; every owner is still reset, and every published request
        names the new attempt. The first error is raised afterwards."""
        error = None
        for reset in (self.nozzle_scrub.reset, self.progress.reset,
                      self.nozzle_touch.reset, self.offset_snapshot.take):
            try:
                reset(request)
            except Exception as exc:
                if error is None:
                    error = exc
        if error is not None:
            raise error

    def _already_homed(self):
        """Klipper reports X, Y and Z homed and WM+ holds a valid Z reference."""
        now = self.printer.get_reactor().monotonic()
        toolhead = self.printer.lookup_object('toolhead', None)
        recovery = self.printer.lookup_object('wmp_recovery', None)
        if toolhead is None or recovery is None:
            return False
        try:
            homed = toolhead.get_status(now).get('homed_axes', '')
            valid = recovery.get_status(now).get('z_reference_valid') is True
        except Exception:
            return False
        return all(axis in homed for axis in 'xyz') and valid

    def cmd_run(self, gcmd):
        return self._run_operation(gcmd, 'calibration')

    def cmd_home(self, gcmd):
        return self._run_operation(gcmd, 'home')

    def _run_operation(self, gcmd, operation, execute=None, home_axes=None, home_origin='request'):
        try:
            attempt = self._attempt(gcmd, operation)
        except Exception as refusal:
            attempt = self._attempts.get(gcmd.get('REQUEST', ''))
            if (not self.active and attempt is not None
                    and attempt['state'] == 'failed' and attempt['executed']):
                self._cleanup_failed_heaters(attempt['request'])
            self._note_refused_save(gcmd, attempt, refusal)
            raise
        if attempt is not None and attempt.get('cancel_requested') and not attempt['executed']:
            self._cancel_before_execution(attempt)
            return
        # Admitted by _admit_early_save: the one save after a failed offset stage.
        early_save = attempt is not None and attempt['state'] == 'failed'
        if self.failure:
            if attempt is not None and attempt['next'] == 1 and not attempt['executed']:
                self.failure = ''  # Explicit new attempt; recheck live conditions below.
            elif not early_save:
                error = 'Calibration stopped: %s. Press Start to run it again.' % self.failure
                self._note_refused_save(gcmd, attempt, error)
                raise gcmd.error(error)
        if self.probe_editor.busy() or self.active:
            error = ('Close or resolve the probe editor before another calibration'
                     if self.probe_editor.busy() else 'Calibration command is already running')
            if not self.active:
                self._early_save_admitted = False
            self._note_refused_save(gcmd, attempt, error)
            if attempt is not None:
                if attempt['executed']:
                    wmp_calibration_outcome.fail_attempt(attempt, error)
                    self.failure = error
                    if not self.active:
                        self._cleanup_failed_heaters(attempt['request'])
                else:
                    attempt.update(state='refused', error=error)
            raise gcmd.error(error)
        started = False
        bound_save = False
        command = ''
        try:
            encoded = gcmd.get('HEX', '')
            if not encoded or len(encoded) > 512 or not re.fullmatch('[0-9A-Fa-f]+', encoded):
                raise gcmd.error('Invalid calibration command encoding')
            command = bytes.fromhex(encoded).decode('ascii')
            if operation == 'home':
                if not re.fullmatch(r'G28(?: X| Y| X Y| Z)?', command):
                    raise gcmd.error('Standalone homing accepts only one supported G28 axis command')
            elif not self.COMMAND.fullmatch(command):
                raise gcmd.error('Unsupported calibration command')
            token = gcmd.get('TOKEN', '')
            if token and (command != 'M400' or not re.fullmatch('[0-9a-f]{32}', token)):
                raise gcmd.error('Invalid calibration checkpoint: ' + ('TOKEN only allowed with M400' if command != 'M400' else 'TOKEN must contain 32 lowercase hexadecimal characters'))
            session, request = gcmd.get('SESSION', ''), gcmd.get('REQUEST', '')
            bound_save = command == 'SAVE_CONFIG'
            if attempt is not None and bound_save and not attempt['executed']:
                # A new run that measured nothing must not save another run's partial results.
                raise gcmd.error('Nothing to save yet: run the calibration first.')
            self._check(gcmd, fresh_action=attempt is not None and not attempt['executed'],
                        allow_fail_flag=early_save)
            if attempt is not None and attempt is not self._current_attempt:
                previous = self._current_attempt
                if previous is not None and previous['state'] == 'pending':
                    previous.update(state='superseded', error='A newer calibration attempt was admitted')
                self._current_attempt = attempt
                self._reset_owners(attempt['request'])
            if not early_save:
                self.check_cancel('before ' + command, attempt)
            save = self._prepare_save(gcmd, request) if bound_save else None
            if command == 'SAVE_CONFIG':
                material = self.printer.lookup_object('wm_material', None)
                if material is not None:
                    # Admit before configfile writes; its later restart event
                    # alone is too late to protect persistent configuration.
                    material._restart_requested(None)
            if attempt is not None:
                if operation == 'home':
                    attempt['home_axes'] = home_axes or '/'.join(axis for axis in 'XYZ' if axis in command.split()[1:]) or 'X/Y/Z'
                    attempt['home_origin'] = home_origin
                attempt['executed'] = True
                wmp_calibration_outcome.note_admitted(attempt, command)
                if command == 'G28' or operation == 'home':
                    self.progress.set_homing()
                elif command == 'PARK_CURRENT_TOOL':
                    self.progress.set_docking()
            self._saving = command == 'SAVE_CONFIG'
            self.active = True
            started = True
            self.executing = attempt
            rapid = self.RAPID_MODE.fullmatch(command) if attempt is not None else None
            if rapid:
                self.progress.measure_started(int(rapid.group(1)))
            with self._heater_execution(attempt['request'] if attempt else 'legacy'):
                with self.checkpoints.stage(command, attempt):
                    if save is not None:
                        self._save_with_receipt(gcmd, *save, allow_fail_flag=early_save)
                    elif execute is not None:
                        execute()  # Raw Home retains the original parsed G28 object.
                    else:
                        if (operation == 'home' and command in ('G28', 'G28 Z')
                                and gcmd.get('CLEARANCE_RECOVERY', '0') == '1'
                                and attempt is not None and re.fullmatch('[0-9a-f]{32}', request)):
                            attempt['clearance_recovery'] = True
                        if operation == 'calibration' and command == 'G28' and self._already_homed():
                            # The stock worker homes before each type; skip it
                            # when every axis is homed with a valid Z reference.
                            pass
                        else:
                            self.gcode.run_script_from_command(command)
                    # A soft coupling fault is not a completed measurement.
                    # Check it before the type's atomic checkpoint can publish.
                    if save is None:
                        self._check(gcmd, allow_fail_flag=early_save)
            if attempt is not None and not early_save:
                # A normal, verified return establishes completion. A Cancel
                # delivered immediately afterwards stops the next stage, but
                # must not discard this type's already durable result.
                wmp_calibration_outcome.note_completed(attempt, command)
            if not early_save and command != 'SAVE_CONFIG':
                self.check_cancel('after ' + command, attempt)
            if operation == 'home':
                # One command owns this entire request. It cannot grow into a
                # calibration/save workflow or be replayed after completion.
                attempt.update(state='complete', error='')
                if self._heater_ownership is not None:
                    self._heater_ownership.release(attempt['request'])
                self.progress.idle()
            if token:
                self.checkpoint = token
            if rapid:
                self.progress.measure_completed(int(rapid.group(1)))
            if command == 'SAVE_CONFIG' and not early_save:
                # After an early save the attempt stays failed: its heaters were
                # turned off when it failed and the failure latch stays set.
                if self._heater_ownership is not None:
                    self._heater_ownership.release(attempt['request'] if attempt else 'legacy')
                self.progress.idle()
                if attempt is not None:
                    attempt.update(state='saved', error='')
        except Exception as exc:
            if started:
                self._clear_owned_mesh_progress(command, attempt)
            error = str(exc)[:512] or 'Calibration command failed'
            clean_refusal = attempt is not None and not attempt['executed']
            if clean_refusal:
                attempt.update(state='refused', error=error)
            elif attempt is not None:
                wmp_calibration_outcome.fail_attempt(attempt, error, saving=command == 'SAVE_CONFIG')
            if not clean_refusal:
                self.failure = error
            if bound_save:
                self.save_result.update(state='unconfirmed', error=error)
                self._note_refused_save(gcmd, attempt, error)
            if started or (attempt is not None and attempt['executed']):
                # Includes a later stage refused before dispatch: heaters from
                # earlier stages still belong to this now-stopped attempt.
                self._cleanup_failed_heaters(attempt['request'] if attempt else 'legacy')
                if attempt is not None:
                    self._cleanup_cancelled_attempt(attempt)
            raise
        finally:
            self._saving = False
            self._early_save_admitted = False
            self.active = False
            self.executing = None
            self.progress.measure_ended()


