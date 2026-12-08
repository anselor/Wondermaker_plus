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
    from .wmp_probe_state import ProbeConfigChange, ProbeEditorReceipt
    from .wmp_probe_editor import ProbeEditorCommands
    from .wmp_calibration import CalibrationHeaterOwnership, CalibrationCommands
    from . import wmp_tool_probe
    from .wmp_bed_mesh_discard import BedMeshDiscard
except ImportError:
    from wmp_xy_homing import XYHoming
    from wmp_probe_state import ProbeConfigChange, ProbeEditorReceipt
    from wmp_probe_editor import ProbeEditorCommands
    from wmp_calibration import CalibrationHeaterOwnership, CalibrationCommands
    import wmp_tool_probe
    from wmp_bed_mesh_discard import BedMeshDiscard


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


# A load-cell stop before this much travel in a segment is a bad zero, not
# contact (as for tool-setter touches, wmp_tool_probe.MIN_TRAVEL).
CLEARANCE_MIN_TRAVEL = 0.1
CLEARANCE_MAX_REPEATS = 2


def raise_for_clearance(printer, homing_move, *, clearance_confirmed, lift_mm, verified_travel_mm, stop_requested,
                        report_progress=lambda mm: None, rezero=None):
    """Run a probe-guarded lift with a temporary coordinate and no XY travel.

    The caller must own idle motion, verify near-bottom clearance, and establish
    that the attached nozzle is over a clear plate. A failed bottom seek is not
    evidence of any of those conditions.

    A probe stop with less than CLEARANCE_MIN_TRAVEL in a segment repeats that
    segment after rezero() (slow load-cell zero), at most CLEARANCE_MAX_REPEATS
    times per segment; then the lift ends with "probe_unsettled". Any stop after real
    travel is contact.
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
        repeats = 0
        segment = 1
        while segment <= math.ceil(lift_mm / 2.):
            if stop_requested():
                return "stopped"
            target = list(toolhead.get_position())
            target[2] = maximum - min(2. * segment, lift_mm)
            start = toolhead.get_position()[2]
            if not 0. < start - target[2] <= 2.01:
                raise ValueError("Unexpected Z position after clearance segment")
            endstop = ObservedProbe(probe)
            move = homing_move(printer, [(endstop, "probe")])
            try:
                # The proxy is deliberately distinct from the registered probe,
                # so the vendor event handlers do not prepare or finish it again.
                probe.probe_prepare(move)
                if repeats:
                    # Replace the activate_gcode quick zero with a settled one.
                    rezero()
                toolhead.wait_moves()
                if probe.query_endstop(toolhead.get_last_move_time()):
                    return "probe_already_triggered"
                stopped = move.homing_move(target, 2., probe_pos=True, check_triggered=False)
                toolhead.wait_moves()
                if endstop.triggered:
                    travel = start - stopped[2]
                    logging.info("Bed clearance: probe stopped segment %d after %.4f mm (attempt %d; steps %s)",
                                 segment, travel, repeats + 1,
                                 ", ".join("%s=%d" % (p.stepper_name, p.trig_pos - p.start_pos)
                                           for p in getattr(move, "stepper_positions", ())))
                    if travel >= CLEARANCE_MIN_TRAVEL:
                        return "probe_contact"
                    if rezero is None or repeats >= CLEARANCE_MAX_REPEATS:
                        return "probe_unsettled"
                    repeats += 1
                    continue
            finally:
                probe.probe_finish(move)
                toolhead.wait_moves()
            report_progress(maximum - target[2])
            segment += 1
            repeats = 0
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
        # True only between home_rails_begin and home_rails_end for Z: the bed
        # is moving down in a homing seek.
        self.z_seek = False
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
        self.mesh_discard = BedMeshDiscard(self.printer, self._mesh_discard_busy)
        self.gcode.register_command('WMP_DISCARD_BED_MESH', self.mesh_discard.cmd_WMP_DISCARD_BED_MESH,
                                    desc='Discard an unsaved bed mesh and restore the saved one')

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

    def _mesh_discard_busy(self):
        """Why a bed mesh discard must wait, or '' when the printer is idle."""
        now = self.printer.get_reactor().monotonic()
        sd = self.printer.lookup_object('virtual_sdcard', None)
        if (self.printer.lookup_object('pause_resume').get_status(now)['is_paused']
                or self.printer.lookup_object('print_stats').get_status(now)['state'] in ('printing', 'paused')
                or (sd is not None and sd.get_status(now).get('is_active', False))):
            return 'Finish or cancel the print first.'
        if self.active or self.calibration.active or self.calibration.probe_editor.busy():
            return 'Wait for homing or calibration to finish.'
        material = self.printer.lookup_object('wm_material', None)
        if material is not None and (
                any(material._material_operation_active(kind) for kind in ('filament_operation', 'toolhead_operation'))
                or material._recovery_attempt_active()):
            return 'Wait for the current filament, head or recovery operation to finish.'
        return ''

    def _clearance_idle(self):
        """Live state only: no print running or paused and the SD file idle."""
        now = self.printer.get_reactor().monotonic()
        sd = self.printer.lookup_object('virtual_sdcard', None)
        return ((sd is None or not sd.get_status(now).get('is_active', False))
                and self.printer.lookup_object('wm_material', None) is not None
                and not self.printer.lookup_object('pause_resume').get_status(now)['is_paused']
                and self.printer.lookup_object('print_stats').get_status(now)['state']
                    in ('standby', 'complete', 'cancelled', 'error'))

    def _handle_shutdown(self):
        seeking, self.z_seek = self.z_seek, False
        self._invalidate()
        message, state = self.printer.get_state_message()
        # The stall sensor stays armed after the seek (stock G1 Z7 raise), so
        # only a stall during the downward seek leaves the bed low.
        if state == 'shutdown' and message.startswith('ZRU-C016:') and seeking:
            self.platform_stall_pending = self._clearance_idle()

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
        if 0. <= age <= self.STALL_RECEIPT_MAX_AGE and self._clearance_idle():
            self.clearance = dict(ticket=uuid.uuid4().hex, sequence=0, state='blocked',
                                  origin='platform_stall', raised_mm=0., target_mm=0.)
            logging.info('Restored attended bed clearance offer after platform stall')

    def _invalidate(self, *args):
        self.valid = False
        self.z_seek = False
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
            self.z_seek = True

    def _home_end(self, homing_state, rails):
        # A completed Z home ends every fault offer; the bed may move up next.
        if self._z_rail(rails):
            self.z_seek = False
            self.valid = True
            self.platform_stall_pending = False
            self.clearance = {}

    def bed_temperature_max(self):
        """Highest Bed Leveling temperature G29 BED= accepts (max_temp - 5)."""
        cached = getattr(self, '_bed_temperature_max', None)
        if cached is None:
            try:
                config = self.printer.lookup_object('configfile', None)
                settings = config.get_status(None)['settings'] if config is not None else {}
                cached = float(settings['heater_bed']['max_temp']) - 5
            except (KeyError, TypeError, ValueError, AttributeError):
                return 115.  # No heater_bed (yet): not cached, read again next time.
            self._bed_temperature_max = cached
        return cached

    def get_status(self, eventtime):
        try:
            xy_probe_height = self.calibration.xy_probe_height()
        except ValueError:
            xy_probe_height = {}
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
                'bed_raise_available': self._raise_offered(),
                'bed_mesh_discard_available': self.mesh_discard.available(),
                'bed_temperature_max': self.bed_temperature_max(),
                'clearance_home': self.clearance_home_pending(),
                'calibration_failed': self.calibration.failure,
                'calibration_active': calibration_active,
                'calibration_active_reason': active_reason,
                'probe_editor': self.calibration.probe_editor.get_status(),
                'calibration_session': self.calibration.session,
                'calibration_checkpoint': self.calibration.checkpoint,
                'calibration_save_result': dict(self.calibration.save_result),
                'calibration_attempt_protocol': 1,
                'calibration_cancel_protocol': 2,
                'homing_operation_protocol': 1,
                'homing_raw_protocol': int(self.calibration.raw_homing.installed),
                'calibration_checkpoint_protocol': 1,
                'calibration_attempt': self.calibration.attempt_status(),
                'nozzle_scrub': self.calibration.nozzle_scrub.get_status(),
                'xy_probe_height': xy_probe_height,
                'calibration_progress': self.calibration.progress.get_status(),
                'bed_level': self.calibration.bed_level_status(),
                'nozzle_touch': self.calibration.nozzle_touch.get_status(),
                'identification': self.identification_status()}

    def identification_status(self):
        if self.identification:
            return self.identification.get_status()
        return {'protocol': 2, 'state': 'idle', 'steps': [], 'failure': '', 'restart_required': False}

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
        """Stop a running lift. Request fields are ignored."""
        self.clearance_stop = True
        if self.clearance.get('state') in ('raising', 'stopping'):
            self.clearance['state'] = 'stopping'
            return request.send({'state': 'stopping'})
        request.send({'state': self.clearance.get('state', 'idle')})

    def _clearance_position(self, require_xy=True):
        now = self.printer.get_reactor().monotonic()
        material = self.printer.lookup_object('wm_material', None)
        if (self.printer.is_shutdown() or material is None
                or self.active or self.calibration.active or self.calibration.probe_editor.busy()
                or any(material._material_operation_active(kind)
                       for kind in ('filament_operation', 'toolhead_operation'))
                or self.printer.lookup_object('pause_resume').get_status(now)['is_paused']
                or self.printer.lookup_object('print_stats').get_status(now)['state']
                   not in ('standby', 'complete', 'cancelled', 'error')):
            raise ValueError('Wait until the printer is idle, then raise the bed.')
        attachment = material._attachment(now)
        if attachment.get('state') != 'attached':
            raise ValueError('No head is mounted. Mount a head before raising the bed.')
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

    # Offers exist only after a fault in a downward seek: a ZRU-C016 stall
    # restored after restart, or a bottom-switch miss in the WM+ bottom seek.
    FAULT_ORIGINS = ('platform_stall', 'bottom_switch')
    RAISE_STATES = ('blocked', 'clear', 'probe_already_triggered', 'probe_unsettled')

    def _raise_offered(self):
        """A fault offer is pending and the printer can run the guarded lift."""
        if (self.clearance.get('origin') not in self.FAULT_ORIGINS
                or self.clearance.get('state') not in self.RAISE_STATES):
            return False
        try:
            self._clearance_position(require_xy=False)
            return True
        except Exception:  # Status reads must never fail on a missing object.
            return False

    def clearance_home_pending(self):
        """Home Z must stay at the bottom while a clearance record is open."""
        return bool(self.clearance.get('state')) and self.clearance.get('state') != 'homed'

    def _clearance_rezero(self):
        """The slow load-cell zero, or None when the vendor macro is absent."""
        if self.printer.lookup_object('gcode_macro _LEVELING_TRIGGER_S', None) is None:
            return None
        return lambda: self.gcode.run_script_from_command('_LEVELING_TRIGGER_S')

    def cmd_raise_clearance(self, gcmd):
        # TICKET, SEQUENCE and CONFIRM are accepted from older screens and ignored.
        record = self.clearance
        if record.get('state') not in self.RAISE_STATES:
            raise gcmd.error('Raise bed is offered only after the bed fails to lower '
                             '(platform lowering error or bottom switch not reached).')
        sequence = record.get('sequence', 0)
        initial = record['raised_mm']
        # A fault offer starts with the 25 mm "Raise bed 25 mm" lift.
        if record.get('origin') in self.FAULT_ORIGINS and initial < 25.:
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
                report_progress=lambda mm: record.update(raised_mm=initial + mm),
                rezero=self._clearance_rezero())
            if result in ('stopped', 'travel_limit'):
                record['state'] = 'clear'
            elif result in ('probe_already_triggered', 'probe_unsettled'):
                record['state'] = result
            else:
                record['state'] = 'contact'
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

    def _log_bottom_switch(self):
        """Record whether the bottom switch (PD2) reads pressed before the seek."""
        try:
            toolhead = self.printer.lookup_object('toolhead')
            rail = toolhead.get_kinematics().rails[2]
            pressed = [bool(endstop.query_endstop(toolhead.get_last_move_time()))
                       for endstop, name in rail.get_endstops()]
            logging.info('WMP bottom Z: bottom switch %s before the seek',
                         'pressed' if all(pressed) else 'open' if not any(pressed) else 'mixed %s' % pressed)
        except Exception:
            logging.exception('WMP bottom Z: bottom switch state unavailable before the seek')

    def cmd_home(self, gcmd):
        # A preflight refusal has performed no homing. Only a failed started
        # home invalidates physical position and must retire queued movement.
        entered = started = False
        attempt = self.calibration.executing or {}
        clearance_request = attempt.get('request', '') if attempt.get('clearance_recovery') else ''
        recovery_ticket = gcmd.get('RECOVERY_TICKET', '')
        receipt = None
        # The ticket value, SEQUENCE and CONFIRM are not checked; the press is
        # the confirmation that the obstruction was removed.
        if recovery_ticket and self.clearance.get('state') in ('clear', 'contact'):
            receipt = dict(self.clearance)
            receipt['sequence'] = receipt.get('sequence', 0) + 1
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
            self._log_bottom_switch()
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
                self.z_seek = False
                self.gcode.run_script_from_command('STEPPER_DIAG_DISABLE CHIP=stepper_z')
            if missed:
                self.bottom_switch_missed = True
                if receipt is None:
                    receipt = dict(ticket=uuid.uuid4().hex, request=clearance_request, sequence=0,
                                   origin='bottom_switch')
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
