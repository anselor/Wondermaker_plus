"""Wondermaker bottom-Z reference, shared by unhomed tool changes and recovery.

Native Z rail homing only: no homing_override, LEVELING pulse, XY or return.
See docs/z-recovery-investigation.md for the machine measurements.
"""
import logging
import hashlib
import json
import math
import copy
import configparser
import io
import re
import uuid
import sys
import os
import tempfile
import time
import fcntl
from contextlib import contextmanager


try:
    from .wmp_xy_homing import XYHoming
    from .wmp_calibration_records import ProbeSaveRecord, CalibrationSaveRecord
    from .wmp_probe_state import ProbeConfigChange, ProbeEditorReceipt
    from .wmp_probe_editor import ProbeEditorCommands
    from .wmp_calibration import CalibrationHeaterOwnership, CalibrationCommands
    from . import wmp_tool_probe
except ImportError:
    from wmp_xy_homing import XYHoming
    from wmp_calibration_records import ProbeSaveRecord, CalibrationSaveRecord
    from wmp_probe_state import ProbeConfigChange, ProbeEditorReceipt
    from wmp_probe_editor import ProbeEditorCommands
    from wmp_calibration import CalibrationHeaterOwnership, CalibrationCommands
    import wmp_tool_probe


class ClearanceStopped(Exception):
    """The operator stopped clearance before the next motion boundary."""


class BottomSwitchMissed(Exception):
    """A drained native seek completed without a bottom switch trigger."""


class ObservedBottomEndstop:
    def __init__(self, endstop):
        self._endstop = endstop
        self.wait_result = None

    def __getattr__(self, name):
        return getattr(self._endstop, name)

    def home_wait(self, end_time):
        result = self._endstop.home_wait(end_time)
        self.wait_result = result
        return result


def raise_for_clearance(printer, homing_move, *, clearance_confirmed, lift_mm, verified_travel_mm, stop_requested,
                        report_progress=lambda mm: None):
    """Run a probe-guarded lift with a temporary coordinate and no XY travel.

    The caller must own idle motion, verify near-bottom clearance, and establish
    that the attached nozzle is over a clear plate. A failed bottom seek is not
    evidence of any of those conditions.
    """
    if not clearance_confirmed:
        raise ValueError("Confirm the starting clearance before raising the bed")

    toolhead = printer.lookup_object("toolhead")
    kin = toolhead.get_kinematics()
    probe = printer.lookup_object("probe").mcu_probe
    toolhead.wait_moves()
    now = printer.get_reactor().monotonic()
    axes = toolhead.get_status(now)["homed_axes"]
    if not all(axis in axes for axis in "xy") or "z" in axes:
        raise ValueError("Expected positioned XY and unreferenced Z")
    if probe.multi != "OFF":
        raise ValueError("The nozzle probe is already in use")
    z_steps = {s.get_name() for s in kin.get_steppers() if s.is_active_axis("z")}
    if not z_steps or {s.get_name() for s in probe.get_steppers()} != z_steps:
        raise ValueError("The nozzle probe must guard every Z stepper")
    minimum, maximum = kin.rails[2].get_range()
    if not all(math.isfinite(value) for value in (lift_mm, verified_travel_mm, minimum, maximum)):
        raise ValueError("Expected finite Z travel limits")
    if not 0. < lift_mm <= min(verified_travel_mm, maximum - minimum):
        raise ValueError("Requested lift exceeds verified upward travel")

    if stop_requested():
        return "stopped"

    try:
        # This coordinate is used only by the owned guarded moves. It conveys no
        # physical position and is invalidated before releasing motion ownership.
        position = list(toolhead.get_position())
        position[2] = maximum
        toolhead.set_position(position, homing_axes=(2,))
        for segment in range(1, math.ceil(lift_mm / 2.) + 1):
            if stop_requested():
                return "stopped"
            target = list(toolhead.get_position())
            target[2] = maximum - min(2. * segment, lift_mm)
            if not 0. < toolhead.get_position()[2] - target[2] <= 2.01:
                raise ValueError("Unexpected Z position after clearance segment")
            endstop = ObservedProbe(probe)
            move = homing_move(printer, [(endstop, "probe")])
            try:
                # The proxy is deliberately distinct from the registered probe,
                # so the vendor event handlers do not prepare or finish it again.
                probe.probe_prepare(move)
                toolhead.wait_moves()
                if probe.query_endstop(toolhead.get_last_move_time()):
                    return "probe_already_triggered"
                move.homing_move(target, 2., probe_pos=True, check_triggered=False)
                toolhead.wait_moves()
                if endstop.triggered:
                    return "probe_contact"
            finally:
                probe.probe_finish(move)
                toolhead.wait_moves()
            report_progress(maximum - target[2])
        return "travel_limit"
    except Exception:
        printer.invoke_shutdown("Guarded bed clearance failed; Z position remains unknown")
        raise
    finally:
        kin.note_z_not_homed()


class ObservedProbe:
    """Retain whether the MCU stopped for contact or completed the segment."""

    def __init__(self, probe):
        self.probe = probe
        self.triggered = False
        self.get_steppers = probe.get_steppers

    def home_start(self, *args, **kwargs):
        return self.probe.home_start(*args, **kwargs)

    def home_wait(self, end_time):
        trigger_time = self.probe.home_wait(end_time)
        self.triggered = trigger_time > 0.
        return trigger_time


class BottomZ:
    PLATFORM_STALL = 'ZRU-C016: Platform lowering error. Restart and remove obstacles underneath.'
    STALL_RECEIPT_MAX_AGE = 1800.
    def __init__(self, config):
        self.printer = config.get_printer()
        self.gcode = self.printer.lookup_object('gcode')
        self.xy_homing = XYHoming(self.printer)
        self.valid = False
        self.active = False
        self.bottom_switch_missed = False
        self.clearance = {}
        self.clearance_stop = False
        self.platform_stall_pending = False
        self.calibration = CalibrationCommands(self.printer, self.gcode, config)
        self.identification = None
        webhooks = self.printer.lookup_object('webhooks', None)
        if webhooks is not None:
            webhooks.register_endpoint('wmp/identification/cancel', self.handle_identification_cancel)
            webhooks.register_endpoint('wmp/bed_clearance/stop', self.handle_clearance_stop)
        self.gcode.register_command('_WMP_IDENTIFY_HEADS', self.cmd_identify,
                                    desc='Identify physical heads and atomically save the complete mapping')
        self.printer.register_event_handler('klippy:connect', self._connect)
        self.printer.register_event_handler('klippy:ready', self._identification_ready)
        self.printer.register_event_handler('klippy:shutdown', self._handle_shutdown)
        self.printer.register_event_handler('klippy:firmware_restart', self._save_platform_stall)
        self.printer.register_event_handler('homing:home_rails_begin', self._home_begin)
        self.printer.register_event_handler('homing:home_rails_end', self._home_end)
        self.gcode.register_command('_WMP_RAISE_BED_CLEARANCE', self.cmd_raise_clearance)
        self.gcode.register_command('_WMP_HOME_Z_BOTTOM', self.cmd_home,
                                    desc='Home Z at the bottom endstop before X/Y travel')

    def _connect(self):
        enable = self.printer.lookup_object('stepper_enable').lookup_enable('stepper_z')
        enable.register_state_callback(self._motor_state)
        # Repeats tool-setter touches that trigger before the nozzle moves
        # (wmp_tool_probe.py); it installs only over the reviewed vendor source.
        try:
            wmp_tool_probe.install(self.printer)
        except Exception:
            logging.exception('WMP tool probe: false-trigger handling not installed')

    def _identification_ready(self):
        from .wmp_identification import IdentificationCommands
        self.identification = IdentificationCommands(self.printer, self.gcode, self.calibration)
        self.identification.check_startup()
        self._restore_platform_stall()

    def _standalone_clearance_idle(self):
        now = self.printer.get_reactor().monotonic()
        sd = self.printer.lookup_object('virtual_sdcard', None)
        return ((sd is None or not sd.get_status(now).get('is_active', False))
                and self.printer.lookup_object('wm_material', None) is not None
                and all(self.printer.lookup_object(name, None) is None for name in ('openace', 'AFC'))
                and not self.printer.lookup_object('pause_resume').get_status(now)['is_paused']
                and self.printer.lookup_object('print_stats').get_status(now)['state']
                    in ('standby', 'complete', 'cancelled', 'error'))

    def _handle_shutdown(self):
        self._invalidate()
        message, state = self.printer.get_state_message()
        if state == 'shutdown' and message.startswith('ZRU-C016:'):
            self.platform_stall_pending = self._standalone_clearance_idle()

    def _platform_stall_path(self):
        config_path = self.printer.get_start_args()['config_file']
        return os.path.join(os.path.dirname(os.path.abspath(config_path)),
                            '.wmp-platform-stall.json')

    def _save_platform_stall(self):
        # Keep disk IO out of the shutdown callback. A normal firmware restart
        # can carry only this one recovery hint into the new Klipper instance.
        if not self.platform_stall_pending:
            return
        path = self._platform_stall_path()
        temporary = None
        try:
            fd, temporary = tempfile.mkstemp(prefix='.wmp-platform-stall-',
                                              dir=os.path.dirname(path))
            with os.fdopen(fd, 'w') as stream:
                json.dump({'observed': time.monotonic()}, stream)
            os.replace(temporary, path)
        except OSError:
            logging.exception('Could not retain platform stall recovery for restart')
        finally:
            if temporary is not None and os.path.exists(temporary):
                os.unlink(temporary)

    def _restore_platform_stall(self):
        path = self._platform_stall_path()
        try:
            with open(path, encoding='utf-8') as stream:
                payload = stream.read(256)
            os.unlink(path)
        except FileNotFoundError:
            return
        except OSError:
            logging.exception('Could not consume platform stall recovery after restart')
            return
        if self.printer.get_start_args().get('start_reason') != 'firmware_restart':
            return
        try:
            age = time.monotonic() - json.loads(payload)['observed']
        except (ValueError, KeyError, TypeError):
            return
        if 0. <= age <= self.STALL_RECEIPT_MAX_AGE and self._standalone_clearance_idle():
            self.clearance = dict(ticket=uuid.uuid4().hex, sequence=0, state='blocked',
                                  origin='platform_stall', raised_mm=0., target_mm=0.)
            logging.info('Restored attended bed clearance offer after platform stall')

    def _invalidate(self, *args):
        self.valid = False
        self.bottom_switch_missed = False
        self.clearance_stop = True
        self.clearance = {}

    def _motor_state(self, print_time, enabled):
        if not enabled:
            self._invalidate()

    @staticmethod
    def _z_rail(rails):
        return any(s.get_name() == 'stepper_z' for r in rails for s in r.get_steppers())

    def _home_begin(self, homing_state, rails):
        if self._z_rail(rails):
            self._invalidate()

    def _home_end(self, homing_state, rails):
        if self._z_rail(rails):
            self.valid = True

    def get_status(self, eventtime):
        axes = self.printer.lookup_object('toolhead').get_status(eventtime)['homed_axes']
        editor = self.calibration.probe_editor
        calibration_active = self.calibration.active or editor.busy()
        active_reason = ''
        if self.calibration.active:
            active_reason = 'Calibration command is running'
        elif calibration_active:
            active_reason = 'Manual probe calibration is active: state=' + str(editor.state)[:80]
        return {'z_reference_valid': self.valid and 'z' in axes, 'homing': self.active,
                'bottom_switch_missed': self.bottom_switch_missed,
                'bed_clearance': dict(self.clearance),
                'platform_stall_recovery_pending': self.platform_stall_pending,
                'bed_clearance_protocol': 1,
                'calibration_failed': self.calibration.failure,
                'calibration_active': calibration_active,
                'calibration_active_reason': active_reason,
                'probe_editor': self.calibration.probe_editor.get_status(),
                'calibration_session': self.calibration.session,
                'calibration_checkpoint': self.calibration.checkpoint,
                'calibration_save_result': dict(self.calibration.save_result),
                'calibration_attempt_protocol': 1,
                'calibration_ticket_protocol': 1,
                'calibration_cancel_protocol': 2,
                'homing_operation_protocol': 1,
                'homing_raw_protocol': int(self.calibration.raw_homing.installed),
                'calibration_checkpoint_protocol': 1,
                'calibration_next_ticket': str(self.calibration._ticket_counter + 1),
                'calibration_attempt': self.calibration.attempt_status(),
                'nozzle_scrub': self.calibration.nozzle_scrub.get_status(),
                'calibration_progress': self.calibration.progress.get_status(),
                'nozzle_touch': self.calibration.nozzle_touch.get_status(),
                'identification': self.identification.get_status() if self.identification else
                    {'protocol': 2, 'state': 'idle', 'steps': [], 'failure': '', 'restart_required': False}}

    def handle_identification_cancel(self, request):
        if self.identification is None:
            raise request.error('Head identification is not available')
        self.identification.handle_cancel(request)

    def cmd_identify(self, gcmd):
        if self.identification is None:
            from .wmp_identification import IdentificationCommands
            self.identification = IdentificationCommands(self.printer, self.gcode, self.calibration)
        self.identification.dispatch(gcmd)

    @contextmanager
    def _native_bottom_reference(self, native, allow_missed=False):
        # Native homing owns both seeks and the retract. Its step history uses
        # nominal times, while this vendor MCU can execute late steps later.
        # Negative overshoot is impossible for this positive-only seek: anchor
        # the successfully stopped physical endstop instead of reversing retract.
        # This references the actual halt, not a reconstructed switch-edge time;
        # physical stopping overshoot remains a qualification limit. It does not
        # repair host scheduling latency. Native slow second seek is retained.
        namespace = getattr(native.cmd_G28, '__globals__', {})
        original = namespace.get('HomingMove')
        if original is None:  # Injected/non-native command providers have no factory.
            yield
            return
        owner = self
        first_seek = True

        class BottomReferenceMove(original):
            def homing_move(move, movepos, speed, probe_pos=False,
                            triggered=True, check_triggered=True):
                nonlocal first_seek
                observed = None
                if (allow_missed and first_seek and owner.active
                        and move.printer is owner.printer and not probe_pos
                        and triggered and check_triggered and len(move.endstops) == 1
                        and move.endstops[0][1] == 'z'):
                    endstop, name = move.endstops[0]
                    observed = ObservedBottomEndstop(endstop)
                    original_endstops = move.endstops
                    move.endstops = [(observed, name)]
                first_seek = False
                try:
                    result = super().homing_move(
                        movepos, speed, probe_pos, triggered,
                        check_triggered if observed is None else False)
                finally:
                    if observed is not None:
                        move.endstops = original_endstops
                if observed is not None:
                    if observed.wait_result == 0.:
                        raise BottomSwitchMissed()
                    if not (observed.wait_result is not None
                            and math.isfinite(observed.wait_result)
                            and observed.wait_result > 0.):
                        raise owner.printer.command_error('Invalid bottom endstop receipt')
                # The native end event also runs on error; only a successful
                # return establishes this correction's authority.
                positions = move.stepper_positions
                if (owner.active and move.printer is owner.printer
                        and not probe_pos and triggered and check_triggered
                        and len(positions) == 1 and all(p.stepper_name == 'stepper_z'
                                              and p.endstop_name == 'z' for p in positions)
                        and any(p.halt_pos < p.trig_pos for p in positions)):
                    position = list(move.toolhead.get_position())
                    position[2] = movepos[2]
                    move.toolhead.set_position(position)
                    for p in positions:
                        logging.warning('WMP bottom Z: negative nominal history correction '
                                        'halt=%s trigger=%s; anchor stopped endstop at Z=%s',
                                        p.halt_pos, p.trig_pos, movepos[2])
                        # Final native rail callbacks must use the same actual
                        # stopped reference, not the invalid nominal history.
                        p.trig_pos = p.halt_pos
                return result

        namespace['HomingMove'] = BottomReferenceMove
        try:
            yield
        finally:
            namespace['HomingMove'] = original

    def handle_clearance_stop(self, request):
        ticket = request.get_str('ticket')
        sequence = request.get_int('sequence')
        if (ticket != self.clearance.get('ticket') or sequence != self.clearance.get('sequence')
                or self.clearance.get('state') not in ('raising', 'stopping')):
            raise request.error('Bed clearance lift is no longer active')
        self.clearance_stop = True
        self.clearance['state'] = 'stopping'
        request.send({'ticket': ticket, 'sequence': sequence, 'state': 'stopping'})

    def _clearance_position(self, require_xy=True):
        now = self.printer.get_reactor().monotonic()
        material = self.printer.lookup_object('wm_material', None)
        if (self.printer.is_shutdown() or material is None
                or any(self.printer.lookup_object(name, None) is not None for name in ('openace', 'AFC'))
                or self.active or self.calibration.active or self.calibration.probe_editor.busy()
                or any(material._material_operation_active(kind)
                       for kind in ('filament_operation', 'toolhead_operation'))
                or self.printer.lookup_object('pause_resume').get_status(now)['is_paused']
                or self.printer.lookup_object('print_stats').get_status(now)['state']
                   not in ('standby', 'complete', 'cancelled', 'error')):
            raise ValueError('Bed clearance requires an idle standalone printer')
        attachment = material._attachment(now)
        saved = self.printer.lookup_object('save_variables').get_status(now)['variables']
        if (attachment.get('state') != 'attached' or saved.get('fail_flag', 0) != 0
                or attachment.get('head') != 'h%s' % saved.get('current_extruder')):
            raise ValueError('Verify the mounted head before raising the bed')
        toolhead = self.printer.lookup_object('toolhead')
        axes = toolhead.get_status(now)['homed_axes']
        if 'z' in axes or (require_xy and not all(axis in axes for axis in 'xy')):
            raise ValueError('The carriage position is unavailable or Z is already homed')
        mesh = self.printer.lookup_object('configfile').get_status(now)['settings']['bed_mesh']
        minimum, maximum = mesh['mesh_min'], mesh['mesh_max']
        if len(minimum) != 2 or len(maximum) != 2 or any(
                not math.isfinite(lo) or not math.isfinite(hi) or lo >= hi
                for lo, hi in zip(minimum, maximum)):
            raise ValueError('The configured plate bounds are unavailable')
        return toolhead, tuple((lo + hi) / 2. for lo, hi in zip(minimum, maximum))

    def cmd_raise_clearance(self, gcmd):
        ticket = gcmd.get('TICKET', '')
        sequence = gcmd.get_int('SEQUENCE', minval=0)
        record = self.clearance
        if (not ticket or ticket != record.get('ticket') or sequence != record.get('sequence')
                or record.get('state') not in ('blocked', 'clear', 'probe_already_triggered')
                or gcmd.get('CONFIRM', '0') != '1'):
            raise gcmd.error('Review the current bed clearance prompt before lifting')
        initial = record['raised_mm']
        if record.get('origin') == 'platform_stall' and initial < 25.:
            requested = 25. - initial
        else:
            requested = 150. - initial if initial < 150. else 25.
        try:
            toolhead, (x, y) = self._clearance_position(require_xy=False)
            travel = gcmd.get_float('CLEAR_MM', minval=requested)
            minimum, maximum = toolhead.get_kinematics().rails[2].get_range()
            if not math.isfinite(travel) or initial + requested > maximum - minimum:
                raise ValueError('The requested lift exceeds confirmed clearance or configured Z travel')
            native = self.printer.lookup_object('homing')
            homing_move = getattr(native.cmd_G28, '__globals__', {}).get('HomingMove')
            if homing_move is None:
                raise ValueError('The native guarded seek is unavailable')
        except (ValueError, KeyError, TypeError) as error:
            raise gcmd.error(str(error))
        record.update(state='raising', sequence=sequence + 1, target_mm=initial + requested)
        self.clearance_stop = False

        def check_stop():
            if self.clearance is not record or self.clearance_stop:
                raise ClearanceStopped()

        try:
            toolhead.wait_moves()
            check_stop()
            axes = toolhead.get_status(self.printer.get_reactor().monotonic())['homed_axes']
            if not all(axis in axes for axis in 'xy'):
                self.xy_homing.cmd_home(gcmd, extra_guard=check_stop)
            check_stop()
            self._clearance_position()
            toolhead.manual_move([x, y, None], 20.)
            toolhead.wait_moves()
            if self.clearance is not record or self.clearance_stop:
                if self.clearance is record:
                    record['state'] = 'clear'
                return
            self._clearance_position()
            result = raise_for_clearance(
                self.printer, homing_move, clearance_confirmed=True,
                lift_mm=requested, verified_travel_mm=travel,
                stop_requested=lambda: self.clearance is not record or self.clearance_stop,
                report_progress=lambda mm: record.update(raised_mm=initial + mm))
            if result in ('stopped', 'travel_limit'):
                record['state'] = 'clear'
            else:
                record['state'] = 'probe_already_triggered' if result == 'probe_already_triggered' else 'contact'
            logging.info('Bed clearance lift ended: %s at %.1f of %.1f mm',
                         result, record['raised_mm'], record['target_mm'])
        except ClearanceStopped:
            if self.clearance is record:
                record['state'] = 'clear'
        except (ValueError, KeyError, TypeError) as error:
            if self.clearance is record:
                record['state'] = 'fault'
            raise gcmd.error(str(error))
        except Exception:
            if self.clearance is record:
                record['state'] = 'fault'
            raise

    def cmd_home(self, gcmd):
        # A preflight refusal has performed no homing. Only a failed started
        # home invalidates physical position and must retire queued movement.
        entered = started = False
        attempt = self.calibration.executing or {}
        clearance_request = attempt.get('request', '') if attempt.get('clearance_recovery') else ''
        recovery_ticket = gcmd.get('RECOVERY_TICKET', '')
        receipt = None
        if recovery_ticket:
            if (recovery_ticket != self.clearance.get('ticket')
                    or self.clearance.get('state') not in ('clear', 'contact')
                    or gcmd.get_int('SEQUENCE', minval=0) != self.clearance.get('sequence')
                    or gcmd.get('CONFIRM', '0') != '1'):
                raise gcmd.error('Confirm the obstruction is removed before homing Z')
            receipt = dict(self.clearance)
            receipt['sequence'] += 1
        try:
            now = self.printer.get_reactor().monotonic()
            ps = self.printer.lookup_object('print_stats').get_status(now)
            paused = self.printer.lookup_object('pause_resume').get_status(now)['is_paused']
            body = self.printer.lookup_object('gcode_macro START_PRINT').get_status(now)['print_body_ready']
            if receipt is not None and ps['state'] not in ('standby', 'complete', 'cancelled', 'error'):
                raise gcmd.error('Clearance rehoming requires an idle printer')
            if self.active or paused or (ps['state'] == 'printing' and body):
                raise gcmd.error('Cannot home Z at the bottom: ' + ('bottom-Z command already running' if self.active else 'pause_resume.is_paused=%r' % paused if paused else 'print_stats.state=printing and START_PRINT.print_body_ready=%r' % body))
            settings = self.printer.lookup_object('configfile').get_status(now)['settings']
            z = settings['stepper_z']
            if (settings['printer']['kinematics'] != 'corexy'
                    or z['endstop_pin'] != 'PD2' or z['homing_positive_dir'] is not True):
                raise gcmd.error('Bottom-Z homing requires corexy, physical PD2 and positive Z homing')
            # Native Klipper owns the configured endstop and retract distance;
            # differing valid travel values are not a different homing method.
            minimum = z.get('position_min', 0.)
            maximum = z.get('position_max', z['position_endstop'])
            endstop, retract = z['position_endstop'], z['homing_retract_dist']
            if (any(type(value) not in (int, float) or not math.isfinite(value)
                    for value in (minimum, maximum, endstop, retract))
                    or not minimum < endstop <= maximum or not 0 < retract < maximum - minimum):
                raise gcmd.error('Bottom-Z homing requires finite native Z bounds and retract within travel')
            inactive = []
            for name in ('LEVELING', 'GANTRY'):
                pin = self.printer.lookup_object('output_pin ' + name).get_status(now)
                if pin['value'] != 1:
                    inactive.append(name)
            if inactive:
                material = self.printer.lookup_object('wm_material', None)
                if (self.calibration.active or self.calibration.probe_editor.busy()
                        or (material is not None and any(material._material_operation_active(kind)
                            for kind in ('filament_operation', 'toolhead_operation')))):
                    raise gcmd.error('Cannot reset bottom-Z trigger pins during an active calibration or material operation')
                # Stock load_cell.cfg declares 1 as both idle and shutdown.
                # Restore that level without the stock low trigger pulse.
                for name in inactive:
                    self.gcode.run_script_from_command('SET_PIN PIN=%s VALUE=1' % name)
                    self.printer.lookup_object('toolhead').wait_moves()
                    observed = self.printer.lookup_object('output_pin ' + name).get_status(
                        self.printer.get_reactor().monotonic()).get('value')
                    if observed != 1:
                        raise gcmd.error('%s idle reset was not confirmed: value=%r; expected 1' % (name, observed))
            entered = True
            self.bottom_switch_missed = False
            self.clearance = dict(receipt, state='homing') if receipt is not None else {}
            self.active = True
            self.valid = False
            self.printer.lookup_object('toolhead').wait_moves()
            # Discard compensation without moving. Native home resets the Z
            # base to the retained homing offset; do not erase tool offsets.
            self.gcode.run_script_from_command('BED_MESH_CLEAR')
            self.gcode.run_script_from_command('STEPPER_DIAG_ENABLE CHIP=stepper_z')
            try:
                native = self.printer.lookup_object('homing')
                started = True
                with self._native_bottom_reference(native, allow_missed=(
                        (bool(clearance_request) or receipt is not None)
                        and ps['state'] in ('standby', 'complete', 'cancelled', 'error'))):
                    try:
                        native.cmd_G28(self.gcode.create_gcode_command('G28', 'G28 Z', {'Z': '0'}))
                    except BottomSwitchMissed:
                        toolhead = self.printer.lookup_object('toolhead')
                        toolhead.wait_moves()
                        toolhead.get_kinematics().note_z_not_homed()
                        missed = True
                    else:
                        missed = False
                self.printer.lookup_object('toolhead').wait_moves()
            finally:
                self.gcode.run_script_from_command('STEPPER_DIAG_DISABLE CHIP=stepper_z')
            if missed:
                self.bottom_switch_missed = True
                if receipt is None:
                    receipt = dict(ticket=uuid.uuid4().hex, request=clearance_request, sequence=0)
                self.clearance = dict(receipt, state='blocked', raised_mm=0., target_mm=0.)
            else:
                self.valid = True
                if receipt is not None:
                    self.clearance = dict(receipt, state='homed')
                logging.info('WMP recovery: native bottom Z home complete; no XY or upward return')
                gcmd.respond_info('WM+: Z homed at the bottom. The bed remains there; X/Y did not move.')
        except Exception:
            if entered:
                self.valid = False
            if started:
                self.printer.invoke_shutdown('Bottom-Z homing failed. Klipper shut down to block further recovery movement; check the preceding error.')
            raise
        finally:
            if entered:
                self.active = False
        if missed:
            raise gcmd.error('The bed could not reach the bottom switch.')


def load_config(config):
    return BottomZ(config)
