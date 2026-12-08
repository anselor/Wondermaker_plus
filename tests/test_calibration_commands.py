"""Calibration failure latching across independently queued vendor commands."""
import importlib.util
from pathlib import Path
from types import SimpleNamespace
import pytest

spec = importlib.util.spec_from_file_location('recovery_calibration', Path(__file__).resolve().parents[1] / 'klipper_extras/wmp_recovery.py')
module = importlib.util.module_from_spec(spec)
spec.loader.exec_module(module)


class Command:
    def __init__(self, text, token=''):
        self.token = token
        self.encoded = text.encode().hex()
    def get(self, key, default):
        return self.encoded if key == 'HEX' else self.token if key == 'TOKEN' else default
    error = RuntimeError


class Heater:
    def __init__(self, printer):
        self.printer, self.target_temp, self.control = printer, 0., object()
        self.fail_off = False
    def set_temp(self, target):
        if not target and self.fail_off:
            raise RuntimeError('heater cleanup error')
        if not target and self.target_temp:
            self.printer.off += 1
        self.target_temp = target
    def set_control(self, control):
        old = self.control
        self.control, self.target_temp = control, 0.
        return old
    def alter_target(self, target):
        self.target_temp = target


class Printer:
    def __init__(self):
        self.state, self.paused, self.shutdown, self.fail = 'standby', False, False, 0
        self.sent, self.off, self.handler = [], 0, None
        self.on_run = lambda command: None
        self.objects = {
            'print_stats': SimpleNamespace(get_status=lambda _: {'state': self.state}),
            'pause_resume': SimpleNamespace(get_status=lambda _: {'is_paused': self.paused}),
            'save_variables': SimpleNamespace(get_status=lambda _: {'variables': {'fail_flag': self.fail}}),
            'heaters': SimpleNamespace(turn_off_all_heaters=self.cool,
                heaters={name: Heater(self) for name in ('extruder', 'extruder2', 'heater_bed')}),
        }
    def cool(self):
        self.off += 1
    def lookup_object(self, name, default=None):
        return self.objects.get(name, default)
    def get_reactor(self):
        return SimpleNamespace(monotonic=lambda: 1)
    def is_shutdown(self):
        return self.shutdown
    def invoke_shutdown(self, message):
        self.shutdown = True
        self.shutdown_message = message
    def register_command(self, name, handler, **kwargs):
        self.handler = handler
    def run_script_from_command(self, command):
        self.sent.append(command)
        self.on_run(command)


def isolate_checkpoint_io(runner):
    # These tests isolate command/ownership behavior. Scoped disk publication
    # and rollback use retained config files in test_calibration_checkpoints.py.
    from contextlib import nullcontext
    runner.checkpoints = SimpleNamespace(stage=lambda command, attempt: nullcontext())


def setup():
    printer = Printer()
    runner = module.CalibrationCommands(printer, printer)
    isolate_checkpoint_io(runner)
    runner._heater_ownership = module.CalibrationHeaterOwnership(
        printer.objects['heaters'].heaters, lambda: 'test-dispatch')
    return printer, runner


@pytest.mark.parametrize('error_mode', ['exception', 'soft-flag', 'shutdown'])
def test_failed_stage_blocks_later_heads_dock_and_save(error_mode):
    p, runner = setup()
    def fail(command):
        p.objects['heaters'].heaters['extruder2'].set_temp(220)
        if error_mode == 'exception':
            raise RuntimeError('PID failed')
        if error_mode == 'soft-flag':
            p.fail = -3
        else:
            p.shutdown = True
    p.on_run = fail
    with pytest.raises(RuntimeError):
        runner.cmd_run(Command('PID_CALIBRATE HEATER=extruder2 TARGET=220'))
    assert runner.failure and not runner.active and p.off == 1
    p.on_run = lambda command: None
    p.fail, p.shutdown = 0, False  # cannot erase the operation latch via saved state
    for command in ['_WMP_CALIBRATION_TOOL T=3', 'G1 X150 Y150',
                    'NOZZLE_PREPARE S=220 T=0', 'PARK_CURRENT_TOOL', 'SAVE_CONFIG']:
        with pytest.raises(RuntimeError, match='Calibration stopped'):
            runner.cmd_run(Command(command))
    assert len(p.sent) == 1


@pytest.mark.parametrize('command', ['G28', 'G29', 'M400', 'M106 S255',
    'G1 X150 Y150', 'SHAPER_CALIBRATE', '_WMP_CALIBRATION_TOOL T=3',
    'PID_CALIBRATE HEATER=extruder TARGET=220',
    'PID_CALIBRATE HEATER=extruder3 TARGET=220', 'NOZZLE_PREPARE S=220 T=0',
    'NOZZLE_CALIBRATE_TOOL_OFFSET T=3', 'RAPID_MODE T=2', 'PARK_CURRENT_TOOL', 'SAVE_CONFIG'])
def test_successful_verified_commands_pass(command):
    p, runner = setup()
    runner.cmd_run(Command(command))
    assert p.sent == [command] and not runner.failure and not runner.active and p.off == 0


@pytest.mark.parametrize('command', ['G28\nSAVE_CONFIG', 'G1 X0', 'T0',
    'NOZZLE_PREPARE S=999 T=0', '_WMP_CALIBRATION_TOOL T=4',
    'PID_CALIBRATE HEATER=heater_bed TARGET=220', '', 'M112'])
def test_unexpected_commands_latch_without_dispatch(command):
    p, runner = setup()
    with pytest.raises((RuntimeError, ValueError)):
        runner.cmd_run(Command(command))
    assert runner.failure and p.sent == [] and p.off == 0


@pytest.mark.parametrize('field,value', [('state', 'printing'), ('state', 'paused'),
    ('paused', True), ('shutdown', True), ('fail', -3)])
def test_unsafe_entry_never_dispatches_or_changes_heaters(field, value):
    p, runner = setup()
    setattr(p, field, value)
    with pytest.raises(RuntimeError):
        runner.cmd_run(Command('G28'))
    assert runner.failure and not p.sent and not p.off


def test_heater_cleanup_failure_shuts_down_without_masking_original_error():
    p, runner = setup()
    heater = p.objects['heaters'].heaters['heater_bed']
    heater.fail_off = True
    def fail(command):
        heater.set_temp(55)
        raise RuntimeError('original calibration error')
    p.on_run = fail
    with pytest.raises(RuntimeError, match='original calibration error'):
        runner.cmd_run(Command('G29'))
    assert p.shutdown and 'heater cleanup failed' in p.shutdown_message
    assert runner.failure == 'original calibration error' and not runner.active
    with pytest.raises(RuntimeError, match='Calibration stopped'):
        runner.cmd_run(Command('SAVE_CONFIG'))
    assert p.sent == ['G29']


@pytest.mark.parametrize('encoded', ['0', 'gg', 'ff', '00', 'aa'*257])
def test_malformed_encoding_is_latched(encoded):
    p, runner = setup()
    command = Command('G28')
    command.encoded = encoded
    with pytest.raises((RuntimeError, ValueError, UnicodeError)):
        runner.cmd_run(command)
    assert runner.failure and not runner.active and not p.sent and not p.off


def test_all_stock_calibration_temperature_presets_are_accepted():
    import hashlib
    import struct
    client = Path(__file__).resolve().parents[1] / 'analysis/fw_1.1.13_payload/root/home/t13dp/TM_T1/bin/client'
    if not client.is_file():
        pytest.skip('exact vendor client required')
    data = client.read_bytes()
    assert hashlib.sha256(data).hexdigest() == 'b60c96c5caf980a127a3d284e5ac98e799dfd79691cb1a52aafd06fd818c4715'
    address = 0x384d0a8  # fila_extrude_temp, 18 signed integers
    phoff = struct.unpack_from('<Q', data, 32)[0]
    size, count = struct.unpack_from('<HH', data, 54)
    for index in range(count):
        segment = struct.unpack_from('<IIQQQQQQ', data, phoff+index*size)
        if segment[0] == 1 and segment[3] <= address < address+72 <= segment[3]+segment[5]:
            values = struct.unpack_from('<18i', data, segment[2]+address-segment[3])
            break
    else:
        pytest.fail('Stock calibration preset table is not file backed')
    p, runner = setup()
    for temperature in values:
        for head in range(4):
            runner.cmd_run(Command('NOZZLE_PREPARE S=%d T=%d' % (temperature, head)))
    assert len(p.sent) == 72 and not runner.failure


def test_checkpoint_is_published_only_after_successful_completion():
    p, runner = setup()
    token = 'a' * 32
    p.on_run = lambda _: (runner.checkpoint == '') or pytest.fail('early acknowledgement')
    runner.cmd_run(Command('M400', token))
    assert runner.checkpoint == token
    p.on_run = lambda _: setattr(p, 'fail', -3)
    with pytest.raises(RuntimeError):
        runner.cmd_run(Command('M400', 'b' * 32))
    assert runner.checkpoint == token
    p.fail = 0
    with pytest.raises(RuntimeError, match='Calibration stopped'):
        runner.cmd_run(Command('M400', 'c' * 32))
    assert runner.checkpoint == token


@pytest.mark.parametrize('command,token', [('G28', 'a'*32), ('M400', 'a'*31), ('M400', 'G'*32)])
def test_invalid_checkpoint_never_executes(command, token):
    p, runner = setup()
    with pytest.raises(RuntimeError, match='Invalid calibration checkpoint'):
        runner.cmd_run(Command(command, token))
    assert not p.sent and not runner.checkpoint and runner.failure


def test_identification_blocks_calibration_before_any_dispatch():
    p, runner = setup()
    runner.identification_blocked = True
    with pytest.raises(RuntimeError, match='head identification'):
        runner.cmd_run(Command('G28'))
    assert not p.sent


def test_save_admission_precedes_write_and_restart_permission_is_scoped():
    p, runner = setup()
    observed = []
    def admit(_):
        observed.append('admit')
        assert not runner.active and not runner._saving
    p.objects['wm_material'] = SimpleNamespace(_restart_requested=admit)
    def write(command):
        observed.append(command)
        assert runner.active and runner._saving
    p.on_run = write
    runner.cmd_run(Command('SAVE_CONFIG'))
    assert observed == ['admit', 'SAVE_CONFIG']
    assert not runner.active and not runner._saving


def test_refused_save_never_dispatches_config_write():
    p, runner = setup()
    def refuse(_):
        raise RuntimeError('Resolve managed operation')
    p.objects['wm_material'] = SimpleNamespace(_restart_requested=refuse)
    with pytest.raises(RuntimeError, match='Resolve managed operation'):
        runner.cmd_run(Command('SAVE_CONFIG'))
    assert not p.sent and not runner.active and not runner._saving


def test_failed_save_clears_restart_permission():
    p, runner = setup()
    def fail(_):
        assert runner._saving
        raise RuntimeError('write failed')
    p.on_run = fail
    with pytest.raises(RuntimeError, match='write failed'):
        runner.cmd_run(Command('SAVE_CONFIG'))
    assert not runner.active and not runner._saving and runner.failure


def test_stock_calibration_cannot_overlap_owned_probe_editor():
    p, runner = setup()
    p.objects['manual_probe'] = SimpleNamespace(status={'is_active': True})
    with pytest.raises(RuntimeError, match='probe editor'):
        runner.cmd_run(Command('G28'))
    assert p.sent == [] and not runner.failure


def test_quick_stop_refuses_calibration_before_dispatch():
    printer, runner = setup()
    printer.quick_stop_flag = True
    with pytest.raises(RuntimeError, match='quick-stop'):
        runner.cmd_run(Command('SAVE_CONFIG'))
    assert printer.sent == [] and not runner.active and printer.off == 0


class AttemptCommand(Command):
    def __init__(self, runner, text, request='a' * 32, sequence=0, session=None):
        super().__init__(text)
        self.binding = {'SESSION': runner.session if session is None else session,
                        'REQUEST': request, 'SEQUENCE': str(sequence)}
    def get(self, key, default):
        return self.binding.get(key, super().get(key, default))


def test_new_idle_attempt_supersedes_old_pending_without_global_hold():
    p, runner = setup()
    runner.cmd_run(AttemptCommand(runner, 'G28'))
    old = runner.attempt_result
    runner.cmd_run(AttemptCommand(runner, 'G28', request='b' * 32))
    assert not runner.failure and old['state'] == 'superseded' and old['executed']
    current = runner.attempt_result
    for text in ['M400', 'SAVE_CONFIG']:
        with pytest.raises(RuntimeError, match='Calibration stopped'):
            runner.cmd_run(AttemptCommand(runner, text, sequence=1))
    assert runner.attempt_result is current and p.sent == ['G28', 'G28']


@pytest.mark.parametrize('same_request', [True, False])
def test_competing_live_sequence_zero_preserves_executing_attempt(same_request):
    p, runner = setup()
    def during(_):
        original = dict(runner.attempt_result)
        competing = AttemptCommand(runner, 'G28', request=('a' if same_request else 'b') * 32)
        with pytest.raises(RuntimeError, match='already running'): runner.cmd_run(competing)
        assert runner.active and runner.attempt_result == original and not runner.failure
    p.on_run = during
    runner.cmd_run(AttemptCommand(runner, 'G28'))
    assert p.sent == ['G28'] and not runner.active and not runner.failure


def test_invalid_new_attempt_does_not_supersede_pending_attempt():
    p, runner = setup()
    runner.cmd_run(AttemptCommand(runner, 'G28'))
    old = runner.attempt_result
    p.paused = True
    with pytest.raises(RuntimeError): runner.cmd_run(AttemptCommand(runner, 'G28', request='b' * 32))
    assert old['state'] == 'pending' and not runner.failure
    p.paused = False
    runner.cmd_run(AttemptCommand(runner, 'M400', sequence=1))
    assert p.sent == ['G28', 'M400']


def test_new_attempt_rechecks_present_fault_instead_of_old_message():
    p, runner = setup()
    runner.failure = 'Physical docking failure'
    p.fail = -3
    with pytest.raises(RuntimeError, match='Tool change failed'):
        runner.cmd_run(AttemptCommand(runner, 'G28'))
    assert runner.attempt_result['state'] == 'refused' and not p.sent
    p.fail = 0
    runner.cmd_run(AttemptCommand(runner, 'G28', request='b' * 32))
    assert p.sent == ['G28'] and not runner.failure

@pytest.mark.parametrize('change,detail', [
    ('printing', 'print_stats.state=printing'),
    ('paused', 'pause_resume.is_paused=True'),
    ('fault', 'fail_flag=-3'),
])
def test_calibration_rejection_names_failed_condition_without_dispatch(change, detail):
    p, runner = setup()
    if change == 'printing': p.state = 'printing'
    elif change == 'paused': p.paused = True
    else: p.fail = -3
    with pytest.raises(RuntimeError) as error:
        runner.cmd_run(AttemptCommand(runner, 'G28'))
    assert detail in str(error.value)
    assert not p.sent and not runner.active and not runner.failure


@pytest.mark.parametrize('state,review', [('save_review', True), ('accepted', False), ('save_acknowledged', False)])
def test_probe_result_ui_does_not_refuse_unrelated_calibration(state, review):
    p, runner = setup()
    editor = runner.probe_editor
    editor.state, editor.save_review_required = state, review
    editor.request = 'e' * 32
    editor.error = 'Review mismatch does not own machine movement'
    runner.cmd_run(AttemptCommand(runner, 'G28'))
    assert p.sent == ['G28'] and not runner.active and not runner.failure
    assert editor.state == state and editor.save_review_required == review and editor.request == 'e' * 32


def test_physical_calibration_failure_remains_independent_of_probe_review():
    p, runner = setup()
    runner.probe_editor.state = 'save_review'
    runner.probe_editor.save_review_required = True
    runner.failure = 'Homing failed'
    p.fail = -3
    with pytest.raises(RuntimeError, match='fail_flag=-3'):
        runner.cmd_run(AttemptCommand(runner, 'G28'))
    assert not p.sent and not runner.failure


def test_fresh_attempt_retires_history_but_same_attempt_stops_on_new_fault():
    printer, runner = setup()
    retired = []
    def begin(action):
        retired.append(action)
        printer.fail = 0
    printer.objects['wm_material'] = SimpleNamespace(_begin_explicit_physical_action=begin)
    printer.fail = -3
    runner.cmd_run(AttemptCommand(runner, 'G28'))
    assert retired == ['calibration']
    printer.fail = -3
    with pytest.raises(RuntimeError, match='Tool change failed'):
        runner.cmd_run(AttemptCommand(runner, 'M400', sequence=1))
    assert retired == ['calibration']
    runner.cmd_run(AttemptCommand(runner, 'G28', request='b' * 32))
    assert retired == ['calibration', 'calibration']


# The bed heater after a standalone calibration (owner, 2026-12-03): off on
# completion (G29 macro), on failure and on Stop (owned-heater cleanup).

class RunCommand(Command):
    def __init__(self, text, request, sequence):
        super().__init__(text)
        self.fields = {'REQUEST': request, 'SEQUENCE': str(sequence)}
    def get(self, key, default):
        return self.fields.get(key, super().get(key, default))


def test_failed_bed_mesh_turns_the_bed_off():
    p, runner = setup()
    bed = p.objects['heaters'].heaters['heater_bed']
    def fail(command):
        bed.set_temp(55)
        raise RuntimeError('probe failed')
    p.on_run = fail
    with pytest.raises(RuntimeError, match='probe failed'):
        runner.cmd_run(RunCommand('G29', 'a' * 32, 0))
    assert bed.target_temp == 0


def test_stopped_bed_mesh_turns_the_bed_off():
    p, runner = setup()
    bed = p.objects['heaters'].heaters['heater_bed']
    def stop_during(command):
        bed.set_temp(55)
        runner.executing['cancel_requested'] = True  # the screen's Stop arrives mid-mesh
    p.on_run = stop_during
    with pytest.raises(Exception):
        runner.cmd_run(RunCommand('G29', 'b' * 32, 0))
    assert bed.target_temp == 0


def _macro(name):
    import re
    text = (Path(__file__).resolve().parents[1] / 'config/live/macros.cfg').read_text()
    return re.search(r'(?ms)^\[gcode_macro %s\][^\n]*\n(.*?)(?=^\[|\Z)' % name, text).group(1)


def test_standalone_bed_mesh_completion_turns_the_bed_off_after_the_nozzle():
    import jinja2
    body = _macro('G29').split('gcode:', 1)[1]
    script = '\n'.join(line.split('#', 1)[0] for line in body.splitlines())
    printer = {'print_stats': {'state': 'standby'},
               'save_variables': {'variables': {'fail_flag': 0}},
               'gcode_macro Z_HOMING': {'z_raise': 5}}
    lines = [line.strip() for line in jinja2.Environment('{%', '%}', '{', '}').from_string(script)
             .render(printer=printer, params={}).splitlines() if line.strip()]
    mesh = lines.index('BED_MESH_CALIBRATE')
    nozzle = lines.index('SET_HEATER_TEMPERATURE HEATER=extruder TARGET=0')
    bed = lines.index('M140 S0')
    assert mesh < nozzle < bed  # the vendor's nozzle cooldown first, unchanged


def test_print_start_mesh_leaves_the_bed_on():
    start = _macro('START_PRINT')
    assert 'BED_MESH_CALIBRATE' in start
    assert 'M140 S0' not in start and 'HEATER=heater_bed TARGET=0' not in start


@pytest.mark.parametrize('stage', ['heat_wait', 'mid_probe'])
def test_stopped_bed_mesh_turns_bed_and_nozzle_off(stage):
    """Maintenance -> Bed Leveling is G29: bed 55 and nozzle 140, then 49 points."""
    p, runner = setup()
    heaters = p.objects['heaters'].heaters
    def stop_during(command):
        heaters['heater_bed'].set_temp(55)
        heaters['extruder'].set_temp(140)
        runner.executing['cancel_requested'] = True
        runner.check_cancel('during ' + stage.replace('_', ' '), runner.executing)
    p.on_run = stop_during
    with pytest.raises(RuntimeError, match='Calibration cancellation requested'):
        runner.cmd_run(RunCommand('G29', 'c' * 32, 0))
    assert heaters['heater_bed'].target_temp == 0 and heaters['extruder'].target_temp == 0


def test_stop_during_g29_homing_is_one_plain_line():
    """Stop while G29's G28 homes: nested G-code levels report one '//' line."""
    import contextlib
    vendor_path = Path(__file__).resolve().parents[1] / 'analysis/fw_1.1.13_payload/root/home/t13dp/klipper/klippy/gcode.py'
    if not vendor_path.is_file():
        pytest.skip('vendor 1.1.13 gcode.py not extracted')
    vendor_spec = importlib.util.spec_from_file_location('g29_cancel_vendor_gcode', vendor_path)
    vendor = importlib.util.module_from_spec(vendor_spec)
    vendor_spec.loader.exec_module(vendor)
    sys_path = str(Path(__file__).resolve().parents[1] / 'klipper_extras')
    import sys
    if sys_path not in sys.path:
        sys.path.insert(0, sys_path)
    from wmp_stop_points import StopPoints
    p, runner = setup()
    gcode = vendor.GCodeDispatch.__new__(vendor.GCodeDispatch)
    out = []
    gcode.printer = SimpleNamespace(quick_stop_flag=False, send_event=lambda *a: None,
                                    invoke_shutdown=lambda message: pytest.fail(message))
    gcode.output_callbacks, gcode.is_fileinput, gcode.mutex = [out.append], False, contextlib.nullcontext()
    def home(command):
        runner.executing['cancel_requested'] = True  # the screen's Stop while "XYZ are homing"
        runner.check_cancel('before Y homing', runner.executing)
    gcode.gcode_handlers = {
        'G28': home,
        'G29': lambda command: gcode.run_script_from_command('G28'),
        # The screen's _WMP_CALIBRATION_COMMAND HEX=473239 (G29) entry.
        'G999': lambda command: runner.cmd_run(RunCommand('G29', 'd' * 32, 0)),
    }
    runner.gcode = gcode
    objects = {'gcode': gcode, 'wmp_recovery': SimpleNamespace(calibration=runner)}
    material = SimpleNamespace(printer=SimpleNamespace(lookup_object=lambda name, default=None: objects.get(name, default)),
                               stop_requested=lambda: None)
    StopPoints(material)._install_quiet_stop_errors()
    gcode.error = RuntimeError  # the fake printer's command_error
    with pytest.raises(RuntimeError):
        gcode.run_script('G999')
    assert out == ['// Calibration cancelled before Y homing']


# R5-CAL-SKIP-HOMED: calibration does not re-home axes that are already homed
# with a valid reference. Stock G29 homes by design and is unchanged.

def _render(name, printer):
    import jinja2
    body = _macro(name).split('gcode:', 1)[1]
    script = '\n'.join(line.split('#', 1)[0] for line in body.splitlines())
    return [line.strip() for line in jinja2.Environment('{%', '%}', '{', '}').from_string(script)
            .render(printer=printer, params={}).splitlines() if line.strip()]


def _probe_printer(**change):
    printer = {'print_stats': {'state': 'standby'},
               'save_variables': {'variables': {'fail_flag': 0, 'probe_tool': 0}},
               'gcode_macro Z_HOMING': {'z_raise': 5},
               'toolhead': {'homed_axes': 'xyz'},
               'wmp_recovery': {'z_reference_valid': True},
               'wm_material': {'attachment': {'state': 'attached', 'head': 'h0'}}}
    for key, value in change.items():
        if key == 'probe_tool':
            printer['save_variables']['variables']['probe_tool'] = value
        elif key == 'homed':
            printer['toolhead']['homed_axes'] = value
        elif key == 'z_valid':
            printer['wmp_recovery']['z_reference_valid'] = value
        elif key == 'head':
            printer['wm_material']['attachment']['head'] = value
    return printer


def test_probe_calibration_skips_homing_with_head1_already_homed():
    assert 'G28 P0' not in _render('_WMP_PROBE_CALIBRATE', _probe_printer())


@pytest.mark.parametrize('change', [dict(homed='xy'), dict(z_valid=False), dict(head='h2'), dict(probe_tool=2)])
def test_probe_calibration_homes_when_the_head1_datum_is_not_current(change):
    assert 'G28 P0' in _render('_WMP_PROBE_CALIBRATE', _probe_printer(**change))


def test_stock_g29_still_homes():
    printer = _probe_printer()
    assert 'G28 P0' in _render('G29', printer)


@pytest.mark.parametrize('homed,valid,skipped', [('xyz', True, True), ('xy', True, False), ('xyz', False, False)])
def test_stock_worker_g28_is_skipped_only_when_already_homed(homed, valid, skipped):
    p, runner = setup()
    p.objects['toolhead'] = SimpleNamespace(get_status=lambda now: {'homed_axes': homed})
    p.objects['wmp_recovery'] = SimpleNamespace(get_status=lambda now: {'z_reference_valid': valid})
    runner.cmd_run(Command('G28'))
    assert p.sent == ([] if skipped else ['G28']) and not runner.failure
