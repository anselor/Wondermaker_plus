"""WMMaterial tests: aCE load/unload, service plans, toolhead take/dock, coordinated paused commands and worker scheduling.
Fixtures and fakes come from test_wm_material.py."""
import json
import os
import pytest
from test_wm_material import *  # noqa: F401,F403


def test_ace_unload_calls_public_owner_only_and_requires_empty_readback(print_material):
    material, objects, cmd = ace_unload_fixture(print_material)
    original = objects['gcode'].run_script_from_command
    def unload(script):
        original(script)
        objects['openace'].values['loaded']['h2'] = {'state': 'empty'}
    objects['gcode'].run_script_from_command = unload
    run_ace_filament_request(material, objects, cmd)
    assert objects['gcode'].scripts == ['OPENACE_UNLOAD HEAD=h2']
    assert material.filament_operation['state'] == 'complete'


def test_ace_unload_return_without_empty_reports_failure(print_material):
    material, objects, cmd = ace_unload_fixture(print_material)
    run_ace_filament_request(material, objects, cmd)
    assert objects['gcode'].scripts == ['OPENACE_UNLOAD HEAD=h2']
    assert material.filament_operation['state'] == 'failed'
    assert 'Head 3' in material.filament_operation['message']


def test_ace_unload_status_cache_is_local_to_publication(print_material):
    material, objects, cmd = ace_unload_fixture(print_material)
    original = objects['openace'].get_status
    calls = []
    def observed(now):
        calls.append(now)
        return original(now)
    objects['openace'].get_status = observed
    cache = {}
    for head in range(4):
        try: material._filament_plan(head, 'unload', 0, cache)
        except ValueError: pass
    assert len(calls) == 1
    material._filament_plan(2, 'unload', 1)
    assert calls == [0, 1]


def test_ace_load_uses_reviewed_virtual_tool_and_verified_destination(print_material):
    material, objects, cmd, plan = ace_load_fixture(print_material)
    original = objects['gcode'].run_script_from_command
    def load(script):
        original(script)
        objects['openace'].values['loaded']['h2'] = {'state': 'loaded', 'verified': True, 'destination': plan['destination'], 'identity': dict(plan['identity'])}
    objects['gcode'].run_script_from_command = load
    run_ace_filament_request(material, objects, cmd)
    assert objects['gcode'].scripts == ['OPENACE_SELECT TOOL=7']
    assert material.filament_operation['state'] == 'complete'


@pytest.mark.parametrize('result', ['unverified', 'empty'])
def test_ace_load_does_not_claim_completion_from_return_alone(print_material, result):
    material, objects, cmd, plan = ace_load_fixture(print_material)
    original = objects['gcode'].run_script_from_command
    def load(script):
        original(script)
        loaded = {'state': 'loaded', 'verified': True, 'destination': dict(plan['destination']), 'identity': dict(plan['identity'])}
        if result == 'wrong-source': loaded['destination']['slot'] = 2
        elif result == 'unverified': loaded['verified'] = False
        elif result == 'wrong-identity': loaded['identity']['material'] = 'PETG'
        else: loaded['state'] = 'empty'
        objects['openace'].values['loaded']['h2'] = loaded
    objects['gcode'].run_script_from_command = load
    run_ace_filament_request(material, objects, cmd)
    assert objects['gcode'].scripts == ['OPENACE_SELECT TOOL=7']
    assert material.filament_operation['state'] == 'failed'


def test_ace_load_aliases_share_source_but_display_chosen_tool(print_material):
    material, objects, cmd, plan = ace_load_fixture(print_material)
    ace = objects['openace'].values
    ace['default_tool_map']['9'] = dict(ace['default_tool_map']['7'])
    plans = material._openace_load_plans(2, 0)
    assert len(plans) == 1 and plans[0]['tool'] == 7
    assert 'ace0:1' in plans[0]['description'] and 'T7' not in plans[0]['description']
    ace['blocked_tools'] = {'7': 'blocked'}
    plans = material._openace_load_plans(2, 0)
    assert len(plans) == 1 and plans[0]['tool'] == 9
    assert plans[0]['source'] == plan['source']  # The source names the chosen slot.


def test_ace_fed_loaded_head_swaps_to_another_slot(print_material):
    material, objects = ace_swap_fixture(print_material, 'ace0:1')
    plans = {p['source']: p for p in material._openace_load_plans(2, 0)}
    other, same = plans['ace0:2'], plans['ace0:1']
    assert other['swap_from'] == 'ace0:1' and 'refusal' not in other
    assert other['description'].startswith('Unload ace0:1 and load ace0:2')
    assert same['refusal'] == 'Head 3 is already loaded from this slot.'
    current = material._standalone_filament()._current_plan
    assert current(2, 'load', 0, source='ace0:2')['source'] == 'ace0:2'
    with pytest.raises(ValueError, match='already loaded from this slot'):
        current(2, 'load', 0, source='ace0:1')


def test_hand_fed_or_unknown_loaded_head_must_be_unloaded_first(print_material):
    material, objects = ace_swap_fixture(print_material, None)
    with pytest.raises(ValueError, match='already has filament. Unload it first'):
        material._openace_load_plans(2, 0)


@pytest.mark.parametrize('action', ['load', 'unload'])
def test_paused_print_does_not_block_ace_service_on_a_head(print_material, action):
    # D4: during a pause, openACE decides whether it can load or unload a head.
    if action == 'load':
        material, objects, cmd, plan = ace_load_fixture(print_material)
    else:
        material, objects, cmd = ace_unload_fixture(print_material)
    material.printer.state = 'paused'
    objects['pause_resume'].values['is_paused'] = True
    if action == 'load':
        assert material._openace_load_plans(2, 0)[0]['source'] == 'ace0:1'
    else:
        assert material._filament_plan(2, 'unload', 0)['action'] == 'unload'
    objects['virtual_sdcard'].is_active = lambda: True
    with pytest.raises(ValueError, match='running or paused'):
        material._openace_idle_status(0, allow_paused=True)


@pytest.mark.parametrize('action', ['load', 'unload'])
@pytest.mark.parametrize('pending', [False, True])
def test_ace_slot_stop_and_reconciliation_preserve_owner_filament_state(print_material, action, pending):
    import copy
    from types import SimpleNamespace
    if action == 'load':
        material, objects, command, _ = ace_load_fixture(print_material)
    else:
        material, objects, command = ace_unload_fixture(print_material)
    owner = objects['openace']
    owner.values.setdefault('devices', {}).update(
        abort={'requested': False, 'scopes': []}, stop_pending={'ace0': {}} if pending else {})
    objects['extruder2'] = SimpleNamespace(get_status=lambda now: {'target': 0})
    aborts = []
    def abort(reason):
        aborts.append(reason)
        owner.values['operation'] = None
        return True
    owner.abort_operation = abort
    before = copy.deepcopy(owner.values['loaded'])
    original = objects['gcode'].run_script_from_command
    operation_command = 'OPENACE_SELECT TOOL=7' if action == 'load' else 'OPENACE_UNLOAD HEAD=h2'
    def run(script):
        original(script)
        if script == operation_command:
            owner.values['operation'] = 'select T7' if action == 'load' else 'unload h2'
            material._handle_filament_cancel(cancellation_request(material, id=command.args['ID']))
    objects['gcode'].run_script_from_command = run
    run_ace_filament_request(material, objects, command)
    assert len(aborts) == 1
    assert objects['gcode'].scripts == [operation_command, 'M400', 'SET_HEATER_TEMPERATURE HEATER=extruder2 TARGET=0']
    assert material.filament_operation['state'] == 'failed'
    if pending:
        owner.values['devices']['stop_pending'] = {}
        material.cmd_RECOVER_FILAMENT(FakeCommand(ID=command.args['ID'], HEAD='2', SESSION=material.session_id, GENERATION='0'))
        assert objects['gcode'].scripts[-2:] == ['M400', 'SET_HEATER_TEMPERATURE HEATER=extruder2 TARGET=0']
    assert material.filament_operation['stopped'] is True
    assert objects['gcode'].scripts.count(operation_command) == 1
    assert owner.values['loaded'] == before


def test_presence_follows_sensor_without_confirmation(filament_check):
    material, sensor, command = filament_check
    material._filament_checks['h2'] = {'state': 'empty'}
    assert material._sensor_filament_status(1)['h2']['state'] == 'loaded'
    sensor.detected = False
    assert material._sensor_filament_status(1)['h2']['state'] == 'empty'
    assert 'identity' not in material._sensor_filament_status(1)['h2']
    sensor.enabled = False  # runout handling is disabled, switch still reports
    sensor.detected = True
    assert material._sensor_filament_status(1)['h2']['state'] == 'loaded'
    sensor.detected = None
    assert material._sensor_filament_status(1)['h2']['state'] == 'unknown'


def test_sensor_presence_survives_print_state_without_saved_metadata(filament_check):
    material, sensor, command = filament_check
    import os
    os.unlink(material.profile_path)
    material.printer.state = 'printing'
    record = material._sensor_filament_status(1)['h2']
    assert record['state'] == 'loaded' and record['identity'] == {}


@pytest.mark.parametrize("fail", [False, True])
def test_local_openace_handfed_mount_uses_wm_provider(service_material, monkeypatch, fail):
    from types import SimpleNamespace

    material, objects, _ = service_material
    owner = objects["openace"] = SimpleNamespace(operation=None, job_active=False)
    material.filament_operation = {"id": "hand-fed"}
    original = {"kind": "outer"}
    material._head_command_context = original
    calls = []
    def mount(head, action, execution_id):
        assert material._head_command_context["owner"] is owner
        assert material._head_command_context["kind"] == "manual_filament"
        assert execution_id.startswith("manual-head-")
        calls.append((head, action))
        if fail:
            raise ValueError("internal coupling failure")
    monkeypatch.setattr(material, "_execute_physical_head_change", mount)
    if fail:
        with pytest.raises(ValueError, match="Could not mount Head 3"):
            material._take_head_for_manual_service(2)
    else:
        material._take_head_for_manual_service(2)
    assert calls == [("h2", "take")]
    assert material._head_command_context is original


def test_service_load_plans_cold_head_with_sensor_attachment(service_material):
    material, objects, state = service_material
    from types import SimpleNamespace
    objects['extruder2'] = SimpleNamespace(get_status=lambda now: {'temperature': 25, 'target': 0, 'can_extrude': False})
    plan = material._filament_plan(2, 'load', 1)
    assert plan['service']['attachment']['head'] == 'h2'
    assert plan['target'] == 250
    assert 'heat' in plan['description']
    assert state['toolhead']['extruder'] == 'extruder'  # selection is reconciled during preparation


@pytest.mark.parametrize('maximum', [250., 251., 254., 255.])
def test_filament_recipe_uses_configured_heater_limit_without_extra_margin(service_material, maximum):
    material, objects, state = service_material
    config = objects['configfile'].get_status(1)
    config['settings']['extruder2']['max_temp'] = maximum
    objects['configfile'].get_status = lambda now: config
    plan = material._filament_plan(2, 'load', 1)
    assert plan['target'] == 250
    assert material.filament_operation == {}  # Review dispatches nothing.


def test_filament_recipe_above_actual_heater_limit_reports_both_values(service_material):
    material, objects, state = service_material
    config = objects['configfile'].get_status(1)
    config['settings']['extruder2']['max_temp'] = 249.
    objects['configfile'].get_status = lambda now: config
    with pytest.raises(ValueError, match='Recipe requires 250 C; extruder2 maximum is 249 C'):
        material._filament_plan(2, 'load', 1)
    assert material.filament_operation == {}


@pytest.mark.parametrize('action', ['load', 'unload'])
def test_afc_owner_refuses_standalone_filament_plan_and_command(service_material, action):
    material, objects, state = service_material
    objects['AFC'] = object()
    with pytest.raises(ValueError, match='AFC owns'):
        material._filament_plan(2, action, 1)
    with pytest.raises(ValueError, match='AFC owns'):
        material.cmd_FILAMENT_SEQUENCE(FakeCommand(HEAD=2, ACTION=action, ID='afc-refusal', TOKEN='unused'))
    assert material.filament_operation['state'] == 'refused'


@pytest.mark.parametrize('mutation', ['calibration', 'active_setup'])
def test_service_refuses_invalid_travel_before_dispatch(service_material, mutation):
    material, objects, state = service_material
    if mutation == 'calibration':
        state['save_variables']['variables']['t2_offset'] = [999, 0, 0]
    else:
        state['save_variables']['variables']['is_nozzle_setting'] = 1
    with pytest.raises(ValueError): material._filament_plan(2, 'load', 1)
    assert material.filament_operation == {}


@pytest.mark.parametrize('fault', [-2, -3, -5])
def test_service_preview_does_not_treat_historical_failure_as_active_setup(service_material, fault):
    material, objects, state = service_material
    variables = state['save_variables']['variables']
    variables['fail_flag'] = fault
    plan = material._filament_plan(2, 'load', 1)
    assert plan['head'] == 'h2' and plan['action'] == 'load'
    assert variables['fail_flag'] == fault  # Read-only preview does not clear history.
    assert material.filament_operation == {}
    # A remembered fault is not a refusal; the live sensors decide.
    assert material._service_context(2, 1)['attachment']['state'] in ('attached', 'empty')


def test_service_same_head_reconciles_motor_without_toolchange(service_material):
    material, objects, state = service_material
    from types import SimpleNamespace
    scripts = []
    objects['gcode'] = SimpleNamespace(run_script_from_command=scripts.append)
    material._prepare_service(2, material._service_context(2, 1))
    script = '\n'.join(scripts)
    assert 'ACTIVATE_EXTRUDER EXTRUDER=extruder2' in script
    assert 'SAVE_VARIABLE VARIABLE=current_extruder VALUE=2' in script
    assert '_WMP_XY_TRAVEL X=-13' in script and '_WMP_XY_TRAVEL Y=80' in script
    assert 'LOCK' not in script and 'G28' not in script
    assert 'MOVE=1' not in script


def test_lane_metadata_has_afc_types_and_live_sensor_presence(filament_check):
    material, sensor, command = filament_check
    rows = material._lane_data(1)
    row = rows['wmplus_tool_2']
    assert row['lane'] == '2' and row['extruder_index'] == 2
    assert row['color'] == '#ab1234' and row['material'] == 'PETG'
    assert row['unit'] is None and row['slot'] is None and row['loaded'] is True
    sensor.detected = False
    assert material._lane_data(1)['wmplus_tool_2']['loaded'] is False
    material.printer.owner = object()
    assert material._lane_data(1) == {}


@pytest.mark.parametrize('extra', [{'nozzle_temp_min': 260, 'nozzle_temp_max': 220}, {'nozzle_temp': float('nan')}, {'bed_temp': 200}, {'nozzle_temp': True}])
def test_invalid_temperature_metadata_cannot_replace_settings(material, extra):
    identity = {'brand': 'Generic', 'material': 'PLA', 'color': '#abcdef', **extra}
    with pytest.raises(ValueError): material.cmd_SET_FILAMENT(profile_command(material, PROFILE=json.dumps(identity).encode().hex()))
    assert material._profiles()[0] == {}


def test_afc_metadata_commands_use_atomic_native_store(filament_check):
    from types import SimpleNamespace
    material, sensor, _ = filament_check
    original = material.printer.lookup_object
    gcode = SimpleNamespace(create_gcode_command=lambda command, line, args: FakeCommand(**args))
    material.printer.lookup_object = lambda name, default=None: gcode if name == 'gcode' else original(name, default)
    class Command(FakeCommand):
        def get(self, key, default=None): return self.args.get(key, default)
        def get_command(self): return self.args['command']
    for name, params in [('SET_COLOR', {'COLOR': '00FF00'}), ('SET_MATERIAL', {'MATERIAL': 'PLA'}), ('WMP_SET_BRAND', {'BRAND': 'SUNLU'}), ('AFC_SET_SPOOL_TEMP', {'EXTRUDER_TEMP': '220', 'MIN_TEMP': '200', 'MAX_TEMP': '230'})]:
        material.cmd_AFC_METADATA(Command(command=name, LANE='wmplus_tool_2', **params))
    profile = material._profiles()[0]['h2']
    assert profile == {'brand': 'SUNLU', 'material': 'PLA', 'color': '#00FF00', 'nozzle_temp': 220., 'nozzle_temp_min': 200., 'nozzle_temp_max': 230.}
    before = material._profiles()
    with pytest.raises(ValueError): material.cmd_AFC_METADATA(Command(command='SET_COLOR', LANE='wmplus_tool_2', COLOR='INVALID'))
    assert material._profiles() == before
    material.printer.owner = object()
    with pytest.raises(ValueError, match='owns'): material.cmd_AFC_METADATA(Command(command='SET_COLOR', LANE='wmplus_tool_2', COLOR='ffffff'))
    assert material._profiles() == before


@pytest.mark.parametrize('changed', [False, True, 'cancelled'])
@pytest.mark.parametrize('entry', ['reviewed', 'public'])
def test_service_returns_receipt_then_revalidates_under_gcode_lock(service_material, changed, entry):
    from types import SimpleNamespace
    from contextlib import contextmanager
    material, objects, state = service_material
    callbacks, executed = [], []
    locked = [False]
    @contextmanager
    def mutex():
        locked[0] = True
        try: yield
        finally: locked[0] = False
    objects['gcode'] = SimpleNamespace(get_mutex=mutex, create_gcode_command=lambda name, line, args: FakeCommand(**args))
    material.printer.get_reactor = lambda: SimpleNamespace(monotonic=lambda: 1., register_callback=callbacks.append)
    def execute(command, head, action, plan):
        assert locked[0]
        executed.append(head)
        material.filament_operation['state'] = 'complete'
    material._standalone_filament()._execute_filament = execute
    command = sequence_command(material) if entry == 'reviewed' else FakeCommand(HEAD='2', ACTION='load', ID='public-async')
    submit = material.cmd_FILAMENT_SEQUENCE if entry == 'reviewed' else material.cmd_FILAMENT_SERVICE
    submit(command)
    assert len(callbacks) == 1 and executed == []
    assert material.filament_operation['state'] == 'running'
    with pytest.raises(ValueError, match='already running'):
        submit(command)
    if changed == 'cancelled':
        material._command_generation = 1
        material._print_cancel = {'state': 'complete'}
    elif changed: state['toolhead']['homed_axes'] = ''
    callbacks[0](1.)
    # The queued press rebuilds the plan for the printer as it is now and runs it.
    assert executed == [2]
    assert material.filament_operation['state'] == 'complete'


@pytest.mark.parametrize('action', ['take', 'dock'])
def test_coordinated_paused_command_preserves_original_file_and_return_state(paused_coordinated_toolhead, action):
    import copy
    (material, objects, state, scripts, callbacks), adapter = paused_coordinated_toolhead
    stream = objects['virtual_sdcard'].current_file
    saved = copy.deepcopy(objects['gcode_move'].saved_states)
    attached = [True]
    material._attachment = lambda now: dict(state='attached' if attached[0] else 'empty', head='h2' if attached[0] else '')
    def dispatch(script):
        scripts.append(script)
        if script == 'PARK_CURRENT_TOOL':
            attached[0] = False
    objects['gcode'].run_script_from_command = dispatch
    material.cmd_TOOLHEAD_ACTION(toolhead_command(material, ACTION=action))
    assert scripts == []
    callbacks.pop()(1)
    assert material.toolhead_operation['state'] == 'complete', repr(material.toolhead_operation)
    assert objects['virtual_sdcard'].current_file is stream
    assert objects['virtual_sdcard'].file_position == 120
    assert objects['gcode_move'].saved_states == saved
    assert not any(script.startswith(('G28', 'RESUME', 'M24')) for script in scripts)
    assert [call[0] for call in adapter.calls] == ['plan', 'execute']


@pytest.mark.parametrize('change', ['file', 'frame', 'return', 'replacement', 'offset', 'recipe'])
def test_coordinated_paused_command_revalidates_before_callback(paused_coordinated_toolhead, change):
    (material, objects, state, scripts, callbacks), adapter = paused_coordinated_toolhead
    material.cmd_TOOLHEAD_ACTION(toolhead_command(material))
    if change == 'file': objects['virtual_sdcard'].current_file.close()
    elif change == 'frame': state['toolhead']['homed_axes'] = 'xy'
    elif change == 'replacement':
        import io
        objects['virtual_sdcard'].current_file = io.StringIO('G1 X20')
    elif change == 'offset': objects['virtual_sdcard'].file_position += 1
    elif change == 'recipe': objects['gcode_macro RESUME'].get_status(1)['resume_bed'] += 1
    else: objects['gcode_move'].saved_states.pop('PAUSE_STATE')
    callbacks.pop()(1)
    assert material.toolhead_operation['state'] != 'complete'
    assert scripts == [] and adapter.calls == []


def test_coordinated_paused_wait_cannot_rebind_replaced_print(paused_coordinated_toolhead):
    import io
    (material, objects, state, scripts, callbacks), adapter = paused_coordinated_toolhead
    run = adapter.run_head
    def delayed(prepared):
        objects['virtual_sdcard'].current_file = io.StringIO('G1 X20')
        return run(prepared)
    adapter.run_head = delayed
    material.cmd_TOOLHEAD_ACTION(toolhead_command(material))
    callbacks.pop()(1)
    assert material.toolhead_operation['state'] != 'complete'
    assert scripts == []
    physical = material.toolhead_operation['physical_result']
    assert physical['dispatch'] == 'not_submitted'
    assert 'Paused print context changed' in physical['reason']


@pytest.mark.parametrize('lost_reply', [False, True])
def test_coordinated_take_uses_public_service_once(coordinated_toolhead, lost_reply):
    (material, objects, state, scripts, callbacks), adapter = coordinated_toolhead
    adapter.lost_reply = lost_reply
    material.cmd_TOOLHEAD_ACTION(toolhead_command(material))
    callbacks.pop()(1)
    assert material.toolhead_operation['state'] == 'complete', material.toolhead_operation['message']
    assert material.toolhead_operation['coordinated'] is True
    assert scripts.count('_CHANGE_TOOL T=2') == 1
    assert [call[0] for call in adapter.calls] == ['plan', 'execute'] + (['lookup'] if lost_reply else [])


@pytest.mark.parametrize('when', ['queued', 'planning', 'physical'])
def test_coordinated_head_stop_does_not_repeat_motion(coordinated_toolhead, when):
    (material, objects, state, scripts, callbacks), adapter = coordinated_toolhead
    request = CancelWebRequest(session=material.session_id, id='take-1', head='h2')
    if when == 'planning':
        plan = adapter.prepare_head
        def planning(*args):
            result = plan(*args)
            material._handle_toolhead_cancel(request)
            return result
        adapter.prepare_head = planning
    elif when == 'physical':
        def run(script):
            scripts.append(script)
            if script == '_CHANGE_TOOL T=2':
                material._handle_toolhead_cancel(request)
                assert request.response['state'] == 'accepted'
                assert material.toolhead_operation['state'] == 'running'
                material._handle_toolhead_cancel(request)  # Duplicate Stop is harmless.
        objects['gcode'].run_script_from_command = run
    material.cmd_TOOLHEAD_ACTION(toolhead_command(material))
    if when == 'queued': material._handle_toolhead_cancel(request)
    callbacks.pop()(1)
    assert request.response['id'] == 'take-1'
    assert material.toolhead_operation['state'] == ('failed' if when == 'physical' else 'refused')
    assert scripts.count('_CHANGE_TOOL T=2') == (1 if when == 'physical' else 0)
    assert len([call for call in adapter.calls if call[0] == 'cancel']) == (1 if when == 'physical' else 0)
    if when == 'physical':
        assert material.toolhead_operation['service_result']['motion_settled'] is True
        assert material.toolhead_operation['service_result']['attachment']['head'] == 'h2'


def test_coordinated_head_stop_before_provider_dispatch_blocks_motion(coordinated_toolhead):
    (material, objects, state, scripts, callbacks), adapter = coordinated_toolhead
    execute = adapter.run_head
    def wait_then_execute(prepared):
        material._handle_toolhead_cancel(CancelWebRequest(session=material.session_id, id='take-1', head='h2'))
        return execute(prepared)
    adapter.run_head = wait_then_execute
    material.cmd_TOOLHEAD_ACTION(toolhead_command(material))
    callbacks.pop()(1)
    assert scripts == [] and material.toolhead_operation['state'] == 'unknown'
    assert material.toolhead_operation['physical_result']['dispatch'] == 'not_submitted'


def test_coordinated_head_stop_retry_after_unconfirmed_delivery(coordinated_toolhead):
    (material, objects, state, scripts, callbacks), adapter = coordinated_toolhead
    attempts = []
    def stop(*args):
        attempts.append(args)
        if len(attempts) == 1: raise OSError('lost cancellation reply')
        adapter.stopped = True
        return dict(state='accepted')
    adapter.stop = stop
    def run(script):
        scripts.append(script)
        if script == '_CHANGE_TOOL T=2':
            request = CancelWebRequest(scope='current')
            material._handle_toolhead_cancel(request)
            assert material.toolhead_operation['cancel_requested'] is True
            assert material.toolhead_operation['cancel_dispatched'] is False
            material._handle_toolhead_cancel(request)
            material._handle_toolhead_cancel(request)
    objects['gcode'].run_script_from_command = run
    material.cmd_TOOLHEAD_ACTION(toolhead_command(material))
    callbacks.pop()(1)
    assert len(attempts) == 2 and material.toolhead_operation['state'] == 'failed'
    assert scripts.count('_CHANGE_TOOL T=2') == 1


def test_coordinated_head_stop_survives_intent_write_failure(coordinated_toolhead, monkeypatch):
    (material, objects, state, scripts, callbacks), adapter = coordinated_toolhead
    def run(script):
        scripts.append(script)
        if script == '_CHANGE_TOOL T=2':
            with monkeypatch.context() as patch:
                def fail(): raise OSError('disk unavailable')
                patch.setattr(material._toolheads(), '_persist_toolhead_operation', fail)
                material._handle_toolhead_cancel(CancelWebRequest(session=material.session_id, id='take-1', head='h2'))
    objects['gcode'].run_script_from_command = run
    material.cmd_TOOLHEAD_ACTION(toolhead_command(material))
    callbacks.pop()(1)
    assert adapter.stopped and material.toolhead_operation['state'] == 'failed'


@pytest.mark.parametrize('outcome', ['complete', 'interrupted', 'missing'])
def test_coordinated_head_task_outliving_command_is_observed_without_replay(coordinated_toolhead, outcome):
    (material, objects, state, scripts, callbacks), adapter = coordinated_toolhead
    def run(prepared):
        adapter.calls.append(('execute',))
        adapter.result = dict(state='running', reason='Waiting for cleanup')
        return adapter.result
    adapter.run_head = run
    material.cmd_TOOLHEAD_ACTION(toolhead_command(material))
    callbacks.pop()(1)
    assert material.toolhead_operation['state'] == 'running'
    if outcome == 'missing': adapter.missing_lookup = True
    else: adapter.result = dict(state=outcome, reason='Settled', motion_settled=True, assist_cleanup='confirmed')
    material._observe_toolhead_service()
    assert material.toolhead_operation['state'] == dict(complete='complete', interrupted='failed', missing='unknown')[outcome]
    material._observe_toolhead_service()
    assert [call[0] for call in adapter.calls] == ['plan', 'execute', 'lookup']
    assert scripts == []


def test_toolhead_take_uses_physical_macro_and_waits_for_callback(toolhead_material):
    material, objects, state, scripts, callbacks = toolhead_material
    material.cmd_TOOLHEAD_ACTION(toolhead_command(material))
    assert scripts == [] and material.toolhead_operation['state'] == 'running'
    assert material.toolhead_operation['phase'] == 'checking'
    assert [s['phase'] for s in material.toolhead_operation['steps']] == ['checking', 'moving', 'verifying']
    callbacks.pop()(1)
    assert '_CHANGE_TOOL T=2' in scripts, material.toolhead_operation.get('message')
    assert not any(s in ('T0', 'T1', 'T2', 'T3') for s in scripts)
    assert scripts[0] == 'SAVE_VARIABLE VARIABLE=current_extruder VALUE=2'
    assert material.toolhead_operation['state'] == 'complete'
    assert material.toolhead_operation['phase'] == 'verifying'


def test_toolhead_dock_requires_observed_empty_completion(toolhead_material):
    material, objects, state, scripts, callbacks = toolhead_material
    material.cmd_TOOLHEAD_ACTION(toolhead_command(material, ACTION='dock'))
    callbacks.pop()(1)
    assert 'PARK_CURRENT_TOOL' in scripts
    assert material.toolhead_operation['state'] == 'unknown'
    # The stopped attempt remains visible, but a new user action rechecks the
    # current attachment instead of requiring a secret history reset.
    material.cmd_TOOLHEAD_ACTION(toolhead_command(material, ID='another'))
    callbacks.pop()(1)
    assert material.toolhead_operation['state'] == 'complete'


@pytest.mark.parametrize('change', ['owner', 'busy', 'wrong_dock', 'filament'])
def test_toolhead_refuses_invalid_requests_before_motion(toolhead_material, change):
    material, objects, state, scripts, callbacks = toolhead_material
    args = {}
    if change == 'owner': objects['openace'] = object()
    if change == 'busy': material.printer.state = 'printing'
    if change == 'sensor': args['ATTACHED'] = 'h1'
    if change == 'session': args['SESSION'] = 'stale'
    if change == 'wrong_dock': args.update(ACTION='dock', HEAD='1')
    if change == 'filament': material.filament_operation = {'state': 'running'}
    with pytest.raises(ValueError): material.cmd_TOOLHEAD_ACTION(toolhead_command(material, **args))
    assert not scripts and not callbacks
    assert material.toolhead_operation['state'] == 'refused'
    assert material.toolhead_operation['id'] == 'take-1'
    assert material.toolhead_operation['session'] == material.session_id


@pytest.mark.parametrize('enqueue_first', [False, True])
def test_toolhead_scheduler_error_retires_receipt_and_callback(toolhead_material, enqueue_first):
    material, objects, state, scripts, callbacks = toolhead_material
    def reject(callback):
        if enqueue_first:
            callbacks.append(callback)
        raise RuntimeError('scheduler failed')
    material.printer.register_callback = reject
    with pytest.raises(RuntimeError, match='scheduler failed'):
        material.cmd_TOOLHEAD_ACTION(toolhead_command(material))
    assert material.toolhead_operation['state'] == 'refused'
    for callback in callbacks:
        callback(1.)
    assert scripts == []


def test_toolhead_revalidates_before_macro_dispatch(toolhead_material):
    material, objects, state, scripts, callbacks = toolhead_material
    material.cmd_TOOLHEAD_ACTION(toolhead_command(material))
    material.printer.state = 'printing'
    callbacks.pop()(1)
    assert not scripts
    assert material.toolhead_operation['state'] == 'refused'


@pytest.mark.parametrize('owner', ['openace', 'AFC'])
@pytest.mark.parametrize('when', ['admission', 'dispatch'])
@pytest.mark.parametrize('action', ['take', 'dock'])
def test_toolhead_owner_blocks_standalone_dispatch(toolhead_material, owner, when, action):
    material, objects, state, scripts, callbacks = toolhead_material
    command = toolhead_command(material, ACTION=action)
    if when == 'dispatch':
        material.cmd_TOOLHEAD_ACTION(command)
    objects[owner] = object()
    if when == 'admission':
        with pytest.raises(ValueError, match='owns toolhead|manager owns|head service is unavailable'):
            material.cmd_TOOLHEAD_ACTION(command)
        assert not callbacks
    else:
        callbacks.pop()(1)
        assert material.toolhead_operation['state'] == 'refused'
    assert not scripts


@pytest.mark.parametrize('job', ['standby', 'printing', 'paused'])
def test_profile_import_commands_return_before_result_and_require_review(material, tmp_path, monkeypatch, job):
    from types import SimpleNamespace
    from wmp_orca_profiles import UsbProfileImport
    root = tmp_path / 'usb'; root.mkdir()
    (root / 'pla.json').write_text(json.dumps({'type':'filament', 'name':'PLA example',
        'filament_vendor':['Example'], 'filament_type':['PLA'], 'nozzle_temperature':['220']}))
    material._profile_importer = UsbProfileImport(root, tmp_path / 'catalogue.json')
    material._profile_import_busy = False
    material.profile_import = {'state':'idle'}
    workers, callbacks = [], []
    monkeypatch.setattr('wm_material.threading.Thread', lambda target, **kw: SimpleNamespace(start=lambda:workers.append(target)))
    material.printer.register_async_callback = callbacks.append
    material.printer.state = job
    material.cmd_PROFILE_IMPORT(FakeCommand(ACTION='scan', ID='scan1'))
    assert material.profile_import['state'] == 'busy' and not (tmp_path / 'catalogue.json').exists()
    with pytest.raises(ValueError, match='busy'): material.cmd_PROFILE_IMPORT(FakeCommand(ACTION='scan', ID='scan2'))
    workers.pop()(); assert material._profile_import_busy
    callbacks.pop()(1); entry = material.profile_import['files'][0]['id']
    material.cmd_PROFILE_IMPORT(FakeCommand(ACTION='review', ID='review1', FILE=entry))
    workers.pop()(); callbacks.pop()(1)
    token = material.profile_import['token']
    assert material.profile_import['id'] == 'review1' and not (tmp_path / 'catalogue.json').exists()
    if job != 'standby':
        with pytest.raises(ValueError, match='idle'):
            material.cmd_PROFILE_IMPORT(FakeCommand(ACTION='save', ID='busy-save', TOKEN=token))
        assert not (tmp_path / 'catalogue.json').exists()
    material.printer.state = 'standby'
    material._status_catalogue_snapshot = ({}, 'old-revision')
    material.cmd_PROFILE_IMPORT(FakeCommand(ACTION='save', ID='save1', TOKEN=token))
    workers.pop()(); callbacks.pop()(1)
    assert material.profile_import['state'] == 'saved' and (tmp_path / 'catalogue.json').exists()
    assert material._status_catalogue_snapshot is None
    material.printer.owner = object()
    with pytest.raises(ValueError, match='standalone'): material.cmd_PROFILE_IMPORT(FakeCommand(ACTION='scan', ID='other'))


@pytest.mark.parametrize('enqueue_first', [False, True])
def test_filament_scheduler_failure_cannot_run_later(service_material, enqueue_first):
    material, objects, state = service_material
    callbacks, executed = [], []
    def reject(callback):
        if enqueue_first:
            callbacks.append(callback)
        raise RuntimeError('scheduler failed')
    material.printer.register_callback = reject
    material._standalone_filament()._execute_filament = lambda *args: executed.append(args)
    with pytest.raises(RuntimeError, match='scheduler failed'):
        material.cmd_FILAMENT_SEQUENCE(sequence_command(material))
    assert material.filament_operation['state'] == 'refused'
    for callback in callbacks:
        callback(1.)
    assert not executed


def test_profile_worker_start_failure_clears_busy(material, monkeypatch):
    material._profile_import_busy = False
    def reject(**kwargs):
        raise RuntimeError('thread unavailable')
    monkeypatch.setattr('wm_material.threading.Thread', reject)
    with pytest.raises(RuntimeError, match='thread unavailable'):
        material.cmd_PROFILE_IMPORT(FakeCommand(ACTION='scan', ID='scan1'))
    assert not material._profile_import_busy
    assert material.profile_import['state'] == 'error'


@pytest.mark.parametrize('enqueue_first', [False, True])
def test_profile_completion_survives_failed_reactor_wakeup(material, monkeypatch, enqueue_first):
    from types import SimpleNamespace
    material._profile_import_busy = False
    material._profile_importer = SimpleNamespace(scan=lambda: {'state': 'scanned', 'files': []})
    workers, callbacks = [], []
    monkeypatch.setattr('wm_material.threading.Thread', lambda target, **kw:
                        SimpleNamespace(start=lambda: workers.append(target)))
    def reject(callback):
        if enqueue_first:
            callbacks.append(callback)
        raise RuntimeError('wakeup failed')
    material.printer.register_async_callback = reject
    material.cmd_PROFILE_IMPORT(FakeCommand(ACTION='scan', ID='scan1'))
    workers.pop()()
    assert material._profile_import_busy
    material._drain_async_completions(1.)
    assert not material._profile_import_busy
    assert material.profile_import == {'state': 'scanned', 'files': [], 'id': 'scan1'}
    # A delayed callback cannot replay an old result over the next request.
    material.profile_import = {'state': 'busy', 'id': 'scan2'}
    for callback in callbacks:
        callback(2.)
    assert material.profile_import == {'state': 'busy', 'id': 'scan2'}


def test_afc_thread_start_failure_releases_only_publisher_busy(material, monkeypatch):
    material._afc_stopped = material._afc_busy = False
    material._afc_last = None
    material._material_owners()._lane_data = lambda now: {'head': {}}
    def reject(**kwargs):
        raise RuntimeError('thread unavailable')
    monkeypatch.setattr('wm_material.threading.Thread', reject)
    assert material._afc_tick(1.) == 3.
    assert not material._afc_busy
    assert 'thread unavailable' in material._afc_error


def test_afc_completion_is_drained_by_timer_after_lost_wakeup(material, monkeypatch):
    material.printer.NEVER = float('inf')
    material._afc_stopped = False
    material._afc_busy = True
    material._afc_last = None
    def fail(*args, **kwargs):
        raise RuntimeError('publisher unavailable')
    monkeypatch.setattr('wm_material.urllib.request.urlopen', fail)
    material.printer.register_async_callback = fail
    material._afc_publish({})
    assert material._afc_busy  # Worker does not mutate reactor-owned flags.
    material._afc_stopped = True  # Drain completion without starting another publish.
    material._afc_tick(1.)
    assert not material._afc_busy and 'publisher unavailable' in material._afc_error
