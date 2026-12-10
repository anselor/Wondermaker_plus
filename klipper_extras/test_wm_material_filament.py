"""WMMaterial tests: filament cancel, service homing and heating, pause origin, hotend history, transition temperatures and the public service.
Fixtures and fakes come from test_wm_material.py."""
import json
import os
from pathlib import Path
import pytest
from wm_material import WMMaterial
from test_wm_material import *  # noqa: F401,F403


@pytest.mark.parametrize('change', ['none', 'session', 'id', 'head', 'missing'])
def test_filament_cancel_stops_the_running_procedure_without_identity(material, change):
    material.filament_operation = dict(id='cancel-test', session=material.session_id, head='h2', state='running')
    request = (CancelWebRequest() if change == 'missing' else
               cancellation_request(material, **({change: 'wrong'} if change != 'none' else {})))
    material._handle_filament_cancel(request)
    assert material.filament_operation['cancel_requested'] is True
    assert request.response['state'] == 'requested'
    material.filament_operation['state'] = 'complete'
    again = CancelWebRequest()
    material._handle_filament_cancel(again)
    assert again.response == {'state': 'noop'}


def test_filament_stop_targets_current_operation_without_receipt(material):
    request = CancelWebRequest(scope='current')
    material.filament_operation = dict(id='live', session=material.session_id, head='h2', state='running')
    material._handle_filament_cancel(request)
    assert request.response['id'] == 'live'
    assert material.filament_operation['cancel_requested'] is True
    material.filament_operation['state'] = 'complete'
    material._handle_filament_cancel(request)
    assert request.response == {'state': 'noop'}


@pytest.mark.parametrize('phase', ['preparing', 'heating', 'inserting', 'feeding'])
@pytest.mark.parametrize('cleanup_fails', [False, True])
def test_filament_cancel_at_checkpoints_stops_then_confirms_heater_off(service_material, monkeypatch, phase, cleanup_fails):
    from types import SimpleNamespace
    from wm_material import FilamentCancelled
    material, objects, state = service_material
    calls, feeds = [], []
    heater = {'temperature': 25 if phase == 'heating' else 250, 'target': 0, 'can_extrude': phase != 'heating'}
    clock = [1.]
    material.filament_operation = dict(id='cancel-test', session=material.session_id, head='h2', state='running')
    def cancel():
        request = cancellation_request(material)
        material._handle_filament_cancel(request)
        assert request.response['state'] == 'requested'
        assert material.filament_operation['state'] == 'running'
    def pause(deadline):
        clock[0] = deadline
        cancel()  # callback runs while the operation is waiting, without G-code
    material.printer.get_reactor = lambda: SimpleNamespace(monotonic=lambda: clock[0], pause=pause)
    objects['extruder2'] = SimpleNamespace(get_status=lambda now: dict(heater))
    state['toolhead']['extruder'] = 'extruder2'
    def run(script):
        calls.append(script)
        if 'TARGET=' in script:
            target = float(script.split('TARGET=')[1])
            if target == 0 and cleanup_fails: raise ValueError('heater cleanup failed')
            heater['target'] = target
    objects['gcode'] = SimpleNamespace(run_script_from_command=run)
    # Positioning now owns starting the selected physical heater.
    material._filament_planning()._prepare_service = lambda head, context: run(
        "SET_HEATER_TEMPERATURE HEATER=extruder%d TARGET=%.3f" % (head, context["heat_target"]))
    def feed(printer, sequence):
        feeds.append(sequence)
        cancel()
    monkeypatch.setattr('wm_material.run_standalone_extrusion_sequence', feed)
    if phase == 'preparing': cancel()
    if phase == 'feeding': state['filament_switch_sensor filament2']['filament_detected'] = True
    plan = {'service': {}, 'target': 250, 'head': 'h2', 'class': 'pla',
            'identity': material._profiles()[0]['h2']}
    with pytest.raises(FilamentCancelled): material._standalone_filament()._execute_filament(FakeCommand(), 2, 'load', plan)
    assert len(feeds) == (1 if phase == 'feeding' else 0)
    assert 'M400' in calls
    assert material.filament_operation['cancelled'] is True
    assert material.filament_operation['state'] == ('unknown' if cleanup_fails else 'failed')
    if not cleanup_fails: assert heater['target'] == 0


@pytest.mark.parametrize('action', ['load', 'unload'])
@pytest.mark.parametrize('axes', ['xy', 'xyz'])
@pytest.mark.parametrize('fault', ['none', 'ignored_off', 'off_exception', 'transient_off', 'sensor', 'purge', 'wipe'])
def test_service_completion_requires_heater_off_and_sensor_readback(service_material, monkeypatch, action, fault, axes):
    from types import SimpleNamespace
    material, objects, state = service_material
    state['toolhead']['homed_axes'] = axes
    if action == "unload" and fault in ("purge", "wipe"): return
    calls, feeds = [], []
    heater = dict(temperature=250, target=0, can_extrude=True)
    material.filament_operation = dict(id='finish-test', session=material.session_id, head='h2', state='running')
    objects['extruder2'] = SimpleNamespace(get_status=lambda now: dict(heater))
    state['toolhead']['extruder'] = 'extruder2'
    state['filament_switch_sensor filament2']['filament_detected'] = True
    off_attempts = []
    def run(script):
        calls.append(script)
        if script == 'WIPE_NOZZLE XY_ONLY=1\nM400':
            assert len(feeds) == 2 and heater['target'] == 250
            if fault == 'wipe': raise ValueError('wipe failed')
        if 'TARGET=' not in script: return
        target = float(script.split('TARGET=')[1])
        if target == 0:
            off_attempts.append(script)
            if fault == 'ignored_off': return
            if fault == 'off_exception' or (fault == 'transient_off' and len(off_attempts) == 1):
                raise ValueError('heater off failed')
        heater['target'] = target
    objects['gcode'] = SimpleNamespace(run_script_from_command=run)
    # Positioning now owns starting the selected physical heater.
    material._filament_planning()._prepare_service = lambda head, context: run(
        "SET_HEATER_TEMPERATURE HEATER=extruder%d TARGET=%.3f" % (head, context["heat_target"]))
    def feed(printer, sequence):
        feeds.append(sequence)
        if fault == "purge" and len(feeds) == 2: raise ValueError("purge failed")
        state['filament_switch_sensor filament2']['filament_detected'] = (action == 'load') != (fault == 'sensor')
    monkeypatch.setattr('wm_material.run_standalone_extrusion_sequence', feed)
    plan = dict(service={}, target=250, head='h2', identity=material._profiles()[0]['h2'], **{'class': 'pla'})
    clock = [1.]
    def pause(waketime):  # nobody pulls the filament: the removal prompt times out
        clock[0] = waketime + 1.
        return clock[0]
    material.printer.monotonic, material.printer.pause = (lambda: clock[0]), pause
    if fault == 'none' or (fault == 'sensor' and action == 'unload'):
        material._standalone_filament()._execute_filament(FakeCommand(), 2, action, plan)
        assert material.filament_operation['state'] == 'complete'
        assert len(off_attempts) == 1
    else:
        with pytest.raises(ValueError): material._standalone_filament()._execute_filament(FakeCommand(), 2, action, plan)
        assert material.filament_operation['state'] == ('unknown' if fault in ('ignored_off', 'off_exception') else 'failed')
        assert 'M400' in calls
        assert len(off_attempts) == (1 if fault in ("purge", "wipe") or (fault == "sensor" and action == "load") else 2)
    if action == 'load' and fault == 'none':
        assert feeds == ['G1 E80 F400', 'G1 E50 F400']
        assert 'WIPE_NOZZLE XY_ONLY=1\nM400' in calls
        assert material._filament_state()._load_filament_flags()['h2'] is True
    if fault == 'purge':
        assert 'WIPE_NOZZLE XY_ONLY=1\nM400' not in calls
        assert material._hotend_material_history()['h2']['state'] == 'mixed'
    if fault == 'wipe':
        assert material._hotend_material_history()['h2']['state'] == 'purged'
    if fault in ('purge', 'wipe'): assert material._filament_state()._load_filament_flags().get('h2', False) is False
    assert len(feeds) == (2 if action == 'load' and fault != 'sensor' else 1)  # No replay during cleanup.
    assert (heater['target'] == 0) == (fault not in ('ignored_off', 'off_exception'))


@pytest.mark.parametrize('detected', [False, None])
def test_empty_lane_hides_saved_identity_without_forgetting_it(filament_check, detected):
    material, sensor, _ = filament_check
    saved = material._profiles()
    sensor.detected = detected
    row = material._lane_data(1)['wmplus_tool_2']
    assert row['loaded'] is False
    for field in ('material', 'brand', 'color', 'name'): assert row[field] == ''
    for field in ('nozzle_temp', 'bed_temp', 'nozzle_temp_min', 'nozzle_temp_max'): assert row[field] == 0
    assert material._profiles() == saved
    sensor.detected = True
    assert material._lane_data(1)['wmplus_tool_2']['material'] == 'PETG'  # a brief edge is not a durable unload


@pytest.mark.parametrize('scenario', ['standalone', 'openace', 'AFC', 'changed_owner', 'changed_session', 'stopped', 'write_failure'])
def test_lane_publisher_reconciles_only_verified_owner_projections(material, monkeypatch, scenario):
    import io
    from types import SimpleNamespace
    from urllib.parse import urlparse, parse_qs
    database = {'openace_tool_0': {'lane': '0'}, 'wmplus_tool_9': {'lane': '9'},
                'foreign_lane': {'lane': '8'}, 'openace_tool_custom': {'lane': '7'}}
    before = dict(database)
    owner = scenario if scenario in ('openace', 'AFC') else 'standalone'
    rows = {} if owner != 'standalone' else {'wmplus_tool_0': {'lane': '0', 'loaded': False}}
    material._afc_stopped = scenario == 'stopped'
    material._afc_busy = True
    material._afc_last = None
    checks, writes = [], []
    material.printer.get_reactor = lambda: SimpleNamespace(register_async_callback=lambda f: f(0))
    def urlopen(request, timeout):
        parsed = urlparse(request.full_url)
        if parsed.path == '/printer/objects/query':
            checks.append(True)
            current = 'openace' if scenario == 'changed_owner' and len(checks) > 1 else owner
            session = 'new-session' if scenario == 'changed_session' else material.session_id
            result = {'status': {'wm_material': {'session_id': session, 'afc_metadata': {'owner': current}}}}
        elif request.method == 'GET': result = {'value': dict(database)}
        else:
            if scenario == 'write_failure': raise OSError('database unavailable')
            writes.append(request.method)
            if request.method == 'POST':
                body = json.loads(request.data);database[body['key']] = body['value']
            else: database.pop(parse_qs(parsed.query)['key'][0])
            result = {}
        return io.BytesIO(json.dumps({'result': result}).encode())
    monkeypatch.setattr('wm_material.urllib.request.urlopen', urlopen)
    material._afc_publish(rows)
    assert material._afc_busy is False
    if scenario in ('changed_owner', 'changed_session', 'stopped', 'write_failure'):
        assert database == before and material._afc_error and material._afc_last is None
    else:
        assert not material._afc_error and material._afc_last == rows
        assert 'wmplus_tool_9' not in database
        assert ('openace_tool_0' in database) == (owner != 'standalone')
        if owner == 'standalone': assert writes[0] == 'POST' and database['wmplus_tool_0'] == rows['wmplus_tool_0']
    assert database['foreign_lane'] == before['foreign_lane']
    assert database['openace_tool_custom'] == before['openace_tool_custom']


@pytest.mark.parametrize('lane', ['wmplus_tool_0', 'T0', 't0', '0'])
def test_remote_lane_alias_identifies_physical_head_despite_job_mapping(filament_check, lane):
    from types import SimpleNamespace
    material, sensor, _ = filament_check
    original = material.printer.lookup_object
    gcode = SimpleNamespace(create_gcode_command=lambda command, line, args: FakeCommand(**args))
    saved = SimpleNamespace(get_status=lambda now: {'variables': {'box_modify_t0': 2}})
    material.printer.lookup_object = lambda name, default=None: gcode if name == 'gcode' else saved if name == 'save_variables' else original('extruder2', default) if name == 'extruder' else original(name, default)
    class Command(FakeCommand):
        def get_command(self): return 'SET_COLOR'
    material.cmd_AFC_METADATA(Command(LANE=lane, COLOR='123456'))
    profiles = material._profiles()[0]
    assert profiles['h0']['color'] == '#123456'
    assert profiles['h2']['color'] != '#123456'
    assert material._lane_data(1)['wmplus_tool_0']['extruder_index'] == 0


@pytest.mark.parametrize('lane', ['openace_tool_2', 'h2', 'T4', '-1', '2.0', 'T2 extra', ''])
def test_remote_lane_alias_rejects_foreign_or_invalid_identifiers(filament_check, lane):
    material, _, _ = filament_check
    before = material._profiles()
    with pytest.raises(ValueError, match='Unknown WM\\+ lane'):
        material.cmd_AFC_METADATA(FakeCommand(LANE=lane, COLOR='123456'))
    assert material._profiles() == before


@pytest.mark.parametrize('presence', [True, False])
@pytest.mark.parametrize('fault', ['', 'drain', 'heater'])
def test_filament_recovery_confirms_stop_without_replaying_moves(service_material, presence, fault):
    from types import SimpleNamespace
    material, objects, state = service_material
    calls = []
    heater = {'target': 250}
    material.filament_operation = dict(id='interrupted', session='old-session', head='h2', action='load', state='failed')
    material._filament_state()._sensor_filament_status = lambda now, include_identity=True: {
        'h2': {'state': 'loaded' if presence else 'empty'}}
    objects['extruder2'] = SimpleNamespace(get_status=lambda now: dict(heater))
    def run(script):
        calls.append(script)
        if script == 'M400' and fault == 'drain': raise ValueError('drain failed')
        if 'TARGET=0' in script:
            if fault == 'heater': raise ValueError('heater command failed')
            heater['target'] = 0
    objects['gcode'] = SimpleNamespace(run_script_from_command=run)
    command = FakeCommand(HEAD='2', SESSION='stale', ID='other')  # Identity is not checked.
    if fault:
        with pytest.raises(ValueError, match='Head 3'): material.cmd_RECOVER_FILAMENT(command)
    else:
        material.cmd_RECOVER_FILAMENT(command)
        assert material.filament_operation['state'] == 'failed'  # Never converts a partial load to complete.
        assert material.filament_operation['recovered'] is True
        assert material.filament_operation['recovery_presence'] == ('loaded' if presence else 'empty')
    # Heater off is attempted even after a failed drain; nothing is replayed.
    assert calls == ['M400', 'SET_HEATER_TEMPERATURE HEATER=extruder2 TARGET=0']


def test_unknown_filament_history_allows_new_edit_and_print_admission(material):
    material.filament_operation = {'state': 'unknown', 'id': 'interrupted'}
    material.cmd_SET_FILAMENT(profile_command(material))
    material._print_admission(FakeCommand())
    assert material.filament_operation == {'state': 'unknown', 'id': 'interrupted'}


def test_imported_target_is_shared_by_load_and_unload(service_material):
    material, objects, state = service_material
    identity = {'brand': 'Generic', 'material': 'PLA', 'color': '#12ABCD',
                'nozzle_temp': 215, 'nozzle_temp_min': 190, 'nozzle_temp_max': 230}
    material.cmd_SET_FILAMENT(profile_command(material, PROFILE=json.dumps(identity).encode().hex()))
    assert material._filament_plan(2, 'load', 1)['target'] == 215
    state['filament_switch_sensor filament2']['filament_detected'] = True
    material._set_filament_loaded('h2', True)
    assert material._filament_plan(2, 'unload', 1)['target'] == 215
    assert material.filament_operation == {}
    assert material._profiles()[0]['h2'] == identity


@pytest.mark.parametrize('temperature', [None, 260])
def test_petg_service_load_and_unload_share_default_or_profile_temperature(service_material, temperature):
    material, objects, state = service_material
    identity = {'brand': 'Example', 'material': 'PETG', 'color': '#cd001a'}
    if temperature is not None:
        identity.update(nozzle_temp=temperature, nozzle_temp_min=240, nozzle_temp_max=270)
    material.cmd_SET_FILAMENT(profile_command(material, PROFILE=json.dumps(identity).encode().hex()))
    load = material._filament_plan(2, 'load', 1)
    state['filament_switch_sensor filament2']['filament_detected'] = True
    material._set_filament_loaded('h2', True)
    unload = material._filament_plan(2, 'unload', 1)
    assert load['target'] == unload['target'] == (250 if temperature is None else temperature)
    assert unload['class'] == 'petg'
    assert material.filament_operation == {}


@pytest.mark.parametrize('name', ['PLA-CF', 'PA6-GF', 'Custom'])
def test_explicit_temperature_does_not_invent_unknown_material_recipe(service_material, name):
    material, objects, state = service_material
    identity = {'brand': 'Generic', 'material': name, 'color': '#12ABCD', 'nozzle_temp': 250}
    material.cmd_SET_FILAMENT(profile_command(material, PROFILE=json.dumps(identity).encode().hex()))
    if name == 'Custom':
        with pytest.raises(ValueError, match='No supported load recipe for ' + name):
            material._filament_plan(2, 'load', 1)
    else:
        assert material._filament_plan(2, 'load', 1)['target'] == 250
    assert material.filament_operation == {}


@pytest.mark.parametrize('name,load_temp,unload_temp', [
    ('PCTG', 260, 260), ('PA6', 260, 260), ('PA12', 260, 260), ('PP', 240, 240)])
def test_builtin_added_materials_have_service_plans(service_material, name, load_temp, unload_temp):
    material, objects, state = service_material
    identity = {'brand': 'Generic', 'material': name, 'color': '#12ABCD'}
    material.cmd_SET_FILAMENT(profile_command(material, PROFILE=json.dumps(identity).encode().hex()))
    assert material._filament_plan(2, 'load', 1)['target'] == load_temp
    state['filament_switch_sensor filament2']['filament_detected'] = True
    material._set_filament_loaded('h2', True)
    assert material._filament_plan(2, 'unload', 1)['target'] == unload_temp
    assert material.filament_operation == {}


@pytest.mark.parametrize('axes,reference', [('', False), ('xy', False), ('xyz', False), ('xy', True)])
def test_service_never_homes_missing_z_reference(service_material, axes, reference):
    material, objects, state = service_material
    state['toolhead']['homed_axes'] = axes
    state['wmp_recovery']['z_reference_valid'] = reference
    plan = material._filament_plan(2, 'load', 1)
    assert plan['service']['needs_home'] == (axes == '')


@pytest.mark.parametrize('axes', ['', 'x', 'y', 'z', 'xz', 'yz'])
def test_service_plans_xy_homing_only(service_material, axes):
    material, objects, state = service_material
    state['toolhead']['homed_axes'] = axes
    plan = material._filament_plan(2, 'load', 1)
    assert plan['service']['needs_home']
    assert plan['description'].startswith('Home X/Y')


@pytest.mark.parametrize('result', ['ok', 'failure', 'unhomed', 'cancel'])
def test_service_homing_precedes_travel_and_stops_on_failure(service_material, result):
    from types import SimpleNamespace
    material, objects, state = service_material
    state['toolhead']['homed_axes'] = 'z'
    state['wmp_recovery']['z_reference_valid'] = True
    context = material._service_context(2, 1, allow_homing=True)
    scripts = []
    def run(script):
        scripts.append(script)
        if script == 'G28 X Y\nM400':
            if result == 'failure': raise ValueError('homing failed')
            state['toolhead']['homed_axes'] = '' if result == 'unhomed' else 'xyz'
            state['wmp_recovery']['z_reference_valid'] = result != 'reference'
            state['toolhead']['position'][2] = 7
            state['save_variables']['variables']['probe_tool'] = 1 if result == 'probe' else 0
            if result == 'calibration': state['save_variables']['variables']['t2_offset'] = [1, 0, 0]
            if result == 'cancel': material.filament_operation['cancel_requested'] = True
    objects['gcode'] = SimpleNamespace(run_script_from_command=run)
    if result == 'ok':
        material._prepare_service(2, context)
        assert scripts[0] == 'G28 X Y\nM400'
        assert any('_WMP_XY_TRAVEL X=-13' in script for script in scripts[1:])
    else:
        with pytest.raises(Exception): material._prepare_service(2, context)
        assert scripts == ['G28 X Y\nM400']


@pytest.mark.parametrize('failed_macro', ['_UNLOCK_TOOL', '_LOCK_TOOL'])
def test_service_shared_dock_mount_failure_stops_before_filament_service(service_material, failed_macro):
    from types import SimpleNamespace
    material, objects, state = service_material
    material._material_status()._attachment = lambda now: {'state': 'attached', 'head': 'h1'}
    calls = []
    def run(command):
        calls.append(command)
        if command.startswith(failed_macro + ' '):
            raise ValueError('shared toolhead check failed')
    objects['gcode'] = SimpleNamespace(run_script_from_command=run)
    context = material._service_context(2, 1)
    with pytest.raises(ValueError, match='shared toolhead check failed'):
        material._prepare_service(2, context)
    assert '_UNLOCK_TOOL T=1 SERVICE=1' in calls
    assert calls[-1].startswith(failed_macro + ' ')
    assert not any('ACTIVATE_EXTRUDER' in command or '_WMP_XY_TRAVEL X=-13' in command for command in calls)
    assert not any(command.startswith('_CHECK_CHANGE_TOOL ') for command in calls)


def test_loaded_flag_persists_but_present_sensor_does_not_reload(filament_check):
    material, sensor, _ = filament_check
    assert material._loaded_filament_status(1)['h2']['state'] == 'loaded'
    del material._loaded_flags
    assert material._loaded_filament_status(1)['h2']['state'] == 'loaded'
    sensor.detected = False
    assert material._loaded_filament_status(1)['h2']['state'] == 'empty'
    material._loaded_filament_status(1.3)  # Sustained loss, not a single poll.
    sensor.detected = True
    del material._loaded_flags
    # At idle, filament WM+ did not load reads as loaded (owner decision
    # 2026-12-02) but is not recorded as a WM+ load.
    record = material._loaded_filament_status(1)['h2']
    assert record['state'] == 'loaded' and record['sensor_present'] is True
    assert record['identity']['material'] == 'PETG'
    assert material._filament_state()._load_filament_flags()['h2'] is False
    material.printer.state = 'printing'
    material.printer.sd_active = True
    record = material._loaded_filament_status(1)['h2']
    assert record['state'] == 'empty' and 'identity' not in record


def test_present_unloaded_head_admits_load(service_material):
    material, objects, state = service_material
    material._set_filament_loaded('h2', False)
    reviewed = material._filament_plan(2, 'load', 1)
    state['filament_switch_sensor filament2']['filament_detected'] = True
    plan = material._filament_plan(2, 'load', 1)
    assert plan['head'] == 'h2'
    assert plan['source'] == reviewed['source']
    # Unload follows the sensor, not the saved loaded flag.
    assert material._filament_plan(2, 'unload', 1)['action'] == 'unload'


@pytest.mark.parametrize('needs_home', [False, True])
def test_filament_service_starts_heating_after_xy_home_before_tool_travel(service_material, needs_home):
    from types import SimpleNamespace
    material, objects, state = service_material
    material._material_status()._attachment = lambda now: {'state': 'attached', 'head': 'h0'}
    state['toolhead']['homed_axes'] = 'z' if needs_home else 'xyz'
    context = material._service_context(2, 1, allow_homing=True)
    calls = []
    def run(command):
        calls.append(command)
        if command.startswith('G28'):
            state['toolhead']['homed_axes'] = 'xyz'
    objects['gcode'] = SimpleNamespace(run_script_from_command=run)
    material._prepare_service(2, dict(context, heat_target=250))
    heat = calls.index('SET_HEATER_TEMPERATURE HEATER=extruder2 TARGET=250.000')
    assert heat < calls.index('_UNLOCK_TOOL T=0 SERVICE=1')
    assert heat < calls.index('_LOCK_TOOL T=2 SERVICE=1')
    assert heat < next(i for i, command in enumerate(calls) if command.startswith('_WMP_XY_TRAVEL X=-13'))
    if needs_home:
        assert calls.index('G28 X Y\nM400') < heat
    assert 'heat_target' not in context


def test_filament_service_homing_failure_does_not_start_heating(service_material):
    from types import SimpleNamespace
    material, objects, state = service_material
    state['toolhead']['homed_axes'] = 'z'
    context = material._service_context(2, 1, allow_homing=True)
    calls = []
    def run(command):
        calls.append(command)
        if command.startswith('G28'):
            raise ValueError('homing failed')
    objects['gcode'] = SimpleNamespace(run_script_from_command=run)
    with pytest.raises(ValueError, match='homing failed'):
        material._prepare_service(2, dict(context, heat_target=250))
    assert not any('SET_HEATER_TEMPERATURE' in command for command in calls)


def test_filament_service_mount_failure_turns_early_heating_off(service_material):
    from types import SimpleNamespace
    material, objects, state = service_material
    material._material_status()._attachment = lambda now: {'state': 'empty', 'head': ''}
    plan = material._filament_plan(2, 'load', 1)
    material.filament_operation = dict(id='mount-failure',session=material.session_id,head='h2',action='load',state='running')
    heater = {'temperature': 25, 'target': 0, 'can_extrude': False}
    objects['extruder2'] = SimpleNamespace(get_status=lambda now: dict(heater))
    calls = []
    def run(command):
        calls.append(command)
        if command.startswith('SET_HEATER_TEMPERATURE'):
            heater['target'] = float(command.split('TARGET=')[1])
        if command.startswith('_LOCK_TOOL'):
            raise ValueError('mount failed')
    objects['gcode'] = SimpleNamespace(run_script_from_command=run)
    with pytest.raises(ValueError, match='mount failed'):
        material._standalone_filament()._execute_filament(FakeCommand(), 2, 'load', plan)
    assert 'SET_HEATER_TEMPERATURE HEATER=extruder2 TARGET=250.000' in calls
    assert calls[-1] == 'SET_HEATER_TEMPERATURE HEATER=extruder2 TARGET=0'
    assert heater['target'] == 0
    assert not any(command.startswith('G1 E') for command in calls)


def test_load_recipe_distances_are_bound_to_plan_and_wipe_is_required(service_material):
    material, objects, state = service_material
    first = material._filament_plan(2, 'load', 1)
    assert (first['feed_mm'], first['purge_mm']) == (80, 50)
    material.load_purge_mm = 75
    second = material._filament_plan(2, 'load', 1)
    assert second['purge_mm'] == 75
    objects.pop('gcode_macro WIPE_NOZZLE')
    with pytest.raises(ValueError, match='wipe macro is unavailable'):
        material._filament_plan(2, 'load', 1)


def test_restart_sensor_defaults_do_not_erase_persisted_loaded_flag(filament_check):
    material, sensor, _ = filament_check
    material._filament_sensors_unavailable()
    sensor.detected = False
    del material._loaded_flags
    assert material._loaded_filament_status(1)['h2']['state'] == 'unknown'
    assert material._filament_state()._load_filament_flags()['h2'] is True
    material._filament_sensors_ready()
    ready_at = material._filament_sensors_ready_at
    assert material._loaded_filament_status(ready_at - .1)['h2']['state'] == 'unknown'
    assert material._filament_state()._load_filament_flags()['h2'] is True
    sensor.detected = True
    assert material._loaded_filament_status(ready_at)['h2']['state'] == 'loaded'
    sensor.detected = False
    assert material._loaded_filament_status(ready_at + 1)['h2']['state'] == 'empty'
    material._loaded_filament_status(ready_at + 1.3)
    del material._loaded_flags
    assert material._filament_state()._load_filament_flags()['h2'] is False


def test_shutdown_sensor_defaults_do_not_erase_loaded_flag(filament_check):
    material, sensor, _ = filament_check
    material._filament_sensors_unavailable()
    sensor.detected = False
    assert material._loaded_filament_status(10000)['h2']['state'] == 'unknown'
    assert material._filament_state()._load_filament_flags()['h2'] is True


def test_pause_origin_binds_after_sd_worker_stops_without_altering_saved_state(paused_origin_material):
    material, objects, state = paused_origin_material
    state['from_sd'] = state['active'] = True
    with pytest.raises(ValueError, match='finish pausing'):
        material._paused_filament_origin(2, 1)
    assert material._pause_origin['position'] is None
    objects['virtual_sdcard'].file_position = 125
    state['from_sd'] = state['active'] = False
    origin = material._paused_filament_origin(2, 1)
    assert origin['head'] == 'h2' and origin['file_position'] == 125
    assert origin == material._paused_filament_origin(2, 2)
    assert objects['gcode_move'].saved_states['PAUSE']['last_position'] == [20, 30, 5, 42]


@pytest.mark.parametrize('invalid', ['busy', 'openace', 'AFC', 'factor', 'missing'])
def test_prepare_resume_e_refuses_invalid_context_without_g92(paused_origin_material, invalid):
    from types import SimpleNamespace
    material, objects, state = paused_origin_material
    material._pause_origin['serviced'] = True
    calls = []
    objects['gcode'] = SimpleNamespace(run_script_from_command=calls.append)
    move = objects['gcode_move']
    saved = material._pause_origin['states']['PAUSE']
    saved.update(base_position=[0., 0., 0., 2.], extrude_factor=.8)
    move.last_position = list(saved['last_position'])
    move.extrude_factor = .8
    # Isolate post-return validation; busy exercises the real admission guard.
    if invalid == 'busy':
        state['active'] = True
    else:
        material._paused_service().cmd_CHECK_RESUME = lambda command: None
    if invalid in ('openace', 'AFC'):
        objects[invalid] = object()
    elif invalid == 'position':
        move.last_position[0] += 1
    elif invalid == 'factor':
        saved['extrude_factor'] = 0.
    elif invalid == 'missing':
        del saved['base_position']
    with pytest.raises(ValueError):
        material.cmd_PREPARE_RESUME_E(FakeCommand())
    assert calls == []


@pytest.mark.parametrize('change', ['session', 'owner', 'afc', 'unpaused', 'job', 'active', 'from_sd',
    'file', 'closed', 'position', 'return_position', 'park_position', 'mapping', 'temperature', 'head'])
def test_pause_origin_refuses_changed_job_or_resume_context(paused_origin_material, change):
    import io
    material, objects, state = paused_origin_material
    material._paused_filament_origin(2, 1)
    head = 2
    if change == 'session': material.session_id = 'new-session'
    elif change == 'owner': objects['openace'] = object()
    elif change == 'afc': objects['AFC'] = object()
    elif change == 'unpaused': state['paused'] = False
    elif change == 'job': state['job'] = 'printing'
    elif change in ('active', 'from_sd'): state[change] = True
    elif change == 'file': objects['virtual_sdcard'].current_file = io.StringIO('same filename, new job')
    elif change == 'closed': objects['virtual_sdcard'].current_file.close()
    elif change == 'position': objects['virtual_sdcard'].file_position += 1
    elif change == 'return_position': objects['gcode_move'].saved_states['PAUSE']['last_position'][0] += 1
    elif change == 'park_position': objects['gcode_move'].saved_states['PAUSEPARK']['last_position'][0] += 1
    elif change == 'mapping': state['variables']['box_modify_t2_backup'] = 1
    elif change == 'temperature': state['resume']['resume_temperature2'] = 240
    elif change == 'head': head = 1
    # Another head (D4) or a reopened file object is fine while still paused.
    if change in ('mapping', 'temperature', 'position', 'return_position', 'park_position', 'file', 'head'):
        material._paused_filament_origin(head, 2)
    else:
        with pytest.raises(ValueError): material._paused_filament_origin(head, 2)


def test_failed_pause_capture_invalidates_previous_origin_without_moving(paused_origin_material):
    material, objects, state = paused_origin_material
    state['paused'] = False
    material.cmd_CAPTURE_PAUSE(FakeCommand())
    assert material._pause_origin is None
    with pytest.raises(ValueError, match='unavailable'): material._paused_filament_origin(2, 2)


def test_paused_load_plan_is_bound_to_original_job_and_offsets(paused_origin_material):
    material, objects, state = paused_origin_material
    plan = material._filament_plan(2, 'load', 1)
    assert plan['pause_origin'] == material._paused_filament_origin(2, 1)
    assert plan['service']['restore_offset'] == [0.2, -0.1, 0.05]
    assert material._filament_context_valid(plan, 2)
    state['resume']['fan'] = 0
    assert material._filament_context_valid(plan, 3)
    assert not material._filament_context_valid({'head': 'h2'}, 3)


@pytest.mark.parametrize('condition', ['other_head', 'detached', 'no_service'])
def test_paused_plan_refuses_head_change_or_missing_service(paused_origin_material, condition):
    material, objects, state = paused_origin_material
    head = 2
    if condition == 'other_head': head = 1
    elif condition == 'detached': material._material_status()._attachment = lambda now: {'state': 'empty', 'head': ''}
    else: objects['wmp_recovery'] = None
    with pytest.raises(ValueError): material._filament_plan(head, 'load', 1)


@pytest.mark.parametrize('condition', ['running', 'unknown', 'unloaded', 'wrong_head', 'wrong_motor', 'sensor_clear', 'job_changed', 'ready'])
def test_resume_uses_live_sensor_and_original_head(paused_origin_material, condition):
    material, objects, state = paused_origin_material
    material._pause_origin.update(serviced=True, ready=True)
    objects['filament_switch_sensor filament2'].get_status(1)['filament_detected'] = condition != 'sensor_clear'
    if condition in ('running', 'unknown'): material.filament_operation = {'state': condition}
    elif condition == 'unloaded': material._pause_origin['ready'] = False
    elif condition == 'wrong_head': material._material_status()._attachment = lambda now: {'state': 'attached', 'head': 'h1'}
    elif condition == 'wrong_motor': objects['toolhead'].get_status(1)['extruder'] = 'extruder'
    elif condition == 'job_changed': state['job'] = 'printing'
    if condition in ('ready', 'unknown', 'unloaded'): material.cmd_CHECK_RESUME(FakeCommand())
    else:
        with pytest.raises(ValueError): material.cmd_CHECK_RESUME(FakeCommand())
    assert state['paused'] is True  # guard never resumes or moves by itself



# job_drift: the paused job is no longer compared with a snapshot (105d779).
@pytest.mark.parametrize('failure', ['none', 'purge'])
def test_paused_load_preserves_origin_and_resume_uses_live_sensor(paused_origin_material, monkeypatch, failure):
    from types import SimpleNamespace
    from copy import deepcopy
    material, objects, state = paused_origin_material
    sensor = objects['filament_switch_sensor filament2'].get_status(1)
    sensor['filament_detected'] = False
    material._set_filament_loaded('h2', False)
    plan = material._filament_plan(2, 'load', 1)
    before = deepcopy(objects['gcode_move'].saved_states)
    material._pause_origin.update(serviced=True, ready=False)
    material.filament_operation = {'id': 'paused-service', 'session': material.session_id, 'action': plan['action'], 'state': 'running', 'head': 'h2', 'pause_origin': plan['pause_origin']}
    heater = {'temperature': 250, 'target': 0, 'can_extrude': True}
    objects['extruder2'] = SimpleNamespace(get_status=lambda now: dict(heater))
    calls, feeds = [], []
    def run(script):
        calls.append(script)
        if 'TARGET=' in script: heater['target'] = float(script.split('TARGET=')[1])
    objects['gcode'] = SimpleNamespace(run_script_from_command=run)
    sensor['filament_detected'] = True  # presented at the gears, not yet loaded
    def feed(printer, script):
        feeds.append(script)
        if len(feeds) == 2 and failure == 'purge': raise ValueError('purge failed')
        if len(feeds) == 1 and failure == 'job_drift': objects['virtual_sdcard'].file_position += 1
    monkeypatch.setattr('wm_material.run_standalone_extrusion_sequence', feed)
    if failure == 'none':
        material._standalone_filament()._execute_filament(FakeCommand(), 2, 'load', plan)
        material.cmd_CHECK_RESUME(FakeCommand())
        assert material._pause_origin['ready'] is True
        assert feeds == ['G1 E80 F400', 'G1 E50 F400']
        assert calls.count('WIPE_NOZZLE XY_ONLY=1\nM400') == 1
    else:
        with pytest.raises(ValueError): material._standalone_filament()._execute_filament(FakeCommand(), 2, 'load', plan)
        material.cmd_CHECK_RESUME(FakeCommand())
        assert not material._pause_origin['ready']
        assert 'WIPE_NOZZLE XY_ONLY=1\nM400' not in calls
    assert objects['gcode_move'].saved_states == before
    assert state['paused'] is True and state['job'] == 'paused'
    assert heater['target'] == 0
    assert not any(command in '\n'.join(calls) for command in ('G28', 'RESTORE_GCODE_STATE', 'M24', 'RESUME', 'LOCK'))
    assert 'SET_GCODE_OFFSET X=0.20000 Y=-0.10000 Z=0.05000 MOVE=0' in calls


@pytest.mark.parametrize('condition', ['valid', 'missing_token', 'wrong_head',
    'loaded', 'unknown', 'detached', 'job_changed', 'running'])
def test_paused_identity_edit_is_scoped_and_never_moves(paused_origin_material, condition):
    material, objects, state = paused_origin_material
    material._filament_state()._loaded_filament_status = lambda now: {'h2': {'state': 'empty'}}
    updated = dict(material._profiles()[0]['h2'], nozzle_temp=240)
    command = profile_command(material, PAUSE=material._pause_origin['id'], PROFILE=json.dumps(updated).encode().hex())
    if condition == 'missing_token': command.args.pop('PAUSE')
    elif condition == 'wrong_token': command.args['PAUSE'] = '0' * 32
    elif condition == 'wrong_head': command.args['HEAD'] = '1'
    elif condition in ('loaded', 'unknown'):
        material._filament_state()._loaded_filament_status = lambda now: {'h2': {'state': condition}}
    elif condition == 'detached': material._material_status()._attachment = lambda now: {'state': 'none'}
    elif condition == 'job_changed': state['job'] = 'printing'
    elif condition == 'cancelled': state.update(job='cancelled', paused=False)
    elif condition == 'running': material.filament_operation = {'state': 'running'}
    before = material._profiles()
    if condition == 'valid':
        material.cmd_SET_FILAMENT(command)
        assert material._profiles()[0]['h2']['material'] == 'PETG'
    else:
        with pytest.raises(ValueError): material.cmd_SET_FILAMENT(command)
        assert material._profiles() == before
    assert state['paused'] == (condition != 'cancelled')


@pytest.mark.parametrize('condition', ['idle', 'worker_active', 'sd_command', 'tool_running', 'tool_unknown'])
def test_resume_refuses_unpaused_or_busy_context_even_without_service(paused_origin_material, condition):
    material, objects, state = paused_origin_material
    assert not material._pause_origin.get('serviced')
    objects['filament_switch_sensor filament2'].get_status(1)['filament_detected'] = True
    if condition == 'idle': state.update(paused=False, job='standby')
    elif condition == 'worker_active': state['active'] = True
    elif condition == 'sd_command': state['from_sd'] = True
    else: material.toolhead_operation = {'state': condition.removeprefix('tool_')}
    if condition == 'tool_unknown': material.cmd_CHECK_RESUME(FakeCommand())
    else:
        with pytest.raises(ValueError): material.cmd_CHECK_RESUME(FakeCommand())


@pytest.mark.parametrize('condition', ['loaded', 'empty', 'unknown', 'missing_origin'])
def test_resume_checks_runout_before_any_replacement_operation(paused_origin_material, condition):
    material, objects, state = paused_origin_material
    material._filament_state()._loaded_filament_status = lambda now: {'h2': {'state': condition}}
    if condition == 'missing_origin': material._pause_origin = None
    objects['filament_switch_sensor filament2'].get_status(1)['filament_detected'] = condition != 'empty'
    if condition == 'empty':
        with pytest.raises(ValueError, match='Load filament in Head 3'):
            material.cmd_CHECK_RESUME(FakeCommand())
    else:
        material.cmd_CHECK_RESUME(FakeCommand())
    assert state['paused'] is True


@pytest.mark.parametrize('paused', [False, True])
@pytest.mark.parametrize('axes', ['', 'xy', 'z', 'xyz'])
@pytest.mark.parametrize('reference', [False, True])
def test_filament_position_guidance_never_requires_z(service_material, paused, axes, reference):
    from types import SimpleNamespace
    material, objects, state = service_material
    objects['pause_resume'] = SimpleNamespace(get_status=lambda now: {'is_paused': paused})
    state['toolhead']['homed_axes'] = axes
    state['wmp_recovery']['z_reference_valid'] = reference
    position = material._filament_position_status(1)
    assert position == {'ready': True, 'home_xy': 'xy' not in axes}
    assert material._service_context(2, 1, allow_homing=True)['needs_home'] == ('xy' not in axes)
    assert material.filament_operation == {}


@pytest.mark.parametrize('state', ['pending', 'running', 'complete', 'failed'])
def test_only_running_identification_blocks_filament_and_print(material, state):
    from types import SimpleNamespace
    original = material.printer.lookup_object
    recovery = SimpleNamespace(get_status=lambda now: {'identification': {'state': state}})
    material.printer.lookup_object = lambda name, default=None: recovery if name == 'wmp_recovery' else original(name, default)
    if state in ('pending', 'running'):
        assert not material._idle_for_filament_settings(1)
        with pytest.raises(ValueError, match='(?i)head identification'):
            material._service_context(2, 1)
        with pytest.raises(ValueError, match='(?i)head identification'):
            material._print_admission(FakeCommand())
    else:
        assert material._idle_for_filament_settings(1)
        material.cmd_SET_FILAMENT(profile_command(material))
        material._print_admission(FakeCommand())
    recovery.get_status = lambda now: {'identification': {'state': 'idle'}}
    assert material._idle_for_filament_settings(1)


def test_paused_editor_cannot_bypass_identification_lock(material):
    from types import SimpleNamespace
    original = material.printer.lookup_object
    recovery = SimpleNamespace(get_status=lambda now: {'identification': {'state': 'running'}})
    material.printer.lookup_object = lambda name, default=None: recovery if name == 'wmp_recovery' else original(name, default)
    material.printer.paused = True
    def unexpected_origin(*args):
        raise AssertionError('Paused editor must not be consulted during identification lock')
    material._paused_service()._paused_filament_origin = unexpected_origin
    with pytest.raises(ValueError, match='Resolve head identification'):
        material.cmd_SET_FILAMENT(FakeCommand(HEAD=2, PAUSE='previous-paused-job'))


def test_hotend_history_survives_unload_sensor_clear_and_profile_edit(filament_check):
    material, sensor, _ = filament_check
    identity = {'brand': 'Generic', 'material': 'PETG', 'color': '#112233',
                'nozzle_temp_min': 230, 'nozzle_temp_max': 250}
    material._record_hotend_material('h2', identity, purged=True)
    identity['material'] = 'PLA'  # Caller mutation must not rewrite history.
    material._set_filament_loaded('h2', False)
    sensor.detected = False
    material._loaded_filament_status(1)
    material.cmd_SET_FILAMENT(profile_command(material))
    restarted = WMMaterial.__new__(WMMaterial)
    restarted.profile_path = material.profile_path
    record = restarted._hotend_material_history()['h2']
    assert record == {'state': 'purged', 'materials': [dict(identity, material='PETG')],
                      'unknown_residue': False}


def test_interrupted_feed_preserves_both_residual_materials(sequence_material, monkeypatch):
    material, _ = sequence_material
    incoming = dict(material._profiles()[0]['h2'], nozzle_temp_min=230, nozzle_temp_max=270)
    material.cmd_SET_FILAMENT(profile_command(material, PROFILE=json.dumps(incoming).encode().hex()))
    previous = {'brand': 'Generic', 'material': 'ABS', 'color': '#ffffff', 'nozzle_temp_min': 240, 'nozzle_temp_max': 260}
    material._record_hotend_material('h2', previous, purged=True)
    incoming = material._profiles()[0]['h2']
    def interrupted(*args):
        record = material._hotend_material_history()['h2']
        assert record['state'] == 'mixed'
        assert record['materials'] == [previous, incoming]
        raise RuntimeError('feed interrupted')
    monkeypatch.setattr('wm_material.run_standalone_extrusion_sequence', interrupted)
    with pytest.raises(RuntimeError, match='feed interrupted'):
        material.cmd_FILAMENT_SEQUENCE(sequence_command(material))
    assert material._hotend_material_history()['h2']['state'] == 'mixed'


def test_completed_purge_replaces_history_and_preserves_other_heads(sequence_material, monkeypatch):
    material, _ = sequence_material
    old = {'brand': 'Generic', 'material': 'ABS', 'color': '#ffffff'}
    material._record_hotend_material('h3', old, purged=True)
    monkeypatch.setattr('wm_material.run_standalone_extrusion_sequence', lambda *args: None)
    material.cmd_FILAMENT_SEQUENCE(sequence_command(material))
    history = material._hotend_material_history()
    assert history['h3']['materials'] == [old]
    assert history['h2'] == {'state': 'purged', 'materials': [material._profiles()[0]['h2']],
                             'unknown_residue': False}


def test_unknown_history_is_not_inferred_from_current_profile(service_material):
    material, _, _ = service_material
    assert material._hotend_material_history() == {}
    assert material._filament_plan(2, 'load', 1)['previous_material'] is None
    identity = material._profiles()[0]['h2']
    material._record_hotend_material('h2', identity, purged=False)
    assert material._hotend_material_history()['h2']['unknown_residue'] is True


def test_corrupt_history_allows_unknown_plan_and_preserves_original(service_material):
    from pathlib import Path
    material, _, _ = service_material
    path = Path(material.profile_path).with_name('wmp_hotend_materials.json')
    path.write_bytes(b'{broken\xff')
    plan = material._filament_plan(2, 'load', 1)
    assert plan['previous_material'] is None
    assert 'unknown' in plan['transition_note']
    assert plan['history_error']
    assert list(path.parent.glob(path.name + '.invalid-*')) == []
    material._record_hotend_material('h2', material._profiles()[0]['h2'], purged=False)
    assert next(path.parent.glob(path.name + '.invalid-*')).read_bytes() == b'{broken\xff'
    assert material._hotend_material_history()['h2']['unknown_residue'] is True
    material._record_hotend_material('h2', material._profiles()[0]['h2'], purged=True)
    assert material._hotend_material_history()['h2']['state'] == 'purged'


def test_corrupt_history_preservation_failure_retains_bytes_without_blocking(service_material, monkeypatch):
    from pathlib import Path
    material, _, _ = service_material
    path = Path(material.profile_path).with_name('wmp_hotend_materials.json')
    path.write_text('{broken')
    def fail(*args):
        raise OSError('read-only storage')
    monkeypatch.setattr('wm_material.os.link', fail)
    material._record_hotend_material('h2', material._profiles()[0]['h2'], purged=True)
    assert path.read_text() == '{broken'
    assert material._hotend_material_history() == {}


def test_history_write_failure_prevents_feed_and_preserves_old_record(sequence_material, monkeypatch):
    from pathlib import Path
    material, _ = sequence_material
    incoming = dict(material._profiles()[0]['h2'], nozzle_temp_min=230, nozzle_temp_max=270)
    material.cmd_SET_FILAMENT(profile_command(material, PROFILE=json.dumps(incoming).encode().hex()))
    old = {'brand': 'Generic', 'material': 'ABS', 'color': '#ffffff', 'nozzle_temp_min': 240, 'nozzle_temp_max': 260}
    material._record_hotend_material('h2', old, purged=True)
    path = Path(material.profile_path).with_name('wmp_hotend_materials.json')
    original = path.read_bytes()
    cmd = sequence_command(material)
    real_replace = __import__('os').replace
    def fail_history(source, target):
        if str(target) == str(path): raise OSError('disk unavailable')
        return real_replace(source, target)
    monkeypatch.setattr('wm_material.os.replace', fail_history)
    monkeypatch.setattr('wm_material.run_standalone_extrusion_sequence', lambda *args: pytest.fail('feed before history persisted'))
    with pytest.raises(OSError, match='disk unavailable'): material.cmd_FILAMENT_SEQUENCE(cmd)
    assert path.read_bytes() == original
    assert not list(path.parent.glob('.wmp-hotend-*'))


@pytest.mark.parametrize('old,new,expected', [
    ((240, 270, 260), (190, 245, 220), 245),
    ((190, 245, 220), (240, 270, 260), 240),
    ((200, 240, 220), (200, 240, 220), 220),
])
def test_transition_temperature_uses_directional_shared_limit(old, new, expected):
    from wm_material import transition_temperature
    def identity(values):
        return dict(brand='Generic', material='Custom polymer', color='#ffffff',
                    nozzle_temp_min=values[0], nozzle_temp_max=values[1], nozzle_temp=values[2])
    previous = dict(state='purged', materials=[identity(old)], unknown_residue=False)
    assert transition_temperature(identity(new), previous, new[2])[0] == expected


def test_transition_without_shared_range_heats_for_the_residue_and_never_refuses():
    from wm_material import transition_temperature
    old = dict(brand='Generic', material='PA', color='#ffffff', nozzle_temp_min=250, nozzle_temp_max=270)
    new = dict(brand='Generic', material='PLA', color='#ffffff', nozzle_temp_min=190, nozzle_temp_max=230)
    previous = dict(state='purged', materials=[old], unknown_residue=False)
    target, note = transition_temperature(new, previous, 220)
    assert target >= 250 and 'longer purge' in note  # At least the residue's lower bound.
    del old['nozzle_temp_min']
    old['material'] = 'Custom polymer'
    with pytest.raises(ValueError, match='valid nozzle temperature range'): transition_temperature(new, previous, 220)


def test_transition_checks_all_mixed_residue_and_reports_unknown():
    from wm_material import transition_temperature
    new = dict(brand='Generic', material='PETG', color='#ffffff', nozzle_temp_min=220, nozzle_temp_max=260)
    low = dict(new, material='PLA', nozzle_temp_min=190, nozzle_temp_max=235)
    high = dict(new, material='PC', nozzle_temp_min=240, nozzle_temp_max=270)
    previous = dict(state='mixed', materials=[low, high], unknown_residue=False)
    assert transition_temperature(new, previous, 250)[0] >= 250
    previous['unknown_residue'] = True
    target, note = transition_temperature(new, previous, 230)
    assert target >= 240 and 'unknown' in note
    target, note = transition_temperature(new, None, 250)
    assert target == 250 and 'unknown' in note


def test_load_plan_binds_transition_target_and_explanation(service_material):
    material, _, _ = service_material
    old = dict(brand='Generic', material='PETG', color='#ffffff', nozzle_temp_min=240, nozzle_temp_max=270, nozzle_temp=260)
    new = dict(brand='Generic', material='PLA', color='#000000', nozzle_temp_min=190, nozzle_temp_max=225, nozzle_temp=220)
    material._record_hotend_material('h2', old, purged=True)
    material.cmd_SET_FILAMENT(profile_command(material, PROFILE=json.dumps(new).encode().hex()))
    plan = material._filament_plan(2, 'load', 1)
    # Different families with overlapping ranges load at the middle of the
    # overlap (owner spec, R5-MATERIAL-FAMILY-PURGE): PETG 220-260, PLA 190-240.
    assert plan['target'] == 230
    assert 'loading at 230 C, the middle of the shared 220–240 C range' in plan['description']
    assert plan['previous_material']['materials'] == [old]
    # Bounds and history are part of the reviewed token, not an unreviewed override.
    material._record_hotend_material('h2', dict(old, nozzle_temp_min=240, nozzle_temp_max=242), purged=True)
    changed = material._filament_plan(2, 'load', 1)
    assert changed['target'] == 230


@pytest.mark.parametrize('incoming,previous,target,expected', [
    ('PLA', 'ABS', 220, 240), ('ABS', 'PLA', 250, 240),
    ('PLA Matte', 'PETG', 220, 240), ('PETG', 'PLA Matte', 250, 220),
    ('PCTG', 'ABS', 260, 240),
])
def test_builtin_transition_ranges(incoming, previous, target, expected):
    from wm_material import transition_temperature
    identity = dict(brand='Generic', material=incoming, color='#ffffff')
    old = dict(identity, material=previous)
    chosen, note = transition_temperature(identity, dict(state='purged', materials=[old], unknown_residue=False), target)
    assert chosen == expected and 'generic' in note


def test_generic_swap_ranges_override_spool_printing_bounds():
    from wm_material import material_temperature_range, transition_temperature
    pla = dict(brand='Specific', material='PLA', color='#ffffff', nozzle_temp_min=195, nozzle_temp_max=225)
    assert material_temperature_range(pla) == (190,240,'generic')
    assert material_temperature_range(dict(pla, nozzle_temp_min=0)) == (190,240,'generic')
    abs_ = dict(brand='Generic', material='ABS', color='#ffffff')
    assert transition_temperature(pla, dict(state='purged', materials=[abs_], unknown_residue=False),220)[0] == 240


def test_every_builtin_has_explicit_range_or_honest_service_point():
    from wm_material import MATERIALS, material_temperature_range
    for name, target in MATERIALS:
        low, high, source = material_temperature_range(dict(brand='Generic',material=name,color='#ffffff'))
        assert low <= target <= high
        if name in ('PET','TPE','Marble','Wood'):
            assert source == 'recipe-only' and low == high == target
        else:
            assert source == 'generic' and low < high


@pytest.mark.parametrize('interrupt_at', [1, 2])
def test_partial_load_never_persists_ready_before_purge_completes(sequence_material, monkeypatch, interrupt_at):
    material, _ = sequence_material
    calls = []
    def interrupted(printer, script):
        calls.append(script)
        assert material._filament_state()._load_filament_flags().get('h2', False) is False
        if len(calls) == interrupt_at:
            raise SystemExit('process lost')
    monkeypatch.setattr('wm_material.run_standalone_extrusion_sequence', interrupted)
    with pytest.raises(SystemExit):
        material.cmd_FILAMENT_SEQUENCE(sequence_command(material))
    del material._loaded_flags
    assert material._filament_state()._load_filament_flags().get('h2', False) is False


@pytest.mark.parametrize('writer', ['loaded', 'history'])
def test_filament_state_rename_is_durable_before_dispatch(sequence_material, monkeypatch, writer):
    import os
    import stat
    material, _ = sequence_material
    events = []
    real_replace, real_fsync = os.replace, os.fsync
    def replace(source, target):
        real_replace(source, target)
        events.append(('rename', str(target)))
    def fsync(fd):
        directory = stat.S_ISDIR(os.fstat(fd).st_mode)
        real_fsync(fd)
        events.append(('directory' if directory else 'file', fd))
    monkeypatch.setattr('wm_material.os.replace', replace)
    monkeypatch.setattr('wm_material.os.fsync', fsync)
    if writer == 'loaded':
        material._set_filament_loaded('h2', True)
    else:
        material._record_hotend_material('h2', material._profiles()[0]['h2'], purged=False)
    assert [kind for kind, _ in events] == ['file', 'rename', 'directory']


@pytest.mark.parametrize('action', ['load', 'unload'])
def test_state_directory_flush_failure_preserves_load_write_boundary(sequence_material, monkeypatch, action):
    import os
    import stat
    from types import SimpleNamespace
    material, objects = sequence_material
    if action == 'unload':
        material._set_filament_loaded('h2', True)
        material._filament_state()._sensor_filament_status = lambda now, include_identity=True: {'h2': {'state': 'loaded', 'identity': material._profiles()[0]['h2']}}
        objects['extruder2'] = SimpleNamespace(get_status=lambda now: {'temperature':250., 'target':250., 'can_extrude':True})
    command = sequence_command(material, action)
    real_fsync = os.fsync
    def failed_directory(fd):
        if stat.S_ISDIR(os.fstat(fd).st_mode):
            raise OSError('state directory flush failed')
        real_fsync(fd)
    # Isolate the state-file durability boundary; the journal has its own
    # write-failure tests and must not mask reaching this failure point.
    monkeypatch.setattr(material._standalone_filament(), '_persist_filament_operation', lambda: None)
    monkeypatch.setattr('wm_material.os.fsync', failed_directory)
    feeds = []
    monkeypatch.setattr('wm_material.run_standalone_extrusion_sequence', lambda *args: feeds.append(args))
    if action == 'load':
        # Hotend material history is a physical recipe prerequisite, unlike
        # optional presence metadata. Its failed write still stops extrusion.
        with pytest.raises(OSError, match='state directory flush failed'):
            material.cmd_FILAMENT_SEQUENCE(command)
        assert feeds == []
    else:
        material.cmd_FILAMENT_SEQUENCE(command)
        assert len(feeds) == 1
        assert material._filament_state()._load_filament_flags()['h2'] is False
        assert 'state directory flush failed' in material._filament_presence_error


def test_screen_configuration_excludes_bulk_data_and_tracks_changes(material):
    from types import SimpleNamespace
    settings = {
        'extruder': {'min_temp': 0, 'max_temp': 300, 'nozzle_diameter': .4,
                     'pid_kp': 99, 'sensor_pin': 'private'},
        'extruder1': {'min_temp': 5, 'max_temp': 310, 'nozzle_diameter': .6},
        'gcode_macro HUGE': {'gcode': 'X' * 200000},
    }
    saved = {'box_modify_t0': 3, 'box_modify_t1': 1, 'unrelated': 'X' * 200000}
    objects = {'configfile': SimpleNamespace(get_status=lambda now: {'settings': settings}),
               'save_variables': SimpleNamespace(get_status=lambda now: {'variables': saved})}
    material.printer.lookup_object = lambda name, default=None: objects.get(name, default)
    value = material._screen_configuration_status(1)
    assert 'screen_status_protocol' not in value
    assert value['physical_mapping'] == [3, 1, None, None]
    assert value['heater_settings']['extruder'] == dict(min_temp=0, max_temp=300, nozzle_diameter=.4)
    assert len(json.dumps(value)) < 500
    saved['box_modify_t0'] = 2
    settings['extruder']['max_temp'] = 280
    updated = material._screen_configuration_status(2)
    assert updated['physical_mapping'][0] == 2
    assert updated['heater_settings']['extruder']['max_temp'] == 280
    assert value['physical_mapping'][0] == 3
    assert value['heater_settings']['extruder']['max_temp'] == 300


def test_screen_configuration_never_invents_missing_or_invalid_settings(material):
    from types import SimpleNamespace
    objects = {'configfile': SimpleNamespace(get_status=lambda now: {'settings': {
        'extruder': {'min_temp': False, 'max_temp': float('nan'), 'nozzle_diameter': '0.4'}}}),
        'save_variables': SimpleNamespace(get_status=lambda now: {'variables': {
            'box_modify_t0': True, 'box_modify_t1': -1, 'box_modify_t2': 4, 'box_modify_t3': '3'}})}
    material.printer.lookup_object = lambda name, default=None: objects.get(name, default)
    value = material._screen_configuration_status(1)
    assert value['heater_settings']['extruder'] == {}
    assert value['physical_mapping'] == [None] * 4
    objects.clear()
    assert material._screen_configuration_status(2) == {'heater_settings': {}, 'physical_mapping': [None] * 4}


@pytest.mark.parametrize('axes', ['', 'xy', 'xyz'])
@pytest.mark.parametrize('z', [0, 20, 349])
def test_service_preparation_preserves_bed_height_without_z_reference(service_material, axes, z):
    from types import SimpleNamespace
    material, objects, state = service_material
    state['toolhead']['homed_axes'] = axes
    state['toolhead']['position'][2] = z
    state['wmp_recovery']['z_reference_valid'] = False
    calls = []
    def run(script):
        calls.extend(script.splitlines())
        if script == 'G28 X Y\nM400':
            state['toolhead']['homed_axes'] = 'xy'
    objects['gcode'] = SimpleNamespace(run_script_from_command=run)
    material._prepare_service(2, material._service_context(2, 1, allow_homing=True))
    assert calls.count('G28 X Y') == (not axes)
    assert state['toolhead']['position'][2] == z
    assert not state['wmp_recovery']['z_reference_valid']
    assert any(line.startswith('_WMP_XY_TRAVEL X=-13') for line in calls)
    assert any(line.startswith('_WMP_XY_TRAVEL Y=80') for line in calls)
    for line in calls:
        assert not line.startswith(('SET_KINEMATIC_POSITION', 'FORCE_MOVE', 'PROBE'))
        if line.startswith(('G0 ', 'G1 ', 'G28 ')):
            assert not any(word.startswith('Z') for word in line.split()[1:])


def test_save_cooperation_during_owned_procedures_and_calibration():
    from types import SimpleNamespace
    material = WMMaterial.__new__(WMMaterial)
    pauses = []
    reactor = SimpleNamespace(monotonic=lambda: 12.5, pause=pauses.append)
    objects = {}
    material.printer = SimpleNamespace(get_reactor=lambda: reactor,
        lookup_object=lambda name, default=None: objects.get(name, default))
    for state in ('idle', 'complete', 'failed', 'unknown'):
        material.toolhead_operation = {'state': state}
        material.filament_operation = {'state': state}
        material._material_status()._yield_saved_variables()
    assert not pauses
    material.toolhead_operation = {'state': 'running'}
    material._material_status()._yield_saved_variables();assert pauses == [12.5]
    material.toolhead_operation = {'state': 'complete'}
    material.filament_operation = {'state': 'running'}
    material._material_status()._yield_saved_variables();assert pauses == [12.5, 12.5]
    material.filament_operation = {'state': 'complete'}
    calibration = SimpleNamespace(active=False)
    objects['wmp_recovery'] = SimpleNamespace(calibration=calibration)
    material._material_status()._yield_saved_variables();assert len(pauses) == 2
    calibration.active = True
    material._material_status()._yield_saved_variables();assert len(pauses) == 3
    calibration.active = False
    material._material_status()._yield_saved_variables();assert len(pauses) == 3


def test_sunlu_simulated_pla_petg_round_trip_plans(service_material):
    """Exercise requested metadata simulation without heating real PLA as PETG."""
    material, objects, state = service_material
    sensor = state['filament_switch_sensor filament2']
    pla = dict(brand='Sunlu', material='PLA Matte', color='#f5b6cd')
    petg = dict(pla, material='PETG')
    other = dict(brand='Kexcelled', material='PLA Matte', color='#7D8A92')
    material._record_hotend_material('h3', other, purged=True)
    material._record_hotend_material('h2', pla, purged=True)
    for incoming, load_target, unload_target, shaping in (
            (petg, 230, 250, 'petg'), (pla, 230, 220, 'pla')):  # middle of PLA/PETG overlap
        material.cmd_SET_FILAMENT(profile_command(
            material, PROFILE=json.dumps(incoming).encode().hex()))
        load = material._filament_plan(2, 'load', 1)
        assert load['target'] == load_target
        assert load['identity'] == incoming
        assert load['feed_mm'] == 80 and load['purge_mm'] == 50
        assert 'wipe' in load['description']
        # Simulated successful feed/purge and sensor input, not physical evidence.
        material._record_hotend_material('h2', incoming, purged=True)
        sensor['filament_detected'] = True
        material._set_filament_loaded('h2', True)
        unload = material._filament_plan(2, 'unload', 1)
        assert unload['target'] == unload_target
        assert unload['class'] == shaping
        assert unload['identity'] == incoming
        material._set_filament_loaded('h2', False)
        sensor['filament_detected'] = False
        assert material._hotend_material_history()['h2']['materials'] == [incoming]
        assert material._hotend_material_history()['h3']['materials'] == [other]
    assert material.filament_operation == {}  # Only plans were produced.


@pytest.mark.parametrize('old,new,cross', [
    ('PLA', 'PLA Matte', False), ('PLA Silk', 'PLA', False),
    ('PETG', 'PETG Matte', False), ('PLA Matte', 'PETG', True),
    ('PETG', 'PLA Matte', True), ('PETG', 'PCTG', True),
    ('ABS', 'ASA', True), ('PA6', 'PA12', True),
])
def test_material_family_purge_classification(old, new, cross):
    from wm_material import cross_family_purge
    history = dict(materials=[dict(material=old)], unknown_residue=False)
    assert cross_family_purge(dict(material=new), history) is cross


@pytest.mark.parametrize('previous,cross', [
    (None, True), (dict(materials=[], unknown_residue=False), True),
    (dict(materials=[dict(material='PLA')], unknown_residue=True), True),
    (dict(materials=[dict(material='PLA'), dict(material='PETG')]), True),
    (dict(materials=[dict(material='PLA'), dict(material='PLA Matte')]), False),
])
def test_purge_family_unknown_and_mixed_residue(previous, cross):
    from wm_material import cross_family_purge
    assert cross_family_purge(dict(material='PLA'), previous) is cross


def test_cross_material_purge_setting_selects_and_binds_review(service_material):
    material, _, _ = service_material
    material.load_purge_mm = 40
    material.cross_material_purge_mm = 95
    incoming = dict(brand='Sunlu', material='PLA Matte', color='#f5b6cd')
    material.cmd_SET_FILAMENT(profile_command(material, PROFILE=json.dumps(incoming).encode().hex()))
    material._record_hotend_material('h2', dict(incoming, material='PLA'), purged=True)
    same = material._filament_plan(2, 'load', 1)
    assert same['purge_mm'] == 40 and same['purge_source'] == 'same_family'
    material._record_hotend_material('h2', dict(incoming, material='PETG'), purged=True)
    cross = material._filament_plan(2, 'load', 1)
    assert cross['purge_mm'] == 95 and cross['purge_source'] == 'cross_material'
    assert cross['feed_mm'] == same['feed_mm'] == 80
    assert 'purge 95 mm' in cross['description']
    material.cross_material_purge_mm = 110
    changed = material._filament_plan(2, 'load', 1)
    assert changed['purge_mm'] == 110


@pytest.mark.parametrize('timing', ['before_pause', 'after_pause'])
def test_other_head_runout_remains_visible_without_blocking_active_head_resume(paused_origin_material, timing):
    from copy import deepcopy
    material, objects, state = paused_origin_material
    records = {'h2': {'state': 'loaded'}, 'h3': {'state': 'loaded'}}
    material._filament_state()._sensor_filament_status = lambda now, include_identity=True: deepcopy(records)
    material._set_filament_loaded('h2', True)
    material._set_filament_loaded('h3', True)
    if timing == 'before_pause':
        material._pause_origin = None
        state.update(job='printing', paused=False)
    records['h3']['state'] = 'empty'
    material._loaded_filament_status(2)
    material._loaded_filament_status(2.3)
    if timing == 'before_pause':
        state.update(job='paused', paused=True)
        material.cmd_CAPTURE_PAUSE(FakeCommand())
    records['h3']['state'] = 'loaded'  # Reinserted at the inlet, not fed/purged.
    assert material._loaded_filament_status(3)['h3']['state'] == 'empty'
    assert material._paused_filament_status(3)['filament_required'] == ['h2', 'h3']
    material.cmd_CHECK_RESUME(FakeCommand())
    assert state['paused'] and state['job'] == 'paused'


@pytest.mark.parametrize('condition', ['already_empty', 'unknown_sensor', 'idle', 'openace', 'different_file', 'closed_file'])
def test_filament_loss_does_not_attach_unrelated_evidence_to_pause(paused_origin_material, condition):
    import io
    from copy import deepcopy
    material, objects, state = paused_origin_material
    records = {'h2': {'state': 'loaded'}, 'h3': {'state': 'empty'}}
    material._filament_state()._sensor_filament_status = lambda now, include_identity=True: deepcopy(records)
    material._set_filament_loaded('h3', condition != 'already_empty')
    if condition == 'unknown_sensor': records['h3']['state'] = 'unknown'
    elif condition == 'idle': state['job'] = 'standby'
    elif condition == 'openace': objects['openace'] = object()
    elif condition == 'closed_file': objects['virtual_sdcard'].current_file.close()
    elif condition == 'different_file':
        material._pause_origin = None
        material._loaded_filament_status(2)
        objects['virtual_sdcard'].current_file = io.StringIO('same name, different open job')
        material.cmd_CAPTURE_PAUSE(FakeCommand())
    material._loaded_filament_status(3)
    assert material._pause_origin.get('filament_required', []) == []


@pytest.mark.parametrize('failure', ['none', 'purge', 'return_lock', 'unrelated'])
@pytest.mark.parametrize('action', ['load', 'unload'])
def test_cross_head_paused_load_returns_origin_without_touching_z(paused_origin_material, monkeypatch, failure, action):
    from copy import deepcopy
    from types import SimpleNamespace
    material, objects, state = paused_origin_material
    profiles, revision = material._profiles()
    profiles['h3'] = dict(profiles['h2'])
    material._material_settings()._profiles = lambda: (deepcopy(profiles), revision)
    material._pause_origin['filament_required'] = ['h3']
    state['variables']['t3_offset'] = [0.3, 0.4, 0.2]
    mounted = {'head': 'h2'}
    material._material_status()._attachment = lambda now: {'state': 'attached', 'head': mounted['head']} if mounted['head'] else {'state': 'empty', 'head': ''}
    material._filament_state()._sensor_filament_status = lambda now, include_identity=True: {h: {'state': 'loaded', 'identity': profiles[h]} for h in ('h2', 'h3')}
    material._set_filament_loaded('h2', True)
    material._set_filament_loaded('h3', action == 'unload')
    heaters = {h: {'target': 0, 'temperature': 25, 'can_extrude': True} for h in ('extruder2', 'extruder3')}
    for name, heater in heaters.items(): objects[name] = SimpleNamespace(get_status=lambda now, heater=heater: dict(heater))
    settings = objects['configfile'].get_status(1)['settings']
    settings['extruder3'] = dict(settings['extruder2'])
    objects['configfile'] = SimpleNamespace(get_status=lambda now: {'settings': settings})
    objects['filament_switch_sensor docked2'] = SimpleNamespace(get_status=lambda now: {'filament_detected': True})
    objects['filament_switch_sensor docked3'] = SimpleNamespace(get_status=lambda now: {'filament_detected': True})
    objects['custom_hall'] = SimpleNamespace(get_status=lambda now: {'Raw': 4000 if mounted['head'] else 5000})
    objects['filament_switch_sensor sensor_b'] = SimpleNamespace(get_status=lambda now: {'filament_detected': bool(mounted['head'])})
    calls, feeds = [], []
    def run(script):
        calls.append(script)
        for line in script.splitlines():
            if line.startswith('_UNLOCK_TOOL '): mounted['head'] = ''
            if line.startswith('_LOCK_TOOL '):
                target = int(line.split('T=')[1].split()[0])
                if failure == 'return_lock' and target == 2: raise ValueError('return lock failed')
                mounted['head'] = 'h%d' % target
            if line.startswith('ACTIVATE_EXTRUDER'):
                objects['toolhead'].get_status(1)['extruder'] = line.split('=')[1]
            if line.startswith('SET_HEATER_TEMPERATURE'):
                fields = dict(part.split('=') for part in line.split()[1:])
                heaters[fields['HEATER']].update(target=float(fields['TARGET']), temperature=float(fields['TARGET']))
    objects['gcode'] = SimpleNamespace(run_script_from_command=run)
    def feed(printer, script):
        feeds.append(script)
        if len(feeds) == (2 if action == 'load' else 1):
            if failure == 'purge': raise ValueError('purge failed')
            if failure == 'calibration': state['variables']['t3_offset'] = [1., 1., 1.]
        if failure == 'unrelated':
            state['variables']['t1_offset'] = None
            state['variables']['t1_position'] = None
    monkeypatch.setattr('wm_material.run_standalone_extrusion_sequence', feed)
    before = deepcopy(objects['gcode_move'].saved_states)
    z_before = objects['toolhead'].get_status(1)['position'][2]
    plan = material._filament_plan(3, action, 1)
    assert plan['service']['restore_offset'] == pytest.approx([0.5, 0.3, 0.25])
    assert plan['service']['return_offset'] == [0.2, -0.1, 0.05]
    material._pause_origin.update(serviced=True, ready=False)
    material.filament_operation = {'id': 'paused-service', 'session': material.session_id, 'action': plan['action'], 'state': 'running', 'head': 'h3', 'pause_origin': plan['pause_origin']}
    if failure in ('none', 'unrelated'):
        material._standalone_filament()._execute_filament(FakeCommand(), 3, action, plan)
        assert mounted['head'] == 'h2'
        assert objects['toolhead'].get_status(1)['extruder'] == 'extruder2'
        assert material._filament_state()._load_filament_flags().get('h3', False) is (action == 'load')
        if action == 'load':
            assert calls.index('WIPE_NOZZLE XY_ONLY=1\nM400') < next(i for i, v in enumerate(calls) if 'ACTIVATE_EXTRUDER EXTRUDER=extruder2' in v)
        assert 'SET_GCODE_OFFSET X=0.20000 Y=-0.10000 Z=0.05000 MOVE=0' in calls
        material.cmd_CHECK_RESUME(FakeCommand())
    else:
        with pytest.raises(ValueError): material._standalone_filament()._execute_filament(FakeCommand(), 3, action, plan)
        with pytest.raises(ValueError): material.cmd_CHECK_RESUME(FakeCommand())
        assert not material._filament_state()._load_filament_flags().get('h3', False)
    assert objects['gcode_move'].saved_states == before
    assert objects['toolhead'].get_status(1)['position'][2] == z_before
    assert not any(line.startswith(('G28', 'G1 Z', 'G0 Z', 'RESTORE_GCODE_STATE', 'RESUME')) for script in calls for line in script.splitlines())
    assert heaters['extruder3']['target'] == 0
    assert state['paused'] and state['job'] == 'paused'
    assert 'returning' in [step['phase'] for step in material.filament_operation['steps']]


def test_paused_cross_head_identity_edit_uses_selected_head_not_origin(paused_origin_material):
    from types import SimpleNamespace
    material, objects, state = paused_origin_material
    material._pause_origin['filament_required'] = ['h3']
    material._filament_state()._loaded_filament_status = lambda now: {'h2': {'state': 'loaded'}, 'h3': {'state': 'empty'}}
    objects['extruder3'] = SimpleNamespace(get_status=lambda now: {'temperature': 25, 'target': 0})
    before = material._profiles()[0]['h2'].copy()
    command = profile_command(material, HEAD='3', PAUSE=material._pause_origin['id'])
    material.cmd_SET_FILAMENT(command)
    assert material._profiles()[0]['h3']['material'] == 'PETG'
    assert material._profiles()[0]['h2'] == before
    assert material._attachment(1) == {'state': 'attached', 'head': 'h2'}
    assert state['paused']


@pytest.mark.parametrize('stale', ['new_file', 'new_session', 'same_file'])
@pytest.mark.parametrize('operation', ['failed', 'complete', 'running', 'unknown'])
def test_new_print_pause_is_not_blocked_by_prior_cancelled_service(paused_origin_material, stale, operation):
    import io
    material, objects, state = paused_origin_material
    prior = material._pause_origin
    prior.update(serviced=True, ready=False, filament_required=['h3'])
    material.filament_operation = {'state': operation}
    if stale == 'new_file':
        prior['file'].close()
        objects['virtual_sdcard'].current_file = io.StringIO('new job at the same path')
    elif stale == 'new_session':
        material.session_id = 'new-session'
    material.cmd_CAPTURE_PAUSE(FakeCommand())
    assert material._pause_origin is not prior
    assert material._pause_origin['file'] is objects['virtual_sdcard'].current_file
    assert material._pause_origin['session'] == material.session_id
    assert material._pause_origin['filament_required'] == []
    assert state['paused'] and state['job'] == 'paused'


# Legacy/public service adapters must enter the same operation state machine.
def test_public_service_load_uses_managed_sequence_once(sequence_material, monkeypatch):
    from types import SimpleNamespace
    material, objects = sequence_material
    objects['gcode'] = SimpleNamespace(create_gcode_command=lambda name, line, args: FakeCommand(**args))
    scripts = []
    monkeypatch.setattr('wm_material.run_standalone_extrusion_sequence', lambda printer, script: scripts.append(script))
    command = FakeCommand(ACTION='load', HEAD='2', ID='public-load')
    material.cmd_FILAMENT_SERVICE(command)
    assert scripts == ['G1 E80 F400', 'G1 E50 F400']
    assert material.filament_operation['head'] == 'h2'
    assert material.filament_operation['id'] == 'public-load'
    assert material.filament_operation['state'] == 'complete'
    assert command.message == 'Filament operation public-load: complete'


@pytest.mark.parametrize('arguments', [
    {'T': '2'}, {'HEAD': '-1'}, {'HEAD': '4'}, {'HEAD': 'bad'},
    {'HEAD': '2', 'T': '0'}, {'HEAD': '2', 'TEMP': '220'},
    {'HEAD': '2', 'ACTION': 'extrude'},
])
def test_public_service_rejects_ambiguous_or_unsupported_parameters(sequence_material, monkeypatch, arguments):
    from types import SimpleNamespace
    material, objects = sequence_material
    objects['gcode'] = SimpleNamespace(create_gcode_command=lambda name, line, args: FakeCommand(**args))
    monkeypatch.setattr('wm_material.run_standalone_extrusion_sequence', lambda *args: pytest.fail('motion on invalid request'))
    with pytest.raises((ValueError, KeyError)):
        material.cmd_FILAMENT_SERVICE(FakeCommand(**dict({'ACTION': 'load'}, **arguments)))
    assert material.filament_operation == {}


@pytest.mark.parametrize('condition', ['printing', 'from_sd', 'busy', 'attachment'])
def test_public_service_preserves_admission(sequence_material, monkeypatch, condition):
    from types import SimpleNamespace
    material, objects = sequence_material
    objects['gcode'] = SimpleNamespace(create_gcode_command=lambda name, line, args: FakeCommand(**args))
    if condition == 'printing': material.printer.state = 'printing'
    elif condition == 'from_sd': objects['virtual_sdcard'].is_cmd_from_sd = lambda: True
    elif condition in ('unknown', 'busy'):
        material.filament_operation = {'id': 'previous', 'state': 'unknown' if condition == 'unknown' else 'running'}
    else: material._material_status()._attachment = lambda now: {'state': 'unknown'}
    monkeypatch.setattr('wm_material.run_standalone_extrusion_sequence', lambda *args: pytest.fail('motion on refused request'))
    with pytest.raises(ValueError):
        material.cmd_FILAMENT_SERVICE(FakeCommand(ACTION='load', HEAD='2'))


def test_public_service_ace_unload_uses_owner_and_readback(print_material):
    material, objects, _ = ace_unload_fixture(print_material)
    gcode = objects['gcode']
    gcode.create_gcode_command = lambda name, line, args: FakeCommand(**args)
    original = gcode.run_script_from_command
    def unload(script):
        original(script)
        objects['openace'].values['loaded']['h2'] = {'state': 'empty'}
    gcode.run_script_from_command = unload
    command = FakeCommand(ACTION='unload', HEAD='2', ID='public-unload')
    material.cmd_FILAMENT_SERVICE(command)
    assert gcode.scripts == []
    material.printer.get_reactor().callbacks.pop()(1.)
    assert gcode.scripts == ['OPENACE_UNLOAD HEAD=h2']
    assert material.filament_operation['id'] == 'public-unload'
    assert material.filament_operation['state'] == 'complete'


def test_public_service_does_not_choose_an_ace_slot(print_material):
    material, objects, _, _ = openace_start_fixture(print_material)
    material._filament_requests = set()
    material.filament_operation = {}
    material._material_owners()._openace_load_plans = lambda head, now: [{'source': 'ace0:1', 'token': 'some-token'}]
    objects['gcode'].create_gcode_command = lambda name, line, args: FakeCommand(**args)
    with pytest.raises(ValueError, match='Select an ACE slot'):
        material.cmd_FILAMENT_SERVICE(FakeCommand(ACTION='load', HEAD='2'))
    assert not objects['gcode'].scripts
    assert material.filament_operation['state'] == 'refused'


def test_insert_timeout_offers_the_same_load_again_and_alerts_while_waiting(service_material, monkeypatch):
    """ATTENTION-ALERTS: the insert wait drives the alert (and its head shake from
    inside the Load); a timeout names its reason and the Load to retry. The
    heater stays off until Retry."""
    from types import SimpleNamespace
    material, objects, state = service_material
    calls, waits = [], []
    heater = {'temperature': 250, 'target': 0, 'can_extrude': True}
    clock = [1.]
    material.filament_operation = dict(id='timeout-test', session=material.session_id, head='h2', state='running')
    def pause(deadline):
        clock[0] = deadline + 1.
    material.printer.get_reactor = lambda: SimpleNamespace(monotonic=lambda: clock[0], pause=pause)
    material._attention = SimpleNamespace(in_wait=lambda: waits.append(material.filament_operation.get('phase')))
    objects['extruder2'] = SimpleNamespace(get_status=lambda now: dict(heater))
    state['toolhead']['extruder'] = 'extruder2'
    def run(script):
        calls.append(script)
        if 'TARGET=' in script:
            heater['target'] = float(script.split('TARGET=')[1])
    objects['gcode'] = SimpleNamespace(run_script_from_command=run)
    material._filament_planning()._prepare_service = lambda head, context: run(
        "SET_HEATER_TEMPERATURE HEATER=extruder%d TARGET=%.3f" % (head, context["heat_target"]))
    plan = {'service': {}, 'target': 250, 'head': 'h2', 'class': 'pla',
            'identity': material._profiles()[0]['h2']}
    with pytest.raises(ValueError, match='No filament detected at Head 3 in 3 minutes'):
        material._standalone_filament()._execute_filament(FakeCommand(), 2, 'load', plan)
    operation = material.filament_operation
    assert operation['reason'] == 'insert_timeout'
    assert operation['retry'] == {'head': 'h2', 'action': 'load', 'source': None}
    assert operation['state'] == 'failed' and heater['target'] == 0
    assert waits and set(waits) == {'inserting'}


@pytest.mark.parametrize('pulled', [True, False])
def test_hand_fed_unload_asks_to_pull_only_once_the_tip_is_formed(service_material, monkeypatch, pulled):
    import wmp_unload_hold
    """Owner, 2026-12-08: no pull prompt while the tip forms; every hand-fed Unload
    then waits at "Pull the filament out" until the head sensor reads empty."""
    from types import SimpleNamespace
    material, objects, state = service_material
    calls, feeds, seen = [], [], []
    heater = {'temperature': 250, 'target': 0, 'can_extrude': True}
    clock = [1.]
    sensor = state['filament_switch_sensor filament2']
    sensor['filament_detected'] = True
    material.filament_operation = dict(id='unload-test', session=material.session_id, head='h2', state='running')
    def pause(deadline):
        seen.append((material.filament_operation.get('phase'), material.filament_operation.get('message')))
        if pulled:
            sensor['filament_detected'] = False
        clock[0] = deadline + (0 if pulled else 200)
    material.printer.get_reactor = lambda: SimpleNamespace(monotonic=lambda: clock[0], pause=pause)
    objects['extruder2'] = SimpleNamespace(get_status=lambda now: dict(heater))
    state['toolhead']['extruder'] = 'extruder2'
    def run(script):
        calls.append(script)
        if 'TARGET=' in script:
            heater['target'] = float(script.split('TARGET=')[1])
    objects['gcode'] = SimpleNamespace(run_script_from_command=run)
    material._filament_planning()._prepare_service = lambda head, context: run(
        "SET_HEATER_TEMPERATURE HEATER=extruder%d TARGET=%.3f" % (head, context["heat_target"]))
    def feed(printer, sequence):
        feeds.append((material.filament_operation.get('phase'), sequence))
    monkeypatch.setattr('wm_material.run_standalone_extrusion_sequence', feed)
    plan = {'service': {}, 'target': 250, 'head': 'h2', 'class': 'pla',
            'identity': material._profiles()[0]['h2']}
    held = []
    material._unload_hold = SimpleNamespace(eligible=wmp_unload_hold.UnloadHold.eligible,
                                            start=lambda *args: held.append(args))
    material._standalone_filament()._execute_filament(FakeCommand(), 2, 'unload', plan)
    operation = material.filament_operation
    labels = [(step['phase'], step['label']) for step in operation['steps']]
    assert ('feeding', "Form tip, don't pull yet") in labels
    assert labels[-1] == ('removing', 'Pull the filament out')
    assert [phase for phase, _ in labels].index('feeding') < [phase for phase, _ in labels].index('removing')
    # The pull prompt comes after the tip moves and the clearance retract, with the heater off.
    assert feeds and all(phase == 'feeding' for phase, _ in feeds)
    # WM-69: the nozzle stays hot through the pull and the hold takes it over.
    assert seen and seen[0] == ('removing', 'Pull the filament out of Head 3') and heater['target'] == 250
    assert held == [('h2', 'extruder2', 250)] and ('finishing', 'Finish') in labels
    assert operation['state'] == 'complete'
    assert operation['message'] == ('Filament unloaded.' if pulled else 'Filament unloaded. Please remove filament.')


def test_stop_while_pulling_turns_the_heater_off_and_holds_nothing(service_material, monkeypatch):
    import wmp_unload_hold
    from types import SimpleNamespace
    material, objects, state = service_material
    heater = {'temperature': 250, 'target': 0, 'can_extrude': True}
    clock = [1.]
    state['filament_switch_sensor filament2']['filament_detected'] = True
    material.filament_operation = dict(id='unload-stop', session=material.session_id, head='h2', state='running')
    def pause(deadline):
        material.filament_operation['cancel_requested'] = True
        clock[0] = deadline
    material.printer.get_reactor = lambda: SimpleNamespace(monotonic=lambda: clock[0], pause=pause)
    objects['extruder2'] = SimpleNamespace(get_status=lambda now: dict(heater))
    state['toolhead']['extruder'] = 'extruder2'
    def run(script):
        if 'TARGET=' in script:
            heater['target'] = float(script.split('TARGET=')[1])
    objects['gcode'] = SimpleNamespace(run_script_from_command=run)
    material._filament_planning()._prepare_service = lambda head, context: run(
        "SET_HEATER_TEMPERATURE HEATER=extruder%d TARGET=%.3f" % (head, context["heat_target"]))
    monkeypatch.setattr('wm_material.run_standalone_extrusion_sequence', lambda printer, sequence: None)
    held = []
    material._unload_hold = SimpleNamespace(eligible=wmp_unload_hold.UnloadHold.eligible,
                                            start=lambda *args: held.append(args))
    plan = {'service': {}, 'target': 250, 'head': 'h2', 'class': 'pla', 'identity': material._profiles()[0]['h2']}
    material._standalone_filament()._execute_filament(FakeCommand(), 2, 'unload', plan)
    assert heater['target'] == 0 and held == []
