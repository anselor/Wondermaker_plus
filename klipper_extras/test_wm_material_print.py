"""WMMaterial tests: slot parsing, nozzle and filament profiles, print submission, operator checks, load/unload sequences and openACE print start.
Fixtures and fakes come from test_wm_material.py."""
import json
import os
from pathlib import Path
import pytest
from wm_material import WMMaterial
from test_wm_material import *  # noqa: F401,F403


def test_parses_slots_and_skips_bad_values():
    assert parse_slot_materials(SAMPLE) == {0: 0, 1: 3, 2: 12}


def test_ignores_material_keys_outside_slot_section():
    assert parse_slot_materials("[other]\nmaterial0=5\n") == {}


def test_names_and_temps():
    assert material_name(3) == "PETG" and material_temp(3) == 250
    assert material_name(12) == "TPU" and material_temp(12) == 230
    assert material_name(-1) == "Unknown" and material_temp(99) == 0


@pytest.mark.parametrize("openace", [False, True])
@pytest.mark.parametrize("session", ["test-session", "previous-session"])
def test_nozzle_save_reports_restart_without_changing_active_config(material, tmp_path, openace, session):
    from types import SimpleNamespace
    from wmp_nozzles import NozzleSettings
    config = tmp_path / "printer.cfg"
    ini = tmp_path / "tmt1.ini"
    config.write_text("[extruder2]\nnozzle_diameter: 0.4\n")
    ini.write_text("[nozzle]\ntype2=0\n")
    material._nozzles = NozzleSettings(config, ini)
    if openace:
        material.printer.owner = SimpleNamespace(get_status=lambda now: dict(
            job=None, operation=None, session_id=17, config_revision=2))
    original = material.printer.lookup_object
    active = {"extruder2": {"nozzle_diameter": 0.4}}
    material.printer.lookup_object = lambda name, default=None: SimpleNamespace(get_status=lambda now: {"settings": active}) if name == "configfile" else original(name, default)
    state = material._nozzle_status(1)
    assert state["nozzle_settings_protocol"] == 1 and state["nozzle_edit_ready"] and not state["nozzles"]["h2"]["restart_required"]
    cmd = FakeCommand(HEAD=2, DIAMETER="0.6", MATERIAL=1, EXPECT=state["nozzle_revision"], SESSION=session, ID="nozzle-test")
    material.cmd_SET_NOZZLE(cmd)
    state = material._nozzle_status(1)
    assert state["nozzle_save"]["state"] == "complete"
    assert state["nozzles"]["h2"] == {"diameter": 0.6, "material": "Stainless steel", "active_diameter": 0.4, "restart_required": True, "live_update_supported": False, "apply_pending": False, "apply_error": ""}
    assert active["extruder2"]["nozzle_diameter"] == 0.4
    active["extruder2"]["nozzle_diameter"] = 0.6
    assert not material._nozzle_status(1)["nozzles"]["h2"]["restart_required"]
    material.cmd_SET_NOZZLE(cmd)  # An old EXPECT is not compared; saving the same values again is fine.


@pytest.mark.parametrize("condition", ["owner", "afc", "printing", "paused", "sd_active"])
def test_nozzle_save_admission_rejects_before_storage(material, condition):
    from types import SimpleNamespace
    material._nozzles = SimpleNamespace(save=lambda *args: pytest.fail("Rejected request reached storage"))
    if condition == "printing": material.printer.state = "printing"
    if condition == "paused": material.printer.paused = True
    if condition == "sd_active": material.printer.sd_active = True
    if condition == "owner": material.printer.owner = object()
    if condition == "afc":
        lookup = material.printer.lookup_object
        material.printer.lookup_object = lambda name, default=None: object() if name == 'AFC' else lookup(name, default)
    if condition == "operation": material.toolhead_operation = {"state": "running"}
    cmd = FakeCommand(HEAD=2, DIAMETER="0.6", MATERIAL=1, EXPECT="a" * 64, SESSION="test-session", ID="test")
    reason = "Finish or cancel" if condition in ("printing", "paused", "sd_active") else ""
    with pytest.raises(ValueError, match=reason):
        material.cmd_SET_NOZZLE(cmd)


def test_profiles_persist_and_reject_stale_edit(material):
    command = profile_command(material)
    material.cmd_SET_FILAMENT(command)
    profiles, revision = material._profiles()
    assert profiles == {'h2': {'brand': 'Generic', 'material': 'PETG', 'color': '#ab1234'}}
    assert revision != command.args['EXPECT']
    material.cmd_SET_FILAMENT(command)  # A stale EXPECT is not compared.
    assert material._profiles()[0] == profiles


def test_profile_cache_reuses_validation_but_observes_external_edits(material, monkeypatch):
    import os
    from pathlib import Path
    path = Path(material.profile_path)
    original = {'h2': {'brand': 'Generic', 'material': 'PETG', 'color': '#ab1234'}}
    path.write_text(json.dumps(original))
    calls = []
    validate = material._validate_identity
    def counted(identity):
        calls.append(dict(identity))
        validate(identity)
    monkeypatch.setattr(material, '_validate_identity', counted)
    profiles, revision = material._profiles()
    profiles['h2']['brand'] = 'Caller mutation'
    repeated, same_revision = material._profiles()
    assert repeated == original and same_revision == revision
    repeated['h2']['material'] = 'Another mutation'
    assert material._profiles()[0] == original
    assert len(calls) == 1
    stamp = path.stat()
    path.write_text(path.read_text().replace('#ab1234', '#cd5678'))
    os.utime(path, ns=(stamp.st_atime_ns, stamp.st_mtime_ns))
    changed, new_revision = material._profiles()
    assert changed['h2']['color'] == '#cd5678' and new_revision != revision
    assert len(calls) == 2


def test_profile_cache_never_masks_invalid_or_missing_file(material):
    from pathlib import Path
    path = Path(material.profile_path)
    valid = json.dumps({'h2': {'brand': 'Generic', 'material': 'PLA', 'color': '#123456'}})
    path.write_text(valid)
    original = material._profiles()
    for invalid in ('broken', '[]', ' ' * 16385):
        path.write_text(invalid)
        with pytest.raises(ValueError):
            material._profiles()
    path.unlink()
    empty = material._profiles()
    assert empty[0] == {} and empty[1] != original[1]
    path.write_text(valid)
    assert material._profiles() == original


@pytest.mark.parametrize('state', ['printing', 'paused', 'unknown'])
def test_profile_save_rejects_nonidle(material, state):
    material.printer.state = state
    with pytest.raises(ValueError, match='idle'):
        material.cmd_SET_FILAMENT(profile_command(material))
    assert material._profiles()[0] == {}


def test_profile_save_rejects_openace_and_unknown_head(material):
    material.printer.owner = object()
    with pytest.raises(ValueError, match='owns filament settings'):
        material.cmd_SET_FILAMENT(profile_command(material))
    material.printer.owner = None
    with pytest.raises(ValueError, match='not installed'):
        material.cmd_SET_FILAMENT(profile_command(material, HEAD='1'))


@pytest.mark.parametrize('payload', ['zz', '0', '7b', '00', 'ff', 'aa' * 513])
def test_profile_save_rejects_invalid_payload(material, payload):
    with pytest.raises(ValueError):
        material.cmd_SET_FILAMENT(profile_command(material, PROFILE=payload))
    assert material._profiles()[0] == {}


def test_corrupt_store_not_overwritten(material):
    command = profile_command(material)
    from pathlib import Path
    Path(material.profile_path).write_text('broken')
    with pytest.raises(ValueError):
        material.cmd_SET_FILAMENT(command)
    assert Path(material.profile_path).read_text() == 'broken'


def test_write_failure_preserves_original(material, monkeypatch):
    material.cmd_SET_FILAMENT(profile_command(material))
    original = material._profiles()
    def fail(*args):
        raise OSError('simulated write failure')
    monkeypatch.setattr('wm_material.os.replace', fail)
    with pytest.raises(ValueError, match='write failure'):
        material.cmd_SET_FILAMENT(profile_command(material))
    assert material._profiles() == original
    from pathlib import Path
    assert not list(Path(material.profile_path).parent.glob('.wmp-filaments-*'))


def test_attachment_requires_all_observations(material):
    class Status:
        def __init__(self, data):
            self.data = data
        def get_status(self, eventtime):
            return self.data
    objects = {
        'save_variables': {'variables': {'current_extruder': 2}},
        'custom_hall': {'Raw': 4000},
        'filament_switch_sensor sensor_b': {'filament_detected': True},
        **{'filament_switch_sensor docked%d' % i: {'filament_detected': i != 2} for i in range(4)},
        'toolhead': {'extruder': 'extruder2'},
    }
    material.printer.lookup_object = lambda key, default=None: Status(objects[key]) if key in objects else default
    assert material._attachment(1) == {'state': 'attached', 'head': 'h2'}
    objects['filament_switch_sensor docked2']['filament_detected'] = True
    assert material._attachment(1)['state'] == 'unknown'
    objects['filament_switch_sensor docked2']['filament_detected'] = False
    objects['toolhead']['extruder'] = 'extruder1'
    objects['save_variables']['variables']['current_extruder'] = 0
    assert material._attachment(1) == {'state': 'attached', 'head': 'h2'}
    objects['filament_switch_sensor docked2']['filament_detected'] = True
    objects['save_variables']['variables']['current_extruder'] = 99
    objects['custom_hall']['Raw'] = 5000
    objects['filament_switch_sensor sensor_b']['filament_detected'] = False
    assert material._attachment(1)['state'] == 'empty'
    del objects['custom_hall']
    assert material._attachment(1)['state'] == 'unknown'


@pytest.mark.parametrize("leveling,command", [(True, "G30"), (False, "G31")])
def test_print_submission_prepares_both_mappings_and_levels_once(print_material, leveling, command):
    material, objects, request, path = print_material
    request["leveling"] = leveling
    material.cmd_START_PRINT(start_command(request))
    scripts = objects['gcode'].scripts
    assert scripts[:2] == ['SAVE_VARIABLE VARIABLE=box_modify_t0 VALUE=2',
                           'SAVE_VARIABLE VARIABLE=box_modify_t0_backup VALUE=2']
    assert scripts[-2:] == [command, 'SDCARD_PRINT_FILE FILENAME="part.gcode"']
    assert len(scripts) == 10
    assert not any(s.startswith(('G28', 'START_PRINT', 'RESUME')) for s in scripts)
    assert material.print_submission['state'] == 'submitted'
    assert len(scripts) == 10


@pytest.mark.parametrize('change', [
    'owner', 'printing', 'paused', 'sd_active', 'from_sd',
    'absent_head', 'bool_head', 'bad_tool',
    'empty_mapping', 'missing_file', 'outside',
    'injection', 'traversal', 'bool_leveling',
])
def test_print_refusal_has_no_side_effects(print_material, change):
    material, objects, request, path = print_material
    if change == 'owner': material.printer.owner = object()
    elif change == 'printing': material.printer.state = 'printing'
    elif change == 'paused': objects['pause_resume'].values['is_paused'] = True
    elif change == 'sd_active': objects['virtual_sdcard'].active = True
    elif change == 'from_sd': objects['virtual_sdcard'].from_sd = True
    elif change == 'session': request['session'] = 'old'
    elif change == 'profiles': request['profile_revision'] = 'old'
    elif change == 'mapping_drift': request['expected_mapping'] = [3, 2, 1, 0]
    elif change == 'absent_head': request['mapping']['0'] = 1
    elif change == 'bool_head': request['mapping']['0'] = True
    elif change == 'bad_tool': request['mapping'] = {'4': 2}
    elif change == 'empty_mapping': request['mapping'] = {}
    elif change == 'file_size': request['file']['size'] += 1
    elif change == 'file_time': request['file']['modified'] += 1
    elif change == 'missing_file': path.unlink()
    elif change == 'outside':
        path.unlink(); path.symlink_to('/etc/hosts')
    elif change == 'injection': request['file']['path'] = 'part.gcode"\nG28'
    elif change == 'traversal': request['file']['path'] = '../part.gcode'
    elif change == 'bool_leveling': request['leveling'] = 1
    with pytest.raises(ValueError):
        material.cmd_START_PRINT(start_command(request))
    assert objects['gcode'].scripts == []
    assert material.print_submission == {} if change == "session" else material.print_submission["state"] == "refused"


@pytest.mark.parametrize('failure', range(1, 11))
@pytest.mark.parametrize('leveling', [False, True])
def test_print_submission_failure_boundary_and_never_retried(print_material, failure, leveling):
    material, objects, request, path = print_material
    request['leveling'] = leveling
    objects['gcode'].fail_at = failure
    with pytest.raises(ValueError, match='injected'):
        material.cmd_START_PRINT(start_command(request))
    assert material.print_submission['state'] == ('unknown' if failure == 10 else 'not_started')
    assert material._pending_recovery_submission is None
    if failure < 10:
        assert 'was not started' in material.print_submission['message']
        assert material.print_submission['error'] == 'injected failure'
    if failure > 1:
        # The first accepted mapping write remains; terminal is not rollback.
        assert objects['save_variables'].values['variables']['box_modify_t0'] == 2
    if failure < 10:
        assert not any(s.startswith('SDCARD_PRINT_FILE') for s in objects['gcode'].scripts)
    assert len(objects['gcode'].scripts) == failure
    objects['gcode'].fail_at = None
    assert len(objects['gcode'].scripts) == failure


@pytest.mark.parametrize('drift', ['paused'])
def test_prepared_print_rechecks_backend_before_sd_dispatch(print_material, drift):
    material, objects, request, path = print_material
    original = objects['gcode'].run_script_from_command
    def change(script):
        original(script)
        if script == 'G30':
            if drift == 'mapping':
                objects['save_variables'].values['variables']['box_modify_t0_backup'] = 1
            elif drift == 'profile':
                profiles, revision = material._profiles()
                profiles['h2']['material'] = 'PLA'
                with open(material.profile_path, 'w') as stream:
                    json.dump(profiles, stream)
            elif drift == 'unloaded':
                material._filament_state()._loaded_filament_status = lambda now: {'h2': {'state': 'empty'}}
            else:
                objects['pause_resume'].values['is_paused'] = True
    objects['gcode'].run_script_from_command = change
    with pytest.raises(ValueError):
        material.cmd_START_PRINT(start_command(request))
    assert not any(s.startswith('SDCARD_PRINT_FILE') for s in objects['gcode'].scripts)
    assert material.print_submission['state'] == 'not_started'
    # Nothing that running-now or History could show as a print.
    assert material._pending_recovery_submission is None
    assert not material._print_preparation().get_status(1.).get('active', False)
    assert not objects['virtual_sdcard'].is_active()


def test_operator_check_is_separate_from_configured_identity(filament_check):
    material, sensor, command = filament_check
    material.cmd_CONFIRM_FILAMENT(command)
    record = material._filament_status(1)['h2']
    assert record['state'] == 'loaded' and record['evidence'] == 'operator'
    assert record['identity']['material'] == 'PETG'
    changed = {'brand': 'Generic', 'material': 'PLA', 'color': '#ffffff'}
    material.cmd_SET_FILAMENT(profile_command(material, PROFILE=json.dumps(changed).encode().hex()))
    assert material._filament_status(1)['h2']['identity']['material'] == 'PETG'
    sensor.detected = False
    assert material._filament_status(1) == {}
    sensor.detected = True
    assert material._filament_status(1) == {}  # evidence must not resurrect


@pytest.mark.parametrize('reason', ['pause_flag', 'sd_active', 'from_sd', 'missing_pause', 'missing_sd'])
def test_nominally_complete_print_cannot_admit_filament_edits_or_checks(filament_check, reason):
    material, sensor, command = filament_check
    material.cmd_CONFIRM_FILAMENT(command)
    profiles = material._profiles()
    pending_edit = profile_command(material, PROFILE=json.dumps(dict(profiles[0]["h2"], nozzle_temp=240)).encode().hex())
    material.printer.state = 'complete'
    if reason == 'pause_flag': material.printer.paused = True
    elif reason == 'sd_active': material.printer.sd_active = True
    elif reason == 'from_sd': material.printer.from_sd = True
    else:
        missing = 'pause_resume' if reason == 'missing_pause' else 'virtual_sdcard'
        original = material.printer.lookup_object
        material.printer.lookup_object = lambda name, default=None: default if name == missing else original(name, default)
    with pytest.raises(ValueError, match='idle'):
        material.cmd_SET_FILAMENT(pending_edit)
    assert material._profiles() == profiles
    with pytest.raises(ValueError, match='idle'):
        material.cmd_CONFIRM_FILAMENT(command)
    assert material._filament_status(1) == {}
    # Clearing the contradictory state cannot resurrect the old assertion.
    if reason.startswith('missing_'): material.printer.lookup_object = original
    material.printer.paused = material.printer.sd_active = material.printer.from_sd = False
    assert material._filament_status(1) == {}
    material.cmd_CONFIRM_FILAMENT(command)
    assert material._filament_status(1)['h2']['state'] == 'loaded'


@pytest.mark.parametrize('missing', ['print_stats', 'pause_resume', 'virtual_sdcard'])
def test_idle_check_uses_optional_lookup_for_missing_klipper_objects(material, missing):
    # Real Klipper raises config_error for a lookup without an explicit default.
    class ConfigError(Exception):
        pass
    sentinel = object()
    original = material.printer.lookup_object
    def lookup(name, default=sentinel):
        if name == missing:
            if default is sentinel:
                raise ConfigError('Unknown config object')
            return default
        return original(name, None if default is sentinel else default)
    material.printer.lookup_object = lookup
    material._filament_checks['h2'] = {'state': 'loaded'}
    assert material._idle_for_filament_settings(1) is False
    assert material._filament_status(1) == {}


@pytest.mark.parametrize('reason', ['sensor', 'owner', 'printing', 'paused'])
def test_operator_check_refuses_inconsistent_or_stale_evidence(filament_check, reason):
    material, sensor, command = filament_check
    if reason == 'sensor': sensor.detected = False
    elif reason == 'disabled': sensor.enabled = False
    elif reason == 'revision': command.args['EXPECT'] = 'old'
    elif reason == 'owner': material.printer.owner = object()
    else: material.printer.state = reason
    with pytest.raises(ValueError): material.cmd_CONFIRM_FILAMENT(command)
    assert material._filament_checks == {}


def test_filament_confirmation_uses_live_sensor_after_helper_restart(filament_check):
    material, _, command = filament_check
    command.args['SESSION'] = 'previous-session'
    material.cmd_CONFIRM_FILAMENT(command)
    assert material._filament_checks['h2']['state'] == 'loaded'


def test_empty_check_and_print_activity_clear_evidence(filament_check):
    material, sensor, command = filament_check
    sensor.detected = False; command.args['STATE'] = 'empty'
    material.cmd_CONFIRM_FILAMENT(command)
    assert material._filament_status(1)['h2']['state'] == 'empty'
    assert 'identity' not in material._filament_status(1)['h2']
    material.printer.state = 'printing'
    assert material._filament_status(1) == {}
    material.printer.state = 'standby'
    material.cmd_CONFIRM_FILAMENT(command)
    material._clear_filament_checks()
    assert material._filament_status(1) == {}


def test_manual_move_forgets_only_its_head_check(filament_check):
    material, sensor, command = filament_check
    material.cmd_CONFIRM_FILAMENT(command)
    material.cmd_FORGET_FILAMENT(FakeCommand(HEAD='1'))
    assert material._filament_status(1)['h2']['state'] == 'loaded'
    material.cmd_FORGET_FILAMENT(FakeCommand(HEAD='2'))
    assert material._filament_status(1) == {}


@pytest.mark.parametrize('failure', [False, True])
@pytest.mark.parametrize('absolute', [False, True])
@pytest.mark.parametrize('recipe,net', [('pla', -110), ('petg', -27), ('abs', -57), ('soft', -57)])
def test_sequence_restores_real_vendor_state_after_g92(failure, absolute, recipe, net):
    """Use firmware's actual state handlers, including its nonstandard restore."""
    import importlib.util
    from pathlib import Path
    from types import SimpleNamespace
    from collections import namedtuple
    from wm_material import run_standalone_extrusion_sequence
    path = Path(__file__).resolve().parents[1] / 'analysis/fw_1.1.13_payload/root/home/t13dp/klipper/klippy/extras/gcode_move.py'
    if not path.exists():
        pytest.skip('local vendor analysis source is not distributed')
    spec = importlib.util.spec_from_file_location('vendor_sequence_move', path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    move = module.GCodeMove.__new__(module.GCodeMove)
    move.Coord = namedtuple('Coord', 'x y z e')
    move.absolute_coord = move.absolute_extrude = absolute
    move.base_position = [1., 2., 3., 20.]
    move.last_position = [50., 60., 10., 100.]
    move.homing_position = [4., 5., 6., 0.]
    move.speed, move.speed_factor, move.extrude_factor = 35., 1.5 / 60., .8
    move.saved_states = {'caller': {'untouched': True}}
    sent, commands = [], []
    move.move_with_transform = lambda pos, speed: sent.append((list(pos), speed))
    objects = {
        'gcode_move': move,
        'custom_hall': SimpleNamespace(last_adc_value_raw=4000),
        'toolhead': SimpleNamespace(get_status=lambda now: {'extruder': 'extruder2'}),
        'save_variables': SimpleNamespace(allVariables={'current_extruder': 2}),
    }
    class Command:
        def __init__(self, args): self.args = args
        def get(self, name, default=None): return self.args.get(name, default)
        def get_float(self, name, default=None, **kw):
            value = self.get(name, default)
            return None if value is None else float(value)
        def get_int(self, name, default=0): return int(self.get(name, default))
        def get_command_parameters(self): return self.args
        def error(self, message): return RuntimeError(message)
    def run(script):
        for line in script.splitlines():
            # Match G-code comment handling before dispatching test commands.
            line = line.split('#', 1)[0].split(';', 1)[0].strip()
            words = line.split()
            if not words: continue
            commands.append(line)
            command = words[0]
            if command == 'M400': continue
            if command == 'FAIL': raise RuntimeError('injected procedure failure')
            args = dict(word.split('=', 1) if '=' in word else (word[0], word[1:]) for word in words[1:])
            if command == 'WMP_EXTRUDER_SERVICE':
                # Admission has separate service tests; exercise the production
                # physical recipe here against the real vendor state handlers.
                from wmp_printer_motion import PrinterMotion
                assert args == {'HEAD': '2', 'MM': '1'}
                motion = PrinterMotion(printer, lambda now: {'state': 'attached', 'head': 'h2'})
                receipt = motion.move('h2', 1, 300, 'vendor-parser-step')
                assert receipt['dispatch'] == 'completed' and receipt['parser'] == 'restored'
            else:
                getattr(move, 'cmd_' + command)(Command(args))
    objects['print_stats'] = SimpleNamespace(get_status=lambda now: {'state': 'paused'})
    objects['extruder2'] = SimpleNamespace(get_status=lambda now: {'can_extrude': True})
    objects['gcode'] = SimpleNamespace(run_script_from_command=run)
    printer = SimpleNamespace(quick_stop_flag=False,
        get_reactor=lambda: SimpleNamespace(monotonic=lambda: 1.),
        lookup_object=lambda name, default=None: objects.get(name, default))
    move.printer = printer
    import re
    import jinja2
    source = (Path(__file__).resolve().parents[1] / 'config/live/macros.cfg').read_text()
    section = source.split('[gcode_macro _TIP_SHAPE_MOVES]', 1)[1].split('\n[gcode_macro ', 1)[0]
    template = section.split('gcode:', 1)[1]
    sequence = jinja2.Environment('{%', '%}', '{', '}', undefined=jinja2.StrictUndefined).from_string(template).render(
        printer={'gcode': {'commands': {}}}, params={'CLASS': recipe}, cooling_moves=3, cooling_len=10,
        cooling_speed_list=[300, 240, 150], stamp_len=35)
    sequence = '\n'.join(line.split(';', 1)[0] for line in sequence.splitlines())
    expected_moves = [(float(e), float(f) / 60.) for e, f in re.findall(r'G1 E([-+0-9.]+) F([-+0-9.]+)', sequence)]
    if failure:
        lines = sequence.splitlines()
        move_lines = [i for i, line in enumerate(lines) if line.strip().startswith('G1 ')]
        executed = len(move_lines) // 2
        lines.insert(move_lines[executed], 'FAIL')
        expected_moves = expected_moves[:executed]
        with pytest.raises(RuntimeError, match='injected'):
            run_standalone_extrusion_sequence(printer, '\n'.join(lines))
    else:
        run_standalone_extrusion_sequence(printer, sequence)
    position = 100.
    assert len(sent) == len(expected_moves)
    for actual, (delta, speed) in zip(sent, expected_moves):
        position += delta
        assert actual[0][3] == pytest.approx(position)
        assert actual[1] == pytest.approx(speed)
    if not failure:
        assert position == pytest.approx(100. + net)
    assert all(p[0][:3] == [50., 60., 10.] for p in sent)
    assert move.base_position[:3] == [1., 2., 3.]
    assert move.homing_position == [4., 5., 6., 0.]
    assert move.absolute_coord == move.absolute_extrude == absolute
    assert move.speed == 35. and move.speed_factor == 1.5 / 60.
    assert move.extrude_factor == .8
    assert move.get_status()['gcode_position'].e == pytest.approx(100.)
    assert move.saved_states == {'caller': {'untouched': True}}
    assert commands[-1] == 'G92 E100'

    if recipe == 'pla' and not failure:
        # Reproduce the live Resume bug using the actual vendor handlers:
        # service preserves logical E, then PAUSE restore adds its delta again.
        from wm_material import WMMaterial
        import copy
        run('SAVE_GCODE_STATE NAME=PAUSE')
        captured = copy.deepcopy(move.saved_states['PAUSE'])
        run_standalone_extrusion_sequence(printer, 'G1 E105 F400')
        material = WMMaterial.__new__(WMMaterial)
        material.printer = printer
        material._pause_origin = {'states': {'PAUSE': captured}, 'serviced': True}
        checks = []
        material._paused_service().cmd_CHECK_RESUME = lambda command: checks.append('admitted')
        material.cmd_PREPARE_RESUME_E(FakeCommand())
        run('RESTORE_GCODE_STATE NAME=PAUSE MOVE=1 MOVE_SPEED=60')
        assert move.get_status()['gcode_position'].e != pytest.approx(100.)
        before = list(move.last_position)
        move_count = len(sent)
        material.cmd_RESTORE_RESUME_E(FakeCommand())
        assert checks == ['admitted']
        assert move.last_position == before and len(sent) == move_count
        assert move.get_status()['gcode_position'].e == pytest.approx(100.)
        assert move.extrude_factor == .8
        assert move.absolute_extrude == absolute
        run('G1 E%s F600' % ('101' if absolute else '1'))
        assert move.last_position[3] - before[3] == pytest.approx(.8)

        # Ordinary paused manual extrusion never marks a load/unload service.
        # Render the actual manual-step macro,
        # followed by an operator's raw extrusion, through retained handlers.
        for manual in (False, True):
            run('M82' if absolute else 'M83')
            run('G92 E100')
            run('SAVE_GCODE_STATE NAME=PAUSE')
            captured = copy.deepcopy(move.saved_states['PAUSE'])
            material._pause_origin = {'states': {'PAUSE': captured}, 'serviced': False}
            if manual:
                manual_template = source.split('[gcode_macro WMP_EXTRUDER_STEP]', 1)[1].split('\n[gcode_macro ', 1)[0].split('gcode:', 1)[1]
                manual_script = jinja2.Environment('{%', '%}', '{', '}', undefined=jinja2.StrictUndefined).from_string(manual_template).render(
                    params={'HEAD': 2, 'MM': 1}, printer={
                        'print_stats': {'state': 'paused'},
                        'toolhead': {'extruder': 'extruder2'},
                        'extruder2': {'can_extrude': True},
                        'gcode_move': {'extrude_factor': move.extrude_factor,
                                       'speed_factor': move.speed_factor},
                        'wm_material': {'attachment': {'state': 'attached', 'head': 'h2'},
                                        'filament_operation': {'state': 'complete'}}})
                run('G91\nG1 X5 F600')
                run(manual_script)
                run('M83\nG1 E1 F120')
            material.cmd_PREPARE_RESUME_E(FakeCommand())
            run('RESTORE_GCODE_STATE NAME=PAUSE MOVE=1 MOVE_SPEED=60')
            if manual:
                assert move.get_status()['gcode_position'].e != pytest.approx(100.)
            before = list(move.last_position)
            move_count = len(sent)
            material.cmd_RESTORE_RESUME_E(FakeCommand())
            assert move.last_position == before and len(sent) == move_count
            assert move.get_status()['gcode_position'].e == pytest.approx(100.)
            assert move.absolute_extrude == absolute
            assert move.extrude_factor == .8
            assert material._pause_origin['serviced'] is False
            assert material._pause_origin['states']['PAUSE'] == captured
            run('G1 E%s F600' % ('101' if absolute else '1'))
            assert move.last_position[3] - before[3] == pytest.approx(.8)


@pytest.mark.parametrize('owner' , ['openace', 'AFC'])
def test_sequence_refuses_owner_before_touching_state(owner):
    from types import SimpleNamespace
    from wm_material import run_standalone_extrusion_sequence
    def lookup(name, default=None):
        assert name in ('openace', 'AFC')
        return object() if name == owner else default
    with pytest.raises(ValueError, match='owns filament'):
        run_standalone_extrusion_sequence(SimpleNamespace(lookup_object=lookup), 'G1 E20')


def test_load_sequence_once_without_claiming_loaded(sequence_material, monkeypatch):
    material, objects = sequence_material
    calls = []
    monkeypatch.setattr('wm_material.run_standalone_extrusion_sequence', lambda printer, script: calls.append(script))
    cmd = sequence_command(material)
    material.cmd_FILAMENT_SEQUENCE(cmd)
    assert calls == ['G1 E80 F400', 'G1 E50 F400']
    assert material.filament_operation['state'] == 'complete'
    assert material._filament_checks == {}


@pytest.mark.parametrize('change', ['openace', 'paused', 'printing', 'sd', 'from_sd', 'attachment'])
def test_sequence_refuses_without_motion(sequence_material, monkeypatch, change):
    from types import SimpleNamespace
    material, objects = sequence_material
    cmd = sequence_command(material)
    if change == 'openace': material.printer.owner = object()
    elif change == 'paused': objects['pause_resume'] = SimpleNamespace(get_status=lambda now: {'is_paused': True})
    elif change == 'printing': material.printer.state = 'printing'
    elif change == 'sd': objects['virtual_sdcard'] = SimpleNamespace(is_active=lambda: True)
    elif change == 'from_sd': objects['virtual_sdcard'] = SimpleNamespace(is_active=lambda: False, is_cmd_from_sd=lambda: True)
    elif change == 'attachment': material._material_status()._attachment = lambda now: {'state': 'unknown', 'head': ''}
    elif change in ('cold', 'target'): objects['extruder2'] = SimpleNamespace(get_status=lambda now: {'temperature': 28 if change == 'cold' else 250, 'target': 0 if change == 'target' else 250, 'can_extrude': True})
    else: cmd.args['TOKEN'] = 'stale'
    monkeypatch.setattr('wm_material.run_standalone_extrusion_sequence', lambda *args: pytest.fail('motion on refusal'))
    with pytest.raises(ValueError): material.cmd_FILAMENT_SEQUENCE(cmd)
    assert material.filament_operation['state'] == 'refused'


@pytest.mark.parametrize("drained", [False, True])
def test_unload_uses_observed_identity_and_reports_failure(sequence_material, monkeypatch, drained):
    from types import SimpleNamespace
    material, objects = sequence_material
    profiles, revision = material._profiles()
    material._set_filament_loaded("h2", True)
    material._filament_checks['h2'] = {'state': 'loaded', 'identity': profiles['h2']}
    material._filament_state()._sensor_filament_status = lambda now, include_identity=True: material._filament_checks
    objects['extruder2'] = SimpleNamespace(get_status=lambda now: {'temperature': 250, 'target': 250, 'can_extrude': True})
    # Configured spool may change; unload must still shape the observed PETG.
    material.cmd_SET_FILAMENT(profile_command(material, PROFILE=json.dumps({'brand': 'Generic', 'material': 'PLA', 'color': '#ffffff'}).encode().hex()))
    cmd = sequence_command(material, 'unload')
    calls = []
    def interrupted(printer, script):
        calls.append(script)
        raise RuntimeError('interrupted')
    monkeypatch.setattr('wm_material.run_standalone_extrusion_sequence', interrupted)
    drains = []
    if drained:
        objects['gcode'] = SimpleNamespace(run_script_from_command=lambda script: drains.append(script))
    with pytest.raises(RuntimeError, match='interrupted'): material.cmd_FILAMENT_SEQUENCE(cmd)
    assert calls == ['_TIP_SHAPE_MOVES CLASS=petg ACE_ASSIST=0\nG1 E-50 F400']
    assert material._filament_checks == {}
    # The heater-off command is always sent; this stub heater never reports
    # target 0, so the result says to check it.
    assert material.filament_operation['state'] == 'unknown'
    assert 'Turn the Head 3 heater off' in material.filament_operation['message']
    assert drains == (['M400', 'SET_HEATER_TEMPERATURE HEATER=extruder2 TARGET=0'] if drained else [])


@pytest.mark.parametrize("action", ["load", "unload"])
@pytest.mark.parametrize("source", ["external:h2", "ace0:0"])
def test_idle_hand_fed_request_replans_without_reusing_ace_source(sequence_material, monkeypatch, action, source):
    material, _ = sequence_material
    cmd = FakeCommand(ID="request-direct", HEAD=2, ACTION=action, DIRECT="1", TOKEN="stale")
    planned = []
    def current_plan(head, requested, now):
        planned.append((head, requested))
        return {"source": source, "metadata_owner": "openace", "token": "current"}
    def stop_before_motion(label):
        raise ValueError("Current plan reached physical admission")
    monkeypatch.setattr(material, "_filament_plan", current_plan)
    monkeypatch.setattr(material, "_begin_explicit_physical_action", stop_before_motion)
    # DIRECT and TOKEN are not checked: the press runs the head's current plan.
    expected = "Current plan reached physical admission"
    with pytest.raises(ValueError, match=expected):
        material.cmd_FILAMENT_SEQUENCE(cmd)
    assert planned == [(2, action)]
    assert material.filament_operation["state"] == "refused"


def test_status_publishes_supported_material_catalogue(material):
    from wm_material import MATERIALS
    material._material_status()._refresh = lambda: None
    material._mtime = 1
    material._slots = {}
    material.ini_path = '/unused/test.ini'
    material.print_submission = {}
    material.filament_operation = {}
    material._material_status()._attachment = lambda now: {'state': 'unknown', 'head': ''}
    material._filament_state()._filament_status = lambda now: {}
    def unavailable(*args):
        raise ValueError('Take the selected head first')
    material._filament_planning()._filament_plan = unavailable
    status = material.get_status(1.)
    assert status['filament_materials'] == [name for name, temperature in MATERIALS]
    assert status['filament_materials'][18:] == ['PCTG', 'PA6', 'PA12', 'PP']
    assert status['filament_procedures'] == []
    assert status['filament_procedure_errors'] == {}
    assert len(material.get_status(1., detailed=True)['filament_procedure_errors']) == 8


def test_openace_start_uses_public_virtual_map_without_vendor_mapping(print_material):
    material, objects, request, path = openace_start_fixture(print_material)
    previous = dict(objects['save_variables'].values['variables'])
    material.cmd_START_PRINT(start_command(request))
    assert objects['gcode'].scripts == ['G31', 'SDCARD_PRINT_FILE FILENAME="part.gcode" OPENACE_MAP="[[0,7]]"']
    assert objects['save_variables'].values['variables'] == previous
    assert material.print_submission['state'] == 'submitted'
    assert len(objects['gcode'].scripts) == 2


@pytest.mark.parametrize('operation', ['filament', 'toolhead', 'extruder'])
@pytest.mark.parametrize('state', ['pending', 'running', 'unknown'])
@pytest.mark.parametrize('during_preparation', [False, True])
def test_openace_print_waits_for_wm_manual_operations(print_material, operation, state, during_preparation):
    from types import SimpleNamespace
    material, objects, request, path = openace_start_fixture(print_material)
    def busy():
        record = dict(state=state, physical_owner='wm', metadata_owner='openace')
        if operation == 'extruder':
            material._extruder_service = SimpleNamespace(result=record, journal_error='')
        else:
            setattr(material, operation + '_operation', record)
    if during_preparation:
        original = objects['gcode'].run_script_from_command
        def prepare(script):
            original(script)
            busy()
        objects['gcode'].run_script_from_command = prepare
    else:
        busy()
    if state == 'unknown':
        # A terminal record is diagnostic. The current openACE plan still
        # runs admission before the SD dispatch.
        material.cmd_START_PRINT(start_command(request))
        assert objects['gcode'].scripts == [
            'G31', 'SDCARD_PRINT_FILE FILENAME="part.gcode" OPENACE_MAP="[[0,7]]"']
        assert material.print_submission['state'] == 'submitted'
    else:
        with pytest.raises(ValueError, match='operation before starting a print'):
            material.cmd_START_PRINT(start_command(request))
        assert objects['gcode'].scripts == (['G31'] if during_preparation else [])
        assert material.print_submission['state'] == ('not_started' if during_preparation else 'refused')


@pytest.mark.parametrize('operation', ['filament', 'toolhead', 'extruder'])
def test_openace_print_accepts_completed_wm_operation(print_material, operation):
    from types import SimpleNamespace
    material, objects, request, path = openace_start_fixture(print_material)
    record = dict(state='complete', physical_owner='wm', metadata_owner='openace')
    if operation == 'extruder':
        material._extruder_service = SimpleNamespace(result=record, journal_error='')
    else:
        setattr(material, operation + '_operation', record)
    material.cmd_START_PRINT(start_command(request))
    assert material.print_submission['state'] == 'submitted'
    assert objects['gcode'].scripts[-1].startswith('SDCARD_PRINT_FILE ')


@pytest.mark.parametrize('mutation', ['operation', 'missing', 'pairs', 'duplicate', 'paused'])
def test_openace_start_refuses_before_any_preparation(print_material, mutation):
    material, objects, request, path = openace_start_fixture(print_material)
    if mutation == 'session': request['ace_session'] = 43
    elif mutation == 'revision': request['config_revision'] = 8
    elif mutation == 'operation': objects['openace'].values['operation'] = 'loading'
    elif mutation == 'missing': del objects['openace']
    elif mutation == 'pairs': request['pairs'] = [[0, 8]]
    elif mutation == 'duplicate': request['pairs'] = [[0, 7], [0, 7]]
    elif mutation == 'file': path.write_text('changed file')
    elif mutation == 'paused': objects['pause_resume'].values['is_paused'] = True
    with pytest.raises(ValueError): material.cmd_START_PRINT(start_command(request))
    assert objects['gcode'].scripts == []
    assert material.print_submission['state'] == 'refused'


@pytest.mark.parametrize('mutation', ['operation'])
def test_openace_start_rechecks_after_leveling_and_never_retries(print_material, mutation):
    material, objects, request, path = openace_start_fixture(print_material)
    original = objects['gcode'].run_script_from_command
    def changed(script):
        original(script)
        if mutation == 'revision': objects['openace'].values['config_revision'] += 1
        elif mutation == 'file': path.write_text('changed file')
        else: objects['openace'].values['operation'] = 'loading'
    objects['gcode'].run_script_from_command = changed
    with pytest.raises(ValueError): material.cmd_START_PRINT(start_command(request))
    assert objects['gcode'].scripts == ['G31']
    assert material.print_submission['state'] == 'not_started'
    with pytest.raises(ValueError): material.cmd_START_PRINT(start_command(request))
    assert objects['gcode'].scripts == ['G31']


# A used slicer tool without a submitted head is refused before any heat or
# motion; it never falls back to its identity head (owner, 2026-12-03).

TEN_SLOT_HEADER = ('; filament_colour = ' + ';'.join(['#FFFFFF'] * 10) + '\n'
                   '; filament_type = ' + ';'.join(['PLA'] * 10) + '\n; filament: 1\n')


def _tool2_file(path):
    path.write_text(TEN_SLOT_HEADER + 'START_PRINT EXTRUDER=220 BED=60 INITIAL_TOOL=2\nT2\nG1 X1 E1\n'
                    '; filament used [g] = 0.05\n')
    return {'path': path.name, 'size': path.stat().st_size, 'modified': path.stat().st_mtime}


def test_file_used_tools_come_from_the_body():
    from wmp_print_submission import body_used_tools
    lines = [TEN_SLOT_HEADER.encode(), b'START_PRINT EXTRUDER=220 INITIAL_TOOL=2\n', b'T2\n', b'G1 X1 ; T3 in a comment\n']
    assert body_used_tools(lines) == {2}


def test_unmapped_used_tool_is_refused_before_heat_or_motion(print_material):
    material, objects, request, path = print_material
    request['file'] = _tool2_file(path)
    request['mapping'] = {'0': 2}
    before = dict(objects['save_variables'].values['variables'])
    with pytest.raises(ValueError, match='T2 in this file has no head assigned; choose one and start again.'):
        material.cmd_START_PRINT(start_command(request))
    scripts = objects['gcode'].scripts
    assert not any(s.startswith(('G30', 'G31', 'SDCARD_PRINT_FILE', '_WMP_DISPATCH_SD_PRINT', 'START_PRINT', 'M10', 'M14', 'M19', 'G28'))
                   for s in scripts)
    after = objects['save_variables'].values['variables']
    assert all(after['box_modify_t%d' % t] == before['box_modify_t%d' % t] for t in range(4))
    assert all(after['box_modify_t%d_backup' % t] == before['box_modify_t%d' % t] for t in range(4))
    assert material.print_submission['state'] == 'not_started'


def test_mapped_used_tool_prints_on_the_chosen_head(print_material):
    material, objects, request, path = print_material
    request['file'] = _tool2_file(path)
    request['mapping'] = {'2': 2}
    material.cmd_START_PRINT(start_command(request))
    variables = objects['save_variables'].values['variables']
    assert variables['box_modify_t2'] == 2 and variables['box_modify_t2_backup'] == 2
    assert objects['gcode'].scripts[-1] == 'SDCARD_PRINT_FILE FILENAME="part.gcode"'
    assert material.print_submission['state'] == 'submitted'


def test_unmapped_tool_is_refused_when_recovery_staging_fails(print_material, monkeypatch):
    material, objects, request, path = print_material
    request['file'] = _tool2_file(path)
    request['mapping'] = {'0': 2}
    def fail(*args, **kwargs):
        raise ValueError('staging unavailable')
    monkeypatch.setattr(material._recovery_jobs(), '_stage_recovery_job', fail)
    with pytest.raises(ValueError, match='T2 in this file has no head assigned'):
        material.cmd_START_PRINT(start_command(request))
    assert not any(s.startswith(('SDCARD_PRINT_FILE', 'G30', 'G31')) for s in objects['gcode'].scripts)
