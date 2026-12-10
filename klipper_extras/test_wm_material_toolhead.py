"""WMMaterial tests: fault service, ordinary paused toolhead, progress, filament and toolhead cancel, withdrawal and resume checks.
Fixtures and fakes come from test_wm_material.py."""
import json
from pathlib import Path
import pytest
from test_wm_material import *  # noqa: F401,F403


def test_fault_service_origin_is_real_attachment_without_fake_pause_states(fault_service_material):
    material, objects, state = fault_service_material
    before = json.loads(json.dumps(material._toolchange_pause['context']))
    plan = material._filament_plan(2, 'load', 1)
    assert plan['pause_origin']['head'] == 'h2'
    assert plan['service']['restore_offset'] == [0.2, -0.1, 0.05]
    assert material._pause_origin['kind'] == 'toolchange'
    assert 'states' not in material._pause_origin
    assert objects['gcode_move'].saved_states == {}
    assert material._toolchange_pause['context'] == before
    assert objects['gcode'].scripts == []
    assert material._paused_filament_status(1)['available']


# mapping: Load/Unload acts on the head as it is now, not a saved mapping (105d779).
@pytest.mark.parametrize('change', ['empty', 'unknown', 'motor', 'file', 'cursor', 'moving', 'running', 'unhomed'])
def test_fault_service_current_binding_refuses_concrete_invalid_state(fault_service_material, change):
    import io
    material, objects, state = fault_service_material
    if change in ('empty', 'unknown'):
        material._material_status()._attachment = lambda now: {'state': change, 'head': ''}
    elif change == 'motor': objects['toolhead'].get_status(1)['extruder'] = 'extruder'
    elif change == 'file': objects['virtual_sdcard'].current_file = io.StringIO('different')
    elif change == 'cursor': objects['virtual_sdcard'].file_position += 1
    elif change == 'mapping': state['variables']['box_modify_t0'] = 3
    elif change == 'moving': state['active'] = True
    elif change == 'running': state['job'] = 'printing'
    elif change == 'unhomed': objects['toolhead'].get_status(1)['homed_axes'] = 'xy'
    with pytest.raises(ValueError): material._filament_plan(2, 'load', 1)
    assert objects['gcode'].scripts == []


@pytest.mark.parametrize('history', ['unknown', 'failed', 'refused', 'complete'])
def test_fault_service_history_does_not_disable_new_load(fault_service_material, history):
    material, objects, state = fault_service_material
    material.filament_operation = {'state': history}
    material.toolhead_operation = {'state': history}
    assert material._filament_plan(2, 'load', 1)['head'] == 'h2'
    available, reason = material._toolchange_repair()._fault_manual_toolhead(1)
    assert available and not reason


def test_fault_take_dock_exception_is_not_general_paused_permission(fault_service_material):
    material, objects, state = fault_service_material
    objects['gcode_macro _CHANGE_TOOL'] = objects['gcode_macro PARK_CURRENT_TOOL'] = object()
    assert material._toolheads()._toolhead_context(2, 'dock', 1, fresh=True)['head'] == 'h2'
    assert material._toolheads()._toolhead_context(3, 'take', 1, fresh=True)['head'] == 'h2'
    saved_origin = dict(material._toolchange_pause['context'])
    assert material._toolchange_pause['context'] == saved_origin
    material._toolchange_pause = None
    with pytest.raises(ValueError, match='paused|idle|print'):
        material._toolheads()._toolhead_context(3, 'take', 1, fresh=True)


def test_fault_load_actual_completion_keeps_print_origin_and_marks_required(fault_service_material, monkeypatch):
    from types import SimpleNamespace
    material, objects, state = fault_service_material
    sensor = objects['filament_switch_sensor filament2'].get_status(1)
    sensor['filament_detected'] = False
    material._set_filament_loaded('h2', False)
    plan = material._filament_plan(2, 'load', 1)
    record = material._toolchange_pause
    original = dict(record['context'])
    material.filament_operation = {'id': 'paused-service', 'session': material.session_id, 'action': plan['action'], 'state': 'running', 'head': 'h2', 'pause_origin': plan['pause_origin']}
    heater = {'temperature': 250, 'target': 0, 'can_extrude': True}
    objects['extruder2'] = SimpleNamespace(get_status=lambda now: dict(heater))
    calls = []
    def run(script):
        calls.append(script)
        if 'TARGET=' in script:
            heater['target'] = heater['temperature'] = float(script.split('TARGET=')[1])
    objects['gcode'] = SimpleNamespace(run_script_from_command=run)
    sensor['filament_detected'] = True
    monkeypatch.setattr('wm_material.run_standalone_extrusion_sequence', lambda printer, script: None)
    material._standalone_filament()._execute_filament(FakeCommand(), 2, 'load', plan)
    assert material.filament_operation['state'] == 'complete'
    assert record['service_required'] == {'h2'} and record['context'] == original
    assert objects['gcode_move'].saved_states == {}
    material._toolchange_repair()._check_fault_service_complete(record, 1)
    # Exercise the real unload/load execution entrypoints in the same fault
    # pause. A successful unload is not permission to resume without material.
    unload = material._filament_plan(2, 'unload', 1)
    material.filament_operation = {'id': 'paused-service', 'session': material.session_id, 'action': unload['action'], 'state': 'running', 'head': 'h2', 'pause_origin': unload['pause_origin']}
    def pulled_out(waketime):
        sensor['filament_detected'] = False  # pulled out at "Pull the filament out"
        return waketime
    material.printer.pause = pulled_out
    material._standalone_filament()._execute_filament(FakeCommand(), 2, 'unload', unload)
    assert sensor['filament_detected'] is False
    with pytest.raises(ValueError, match='Load or check filament in Head 3'):
        material._toolchange_repair()._check_fault_service_complete(record, 1)
    sensor['filament_detected'] = True  # new filament presented at the gears
    reload = material._filament_plan(2, 'load', 1)
    material.filament_operation = {'id': 'paused-service', 'session': material.session_id, 'action': reload['action'], 'state': 'running', 'head': 'h2', 'pause_origin': reload['pause_origin']}
    material._standalone_filament()._execute_filament(FakeCommand(), 2, 'load', reload)
    material._toolchange_repair()._check_fault_service_complete(record, 1)
    assert record['context'] == original and record['logical_e'] == 42.
    assert objects['gcode_move'].saved_states == {}


def test_ordinary_paused_dock_take_preserves_origin_and_offset(ordinary_pause_toolhead):
    import copy
    material, objects, state, physical, offset, callbacks, scripts = ordinary_pause_toolhead
    original = copy.deepcopy(objects['gcode_move'].saved_states)
    origin = material._pause_origin
    assert material._ordinary_paused_toolhead_status(1)['actions']==['dock']
    material.cmd_TOOLHEAD_ACTION(toolhead_command(material, ACTION='dock', ID='paused-dock'))
    assert scripts==[]
    callbacks.pop()(1)
    assert material.toolhead_operation['state']=='complete'
    assert material._ordinary_paused_toolhead_status(1)['actions']==['take']
    with pytest.raises(ValueError, match='Check that a print head is mounted'):
        material.cmd_CHECK_RESUME(FakeCommand())
    material.cmd_TOOLHEAD_ACTION(toolhead_command(material, ATTACHED='none', ID='paused-take'))
    callbacks.pop()(1)
    assert material.toolhead_operation['state']=='complete'
    assert offset==[.2,-.1,.05]
    assert scripts.count('PARK_CURRENT_TOOL')==1 and scripts.count('_CHANGE_TOOL T=2')==1
    assert objects['gcode_move'].saved_states==original
    assert material._pause_origin is origin
    assert not origin.get('serviced',False)
    material.cmd_CHECK_RESUME(FakeCommand())


# cursor: Mount/Dock reads the sensors under the G-code lock, not a press-time snapshot (8706716).
@pytest.mark.parametrize('change', ['head','active','homing','reference','service','session'])
def test_ordinary_paused_toolhead_revalidates_before_motion(ordinary_pause_toolhead, change):
    material, objects, state, physical, offset, callbacks, scripts = ordinary_pause_toolhead
    material.cmd_TOOLHEAD_ACTION(toolhead_command(material, ACTION='dock', ID='paused-dock'))
    if change=='head':physical['head']='h3'
    elif change=='cursor':objects['virtual_sdcard'].file_position+=1
    elif change=='active':state['active']=True
    elif change=='homing':objects['toolhead'].get_status(1)['homed_axes']='xy'
    elif change=='reference':objects['wmp_recovery'].get_status(1)['z_reference_valid']=False
    elif change=='service':material.filament_operation={'state':'running','session':material.session_id}
    elif change=='session':material.session_id='new'
    elif change=='new_origin':material._pause_origin=dict(material._pause_origin)
    callbacks.pop()(1)
    assert material.toolhead_operation['state']=='refused'
    assert scripts==[]


def test_ordinary_paused_toolhead_wrong_head_and_failed_pickup_retry(ordinary_pause_toolhead):
    material, objects, state, physical, offset, callbacks, scripts = ordinary_pause_toolhead
    physical.update(state='empty',head='')
    with pytest.raises(ValueError):
        material.cmd_TOOLHEAD_ACTION(toolhead_command(material, HEAD='3',ATTACHED='none',ID='wrong'))
    realrun=objects['gcode'].run_script_from_command
    def failed(line):
        if line=='_CHANGE_TOOL T=2':raise ValueError('pickup failed before attachment')
        realrun(line)
    objects['gcode'].run_script_from_command=failed
    material.cmd_TOOLHEAD_ACTION(toolhead_command(material,ATTACHED='none',ID='failed'))
    callbacks.pop()(1)
    assert material.toolhead_operation['state']=='unknown'
    assert material._ordinary_paused_toolhead_status(1)['actions']==['take']
    objects['gcode'].run_script_from_command=realrun
    material.cmd_TOOLHEAD_ACTION(toolhead_command(material,ATTACHED='none',ID='retry'))
    callbacks.pop()(1)
    assert material.toolhead_operation['state']=='complete'
    assert offset==[.2,-.1,.05]


def test_toolhead_switch_reports_old_head_docking_before_mount(toolhead_material):
    material, objects, state, scripts, callbacks = toolhead_material
    material.cmd_TOOLHEAD_ACTION(toolhead_command(material, HEAD='3'))
    assert [step['label'] for step in material.toolhead_operation['steps']] == [
        'Check head attachment', 'Dock Head 3', 'Mount Head 4', 'Verify attachment sensors']
    phases = []
    def run(script):
        scripts.append(script)
        if script == '_CHANGE_TOOL T=3':
            phases.append(material.toolhead_operation['phase'])
            material.cmd_TOOLHEAD_PROGRESS(FakeCommand(T='3', PHASE='docking'))
            phases.append(material.toolhead_operation['phase'])
            assert material.toolhead_operation['message'] == 'Docking Head 3...'
            material.cmd_TOOLHEAD_PROGRESS(FakeCommand(T='3', PHASE='moving'))
            phases.append(material.toolhead_operation['phase'])
            assert material.toolhead_operation['message'] == 'Mounting Head 4...'
            material._material_status()._attachment = lambda now: {'state': 'attached', 'head': 'h3'}
    objects['gcode'].run_script_from_command = run
    callbacks.pop()(1)
    assert phases == ['docking', 'docking', 'moving']
    assert material.toolhead_operation['state'] == 'complete'


@pytest.mark.parametrize('attachment', [{'state': 'empty', 'head': ''}, {'state': 'attached', 'head': 'h2'}])
def test_toolhead_take_without_switch_omits_docking_step(toolhead_material, attachment):
    material, objects, state, scripts, callbacks = toolhead_material
    material._material_status()._attachment = lambda now: attachment
    material.cmd_TOOLHEAD_ACTION(toolhead_command(material, ATTACHED=attachment['head'] or 'none'))
    assert [step['phase'] for step in material.toolhead_operation['steps']] == ['checking', 'moving', 'verifying']


@pytest.mark.parametrize('updates', [{'T': '1', 'PHASE': 'moving'}, {'T': '3', 'PHASE': 'invalid'}])
def test_toolhead_progress_notification_cannot_change_other_operation(toolhead_material, updates):
    material, objects, state, scripts, callbacks = toolhead_material
    material.cmd_TOOLHEAD_ACTION(toolhead_command(material, HEAD='3'))
    before = dict(material.toolhead_operation)
    material.cmd_TOOLHEAD_PROGRESS(FakeCommand(**updates))
    assert material.toolhead_operation == before and scripts == []
    material.toolhead_operation['state'] = 'complete'
    before = dict(material.toolhead_operation)
    material.cmd_TOOLHEAD_PROGRESS(FakeCommand(T='3', PHASE='moving'))
    assert material.toolhead_operation == before and scripts == []


def test_nozzle_save_applies_live_only_after_persistence(material, tmp_path):
    from types import SimpleNamespace
    from wmp_nozzles import NozzleSettings
    import math
    cfg, ini = tmp_path/'printer.cfg', tmp_path/'tmt1.ini'
    cfg.write_text('[extruder2]\nnozzle_diameter: 0.4\n')
    ini.write_text('[nozzle]\ntype2=0\n')
    material._nozzles = NozzleSettings(cfg, ini)
    extruder = SimpleNamespace(nozzle_diameter=.4, filament_area=math.pi*.875**2,
        max_extrude_ratio=5000., max_e_velocity=200., max_e_accel=10000.)
    settings = {'extruder2': {'nozzle_diameter': .4}}
    explicit = {'extruder2': dict.fromkeys(('max_extrude_cross_section',
        'max_extrude_only_velocity', 'max_extrude_only_accel'), 'configured')}
    flushes = []
    def flush():
        assert '0.6' in cfg.read_text()  # File commit precedes runtime application.
        flushes.append(1)
    original = material.printer.lookup_object
    objects = {'extruder2': extruder,
        'toolhead': SimpleNamespace(flush_step_generation=flush),
        'configfile': SimpleNamespace(get_status=lambda now: {'settings':settings, 'config':explicit})}
    material.printer.lookup_object = lambda name, default=None: objects.get(name, original(name, default))
    state = material._nozzle_status(1)
    cmd = FakeCommand(HEAD=2, DIAMETER='0.6', MATERIAL=1,
        EXPECT=state['nozzle_revision'], SESSION='test-session', ID='live-nozzle')
    material.cmd_SET_NOZZLE(cmd)
    current = material._nozzle_status(1)['nozzles']['h2']
    assert current['active_diameter'] == .6 and not current['restart_required']
    assert current['live_update_supported'] and not current['apply_pending'] and not current['apply_error']
    assert (extruder.max_extrude_ratio, extruder.max_e_velocity, extruder.max_e_accel) == (5000.,200.,10000.)
    assert settings['extruder2']['nozzle_diameter'] == .4 and flushes == [1]
    # A save with an old EXPECT applies the value the person entered.
    cmd.args['DIAMETER'] = '0.8'
    material.cmd_SET_NOZZLE(cmd)
    assert 'nozzle_diameter: 0.8' in cfg.read_text()


@pytest.mark.parametrize('attachment,needs_home,expected', [
    ({'state':'attached','head':'h2'},False,['Position Head 3']),
    ({'state':'attached','head':'h0'},True,['Home X/Y','Dock Head 1','Mount Head 3','Position Head 3']),
    ({'state':'empty','head':''},False,['Mount Head 3','Position Head 3']),
])
def test_filament_progress_lists_existing_service_moves(attachment, needs_home, expected):
    from wmp_filament_planning import service_progress_steps
    steps = service_progress_steps(2, {'attachment':attachment, 'needs_home':needs_home})
    assert [label for _,label in steps] == expected


def test_progress_details_do_not_require_extra_motion_context():
    from wmp_filament_planning import service_progress_steps
    assert service_progress_steps(2,{}) == [('preparing','Position Head 3')]


@pytest.mark.parametrize('axes,z_valid,action,homing', [('xy',False,'take',True),('',False,'dock',True),('xyz',True,'take',False)])
def test_toolhead_progress_reports_stock_homing_only_when_needed(toolhead_material,axes,z_valid,action,homing):
    material,objects,state,scripts,callbacks=toolhead_material
    state['toolhead']['homed_axes']=axes
    state['wmp_recovery']['z_reference_valid']=z_valid
    material.cmd_TOOLHEAD_ACTION(toolhead_command(material,ACTION=action))
    assert ('homing' in [step['phase'] for step in material.toolhead_operation['steps']]) is homing
    if homing:
        material.cmd_TOOLHEAD_PROGRESS(FakeCommand(T='2',PHASE='homing'))
        assert material.toolhead_operation['phase']=='homing'
        assert material.toolhead_operation['message']=='Homing axes...'
    assert scripts == []


def test_toolhead_dispatch_does_not_claim_mount_before_required_homing(toolhead_material):
    material, objects, state, scripts, callbacks = toolhead_material
    state['toolhead']['homed_axes'] = ''
    state['wmp_recovery']['z_reference_valid'] = False
    observed = []
    original = objects['gcode'].run_script_from_command
    def run(command):
        if command.startswith('_CHANGE_TOOL '):
            observed.append(material.toolhead_operation['phase'])
        return original(command)
    objects['gcode'].run_script_from_command = run
    material.cmd_TOOLHEAD_ACTION(toolhead_command(material, ACTION='take'))
    callbacks.pop()(1)
    assert observed == ['homing']


def test_service_shared_pickup_checks_result_without_print_finalization(service_material):
    from types import SimpleNamespace
    material, objects, state = service_material
    material._material_status()._attachment = lambda now: {'state': 'empty', 'head': ''}
    calls = []
    objects['gcode'] = SimpleNamespace(run_script_from_command=calls.append)
    context = material._service_context(2, 1)
    material._prepare_service(2, context)
    assert '_LOCK_TOOL T=2 SERVICE=1' in calls
    assert not any(command.startswith('_CHECK_CHANGE_TOOL ') for command in calls)
    assert not any('MOVE=1' in command for command in calls)


@pytest.mark.parametrize('returning', [False, True])
@pytest.mark.parametrize('needs_home', [False, True])
def test_service_progress_follows_physical_commands_without_jumping_ahead(service_material, returning, needs_home):
    from types import SimpleNamespace
    from wmp_filament_planning import service_progress_steps
    material, objects, state = service_material
    material._material_status()._attachment = lambda now: {'state': 'attached', 'head': 'h0'}
    state['toolhead']['homed_axes'] = 'z' if needs_home else 'xyz'
    context = material._service_context(2, 1, allow_homing=True)
    phase_name = 'returning' if returning else 'preparing'
    planned = [phase for phase, _ in service_progress_steps(2, context, phase_name)]
    observed = []
    prefix = 'return_' if returning else ''
    def run(command):
        phase = material.filament_operation['phase']
        observed.append(planned.index(phase))
        if command.startswith('G28'):
            assert phase == prefix + 'homing'
            state['toolhead']['homed_axes'] = 'xyz'
        elif command.startswith('_UNLOCK_TOOL'):
            assert phase == prefix + 'docking'
        elif command.startswith('_LOCK_TOOL'):
            assert phase == prefix + 'mounting'
        elif command.startswith('_WMP_XY_TRAVEL X=-13'):
            assert phase == phase_name
    objects['gcode'] = SimpleNamespace(run_script_from_command=run)
    material._prepare_service(2, context, phase_name=phase_name)
    assert observed == sorted(observed)


@pytest.mark.parametrize('fault', [-1, -2, -5])
def test_service_shared_pickup_failure_cannot_proceed_to_heating(service_material, fault):
    from types import SimpleNamespace
    material, objects, state = service_material
    material._material_status()._attachment = lambda now: {'state': 'empty', 'head': ''}
    calls = []
    def run(command):
        calls.append(command)
        if command.startswith('_LOCK_TOOL '):state['save_variables']['variables']['fail_flag'] = fault
    objects['gcode'] = SimpleNamespace(run_script_from_command=run)
    context = material._service_context(2, 1)
    with pytest.raises(ValueError, match='Head 3 did not mount'):
        material._prepare_service(2, context)
    assert calls[-1] == '_LOCK_TOOL T=2 SERVICE=1'


def test_lane_projection_reuses_rows_until_presence_or_profile_changes(filament_check):
    material, sensor, _ = filament_check
    rows = material._lane_data(1.)
    assert material._lane_data(2.) is rows
    material.cmd_SET_FILAMENT(profile_command(material, PROFILE=json.dumps({'brand':'Updated','material':'PETG','color':'#ab1234'}).encode().hex()))
    updated = material._lane_data(3.)
    assert updated is not rows and updated['wmplus_tool_2']['brand'] == 'Updated'
    sensor.detected = False
    empty = material._lane_data(4.)
    assert empty is not updated and empty['wmplus_tool_2']['loaded'] is False


def test_runout_ownership_requires_all_guarded_sensors_and_standalone():
    from types import SimpleNamespace
    from wmp_filament_state import FilamentState
    owners = {}
    state = FilamentState.__new__(FilamentState)
    state.material = SimpleNamespace(printer=SimpleNamespace(
        lookup_object=lambda name, default=None: owners.get(name, default)))
    assert not state._runout_owned()
    names = {'filament%d' % n for n in range(4)} | {'path_%d' % n for n in range(4)}
    for missing in names:
        state._guarded_filament_notifications = names - {missing}
        assert not state._runout_owned()
    state._guarded_filament_notifications = names
    assert state._runout_owned()
    for owner in ('openace', 'AFC'):
        owners[owner] = object()
        assert not state._runout_owned()
        owners.clear()


@pytest.mark.parametrize('phase', ['homing', 'docking', 'mounting', 'positioning'])
def test_filament_cancel_between_service_stages_preserves_head_frame(service_material, phase):
    from types import SimpleNamespace
    from wmp_filament_types import FilamentCancelled
    from wmp_stop_points import check_operation_boundary
    material, objects, state = service_material
    objects['wm_material'] = material
    attachment = {'state':'attached','head':'h0'}
    material._material_status()._attachment = lambda now:dict(attachment)
    state['toolhead']['homed_axes'] = '' if phase=='homing' else 'xyz'
    state['save_variables']['variables'].update(current_extruder=0, fail_flag=0,
                                               t2_offset=[.3,.2,.1])
    heater={'temperature':25,'target':0,'can_extrude':False}
    objects['extruder2']=SimpleNamespace(get_status=lambda now:dict(heater))
    plan=material._filament_plan(2,'load',1)
    material.filament_operation=dict(id='cancel-test',session=material.session_id,head='h2',action='load',state='running')
    calls=[];frame=[0.,0.,0.]
    def cancel():material._handle_filament_cancel(cancellation_request(material))
    def run(script):
        calls.append(script)
        if script.startswith('G28 X Y'):
            if phase=='homing':
                cancel()
                check_operation_boundary(material.printer,'after Y homing')
                pytest.fail('homing proceeded to X after Cancel')
            state['toolhead']['homed_axes']='xyz'
        elif script.startswith('_UNLOCK_TOOL '):
            attachment.update(state='empty',head='')
            state['save_variables']['variables']['current_extruder']=99
            if phase=='docking':cancel()
        elif script.startswith('_LOCK_TOOL '):
            attachment.update(state='attached',head='h2')
            if phase=='mounting':cancel()
        elif script.startswith('_WMP_XY_TRAVEL X=-13'):
            if phase=='positioning':cancel()
        for line in script.splitlines():
            if line.startswith('SET_HEATER_TEMPERATURE '):heater['target']=float(line.split('TARGET=')[1])
            elif line.startswith('SET_GCODE_OFFSET '):
                args=dict(word.split('=') for word in line.split()[1:])
                assert args['MOVE']=='0'
                frame[:]=[float(args[key]) for key in ('X','Y','Z')]
            elif line.startswith('ACTIVATE_EXTRUDER '):state['toolhead']['extruder']='extruder2'
            elif line.startswith('SAVE_VARIABLE VARIABLE=current_extruder '):state['save_variables']['variables']['current_extruder']=int(line.split('VALUE=')[1])
    objects['gcode']=SimpleNamespace(run_script_from_command=run)
    with pytest.raises(FilamentCancelled):
        material._standalone_filament()._execute_filament(FakeCommand(),2,'load',plan)
    operation=material.filament_operation
    assert operation['state']=='failed' and operation['cancelled'] is True
    assert calls[-2:] == ['M400','SET_HEATER_TEMPERATURE HEATER=extruder2 TARGET=0']
    assert heater['target']==0 and material._standalone_filament()._boundary_scope is None
    if phase=='homing':
        assert calls[0]=='G28 X Y\nM400' and not any('_LOCK_TOOL' in line or '_UNLOCK_TOOL' in line for line in calls)
    elif phase=='docking':
        assert state['save_variables']['variables']['current_extruder']==99 and attachment['state']=='empty'
        assert not any('_LOCK_TOOL' in line for line in calls)
    else:
        assert state['save_variables']['variables']['current_extruder']==2 and attachment['head']=='h2'
        assert state['toolhead']['extruder']=='extruder2' and frame==[.3,.2,.1]
        if phase=='mounting':assert not any('_WMP_XY_TRAVEL' in line for line in calls)


def test_filament_stop_boundary_ignores_foreign_reactor_actor(service_material):
    from types import SimpleNamespace
    from wmp_filament_types import FilamentCancelled
    from wmp_stop_points import check_operation_boundary
    material,objects,state=service_material
    objects['wm_material']=material
    service=material._standalone_filament();actor=[object()]
    service._current_actor=lambda:actor[0]
    material.filament_operation=dict(id='cancel-test',session=material.session_id,head='h2',state='running',action='load')
    def execute(*args):
        material._handle_filament_cancel(cancellation_request(material))
        command=actor[0];actor[0]=object()
        check_operation_boundary(material.printer,'after Y homing')
        assert 'cancel_phase' not in material.filament_operation
        actor[0]=command
        check_operation_boundary(material.printer,'after Y homing')
        pytest.fail('command actor failed to stop')
    service._execute_filament_impl=execute
    with pytest.raises(FilamentCancelled,match='after Y homing'):
        service._execute_filament(FakeCommand(),2,'load',{})
    assert service._boundary_scope is None


@pytest.mark.parametrize('stage,code',[('docking',-3),('mounting',-2)])
def test_filament_owned_tool_fault_keeps_cooldown_but_not_cancel_outcome(service_material,stage,code):
    from types import SimpleNamespace
    material,objects,state=service_material
    material._command_generation=0
    material._material_status()._attachment=lambda now:{'state':'attached','head':'h0'}
    heater={'temperature':25,'target':0,'can_extrude':False}
    objects['extruder2']=SimpleNamespace(get_status=lambda now:dict(heater))
    plan=material._filament_plan(2,'load',1)
    material.filament_operation=dict(id='cancel-test',session=material.session_id,head='h2',state='running',action='load')
    calls=[]
    def run(script):
        calls.append(script)
        if script.startswith('SET_HEATER_TEMPERATURE '):heater['target']=float(script.split('TARGET=')[1])
        selected=script.startswith('_UNLOCK_TOOL ') if stage=='docking' else script.startswith('_LOCK_TOOL ')
        if selected:
            material._handle_filament_cancel(cancellation_request(material))
            state['save_variables']['variables']['fail_flag']=code
            material._command_generation+=1
            error=ValueError('coupling fault remains primary')
            error.wmp_toolchange_fault=(code,'coupling_stroke')
            raise error
    objects['gcode']=SimpleNamespace(run_script_from_command=run)
    with pytest.raises(ValueError,match='coupling fault remains primary'):
        material._standalone_filament()._execute_filament(FakeCommand(),2,'load',plan)
    assert material.filament_operation['state']=='failed'
    assert material.filament_operation['cancelled'] is False and heater['target']==0
    assert state['save_variables']['variables']['fail_flag']==code
    assert calls[-2:]==['M400','SET_HEATER_TEMPERATURE HEATER=extruder2 TARGET=0']


def test_nested_filament_stop_uses_stock_command_error_without_shutdown(service_material):
    import importlib.util
    from types import SimpleNamespace
    from wmp_stop_points import check_operation_boundary
    path=Path(__file__).resolve().parents[1]/'analysis/fw_1.1.13_payload/root/home/t13dp/klipper/klippy/gcode.py'
    if not path.is_file():pytest.skip('retained stock dispatcher required')
    spec=importlib.util.spec_from_file_location('stock_filament_stop_dispatch',path)
    vendor=importlib.util.module_from_spec(spec);spec.loader.exec_module(vendor)
    material,objects,state=service_material
    objects['wm_material']=material
    material.printer.command_error=vendor.CommandError;material.printer.quick_stop_flag=False
    material.printer.invoke_shutdown=lambda message:pytest.fail('normal Cancel shut down: '+message)
    events=[];material.printer.send_event=lambda name:events.append(name)
    state['toolhead']['homed_axes']=''
    plan=material._filament_plan(2,'load',1)
    material.filament_operation=dict(id='cancel-test',session=material.session_id,head='h2',state='running',action='load')
    dispatcher=vendor.GCodeDispatch.__new__(vendor.GCodeDispatch)
    dispatcher.printer=material.printer
    dispatcher.respond_info=dispatcher.respond_raw=dispatcher._respond_error=lambda message:None
    dispatcher.gcode_handlers={'_WMP_FILAMENT_BOUNDARY':lambda command:check_operation_boundary(material.printer,'after Y homing')}
    dispatcher.cmd_default=lambda command:pytest.fail('unexpected nested command')
    heater={'target':0,'temperature':25,'can_extrude':False};calls=[]
    objects['extruder2']=SimpleNamespace(get_status=lambda now:dict(heater))
    def run(script):
        calls.append(script)
        if script.startswith('G28'):
            material._handle_filament_cancel(cancellation_request(material))
            dispatcher.run_script_from_command('_WMP_FILAMENT_BOUNDARY')
            pytest.fail('continued beyond nested stop')
        if script.startswith('SET_HEATER_TEMPERATURE '):heater['target']=float(script.split('TARGET=')[1])
    objects['gcode']=SimpleNamespace(run_script_from_command=run)
    with pytest.raises(vendor.CommandError,match='Filament operation cancelled; stopped after Y homing'):
        material._standalone_filament()._execute_filament(FakeCommand(),2,'load',plan)
    assert events==['gcode:command_error']
    assert material.filament_operation['cancelled'] is True and material.filament_operation['state']=='failed'
    assert calls[-2:]==['M400','SET_HEATER_TEMPERATURE HEATER=extruder2 TARGET=0']


@pytest.mark.parametrize('scope', ['bound', 'current'])
def test_toolhead_cancel_before_callback_never_moves(toolhead_material, scope):
    material, objects, state, scripts, callbacks = toolhead_material
    material.cmd_TOOLHEAD_ACTION(toolhead_command(material))
    request = (CancelWebRequest(scope="current") if scope == "current"
               else toolhead_cancel_request(material))
    material._handle_toolhead_cancel(request)
    assert request.response['state'] == 'requested' and scripts == []
    callbacks.pop()(1.)
    assert scripts == []
    assert material.toolhead_operation['state'] == 'refused'
    assert material.toolhead_operation['cancelled'] is True
    assert material.toolhead_operation['cancel_cleanup'] == 'not_started'


@pytest.mark.parametrize('action', ['take', 'dock'])
@pytest.mark.parametrize('phase', ['after X homing', 'after tool docking', 'before tool wiping'])
def test_toolhead_cancel_shared_boundary_holds_without_additional_motion(toolhead_material, action, phase):
    from wmp_stop_points import check_operation_boundary
    material, objects, state, scripts, callbacks = toolhead_material
    objects['wm_material'] = material
    material.cmd_TOOLHEAD_ACTION(toolhead_command(material, ACTION=action))
    def run(line):
        scripts.append(line)
        if line.startswith(('_CHANGE_TOOL ', 'PARK_CURRENT_TOOL')):
            material._handle_toolhead_cancel(toolhead_cancel_request(material))
            check_operation_boundary(material.printer, phase)
            scripts.append('UNREACHABLE NEXT MOTION')
    objects['gcode'].run_script_from_command = run
    callbacks.pop()(1.)
    op = material.toolhead_operation
    assert op['state'] == 'unknown' and op['cancelled'] is True
    assert op['cancel_phase'] == phase and op['cancel_cleanup'] == 'held'
    assert scripts[-1] == 'M400' and 'UNREACHABLE NEXT MOTION' not in scripts
    assert not any(line.startswith(('G0', 'G1', 'M84', 'SET_HEATER_TEMPERATURE')) for line in scripts)
    after = toolhead_cancel_request(material)
    material._handle_toolhead_cancel(after)
    assert after.response == {'state': 'noop'}


def test_toolhead_cancel_foreign_actor_does_not_unwind(toolhead_material, monkeypatch):
    material, objects, state, scripts, callbacks = toolhead_material
    service = material._toolheads()
    actor, foreign = object(), object()
    current = [actor]
    monkeypatch.setattr(service, '_current_actor', lambda: current[0])
    material.cmd_TOOLHEAD_ACTION(toolhead_command(material))
    def run(line):
        scripts.append(line)
        if line.startswith('_CHANGE_TOOL '):
            material._handle_toolhead_cancel(toolhead_cancel_request(material))
            current[0] = foreign
            assert service.wait_owner() is None
            service.check_operation_boundary('foreign callback')
            current[0] = actor
            assert service.wait_owner() is service
            service.check_operation_boundary('after mount')
    objects['gcode'].run_script_from_command = run
    callbacks.pop()(1.)
    assert material.toolhead_operation['cancel_phase'] == 'after mount'


@pytest.mark.parametrize('change', ['generation'])
def test_toolhead_cancel_loses_cleanup_authority_on_context_change(toolhead_material, change):
    material, objects, state, scripts, callbacks = toolhead_material
    service = material._toolheads()
    material.cmd_TOOLHEAD_ACTION(toolhead_command(material))
    original = material.toolhead_operation
    def run(line):
        scripts.append(line)
        if line.startswith('_CHANGE_TOOL '):
            material._handle_toolhead_cancel(toolhead_cancel_request(material))
            if change == 'replacement': material.toolhead_operation = {'id': 'new', 'state': 'running'}
            if change == 'session': material.session_id = 'new'
            if change == 'generation': material._command_generation = getattr(material, '_command_generation', 0) + 1
            if change == 'owner': objects['AFC'] = object()
            service.check_operation_boundary('after mount')
    objects['gcode'].run_script_from_command = run
    callbacks.pop()(1.)
    assert 'M400' not in scripts
    assert not original.get('cancelled')
    if change == 'replacement': assert material.toolhead_operation == {'id': 'new', 'state': 'running'}
    else: assert material.toolhead_operation['state'] == 'unknown'


def test_toolhead_cancel_preserves_real_sensor_fault(toolhead_material):
    material, objects, state, scripts, callbacks = toolhead_material
    material.cmd_TOOLHEAD_ACTION(toolhead_command(material))
    def run(line):
        scripts.append(line)
        if line.startswith('_CHANGE_TOOL '):
            material._handle_toolhead_cancel(toolhead_cancel_request(material))
            state['save_variables']['variables']['fail_flag'] = -2
            material._toolheads().check_operation_boundary('after mount')
    objects['gcode'].run_script_from_command = run
    callbacks.pop()(1.)
    assert material.toolhead_operation['state'] == 'unknown'
    assert not material.toolhead_operation.get('cancelled')
    assert 'fault' in material.toolhead_operation['message']
    assert 'M400' not in scripts


@pytest.mark.parametrize('change', ['generation', 'fault'])
def test_toolhead_cancel_rechecks_authority_after_draining(toolhead_material, change):
    material, objects, state, scripts, callbacks = toolhead_material
    material.cmd_TOOLHEAD_ACTION(toolhead_command(material))
    generation = getattr(material, '_command_generation', 0)
    def run(line):
        scripts.append(line)
        if line.startswith('_CHANGE_TOOL '):
            material._handle_toolhead_cancel(toolhead_cancel_request(material))
            material._toolheads().check_operation_boundary('after mount')
        if line == 'M400':
            if change == 'generation': material._command_generation = generation + 1
            else: state['save_variables']['variables']['fail_flag'] = -2
    objects['gcode'].run_script_from_command = run
    callbacks.pop()(1.)
    assert scripts[-1] == 'M400'
    assert material.toolhead_operation['state'] == 'unknown'
    assert not material.toolhead_operation.get('cancelled')
    if change == 'generation': assert material._command_generation == generation + 1


def test_nested_toolhead_cancel_uses_stock_command_error_without_shutdown(toolhead_material):
    import importlib.util
    from wmp_stop_points import check_operation_boundary
    path = Path(__file__).resolve().parents[1] / 'analysis/fw_1.1.13_payload/root/home/t13dp/klipper/klippy/gcode.py'
    if not path.is_file(): pytest.skip('retained stock dispatcher required')
    spec = importlib.util.spec_from_file_location('stock_toolhead_stop_dispatch', path)
    vendor = importlib.util.module_from_spec(spec);spec.loader.exec_module(vendor)
    material, objects, state, scripts, callbacks = toolhead_material
    objects['wm_material'] = material
    material.printer.command_error = vendor.CommandError
    material.printer.quick_stop_flag = False
    material.printer.invoke_shutdown = lambda message: pytest.fail('normal Cancel shut down: ' + message)
    events = [];material.printer.send_event = lambda name: events.append(name)
    dispatcher = vendor.GCodeDispatch.__new__(vendor.GCodeDispatch)
    dispatcher.printer = material.printer
    dispatcher.respond_info = dispatcher.respond_raw = dispatcher._respond_error = lambda message: None
    dispatcher.gcode_handlers = {'_BOUNDARY': lambda command: check_operation_boundary(material.printer, 'after tool docking')}
    dispatcher.cmd_default = lambda command: pytest.fail('unexpected command')
    material.cmd_TOOLHEAD_ACTION(toolhead_command(material))
    def run(line):
        scripts.append(line)
        if line.startswith('_CHANGE_TOOL '):
            material._handle_toolhead_cancel(toolhead_cancel_request(material))
            dispatcher.run_script_from_command('_BOUNDARY')
            pytest.fail('continued after stop')
    objects['gcode'].run_script_from_command = run
    callbacks.pop()(1.)
    assert events == ['gcode:command_error']
    assert material.toolhead_operation['cancelled'] is True and scripts[-1] == 'M400'


@pytest.mark.parametrize('change', ['cancel'])
def test_toolhead_cancel_breaks_owned_heater_wait_without_changing_target(toolhead_material, change):
    from types import SimpleNamespace
    material, objects, state, scripts, callbacks = toolhead_material
    polls = []
    heater = SimpleNamespace(name='extruder2', get_name=lambda: 'extruder2', check_busy=lambda now: True)
    objects['heaters'] = SimpleNamespace(_wait_for_temperature=lambda heater: pytest.fail('used unmanaged wait'), _get_temp=lambda now: 'T:100 /220')
    objects['gcode'].register_command = lambda *args, **kwargs: None
    objects['gcode'].respond_raw = lambda message: None
    objects['toolhead'].get_last_move_time = lambda: 0
    material.printer.get_start_args = lambda: {}
    material.printer.quick_stop_flag = False
    def pause(now):
        polls.append(now)
        if change == 'cancel': material._handle_toolhead_cancel(toolhead_cancel_request(material))
        else: objects['AFC'] = object()
        return now
    material.printer.pause = pause
    material._install_wait_wrappers()
    material.cmd_TOOLHEAD_ACTION(toolhead_command(material))
    def run(line):
        scripts.append(line)
        if line.startswith('_CHANGE_TOOL '): objects['heaters']._wait_for_temperature(heater)
    objects['gcode'].run_script_from_command = run
    callbacks.pop()(1.)
    assert len(polls) == 1
    assert not any(line.startswith(('SET_HEATER_TEMPERATURE', 'M104', 'M109')) for line in scripts)
    assert material.toolhead_operation['state'] == 'unknown'
    if change == 'cancel':
        assert material.toolhead_operation['cancelled'] is True
        assert material.toolhead_operation['cancel_phase'] == 'during heater wait'
        assert scripts[-1] == 'M400'
    else:
        assert not material.toolhead_operation.get('cancelled')
        assert 'M400' not in scripts


def test_toolhead_cancel_rechecks_owner_after_cleanup_mutex_acquisition(toolhead_material):
    from contextlib import contextmanager
    material, objects, state, scripts, callbacks = toolhead_material
    acquisitions = []
    @contextmanager
    def mutex():
        acquisitions.append(True)
        if len(acquisitions) == 2:
            material._command_generation = getattr(material, '_command_generation', 0) + 1
        yield
    objects['gcode'].get_mutex = mutex
    material.cmd_TOOLHEAD_ACTION(toolhead_command(material))
    def run(line):
        scripts.append(line)
        if line.startswith('_CHANGE_TOOL '):
            material._handle_toolhead_cancel(toolhead_cancel_request(material))
            material._toolheads().check_operation_boundary('after mount')
    objects['gcode'].run_script_from_command = run
    callbacks.pop()(1.)
    assert len(acquisitions) == 2 and 'M400' not in scripts
    assert not material.toolhead_operation.get('cancelled')
    assert material.toolhead_operation['state'] == 'unknown'


def _confirmed_released_transient(objects, variables, events):
    from types import SimpleNamespace as NS
    variables.update(changing_tool=1, fail_flag=0, thr_number=4)
    status = {'custom_hall': {'Raw': 5000},
              'filament_switch_sensor sensor_b': {'filament_detected': False},
              **{'filament_switch_sensor docked%d' % n: {'filament_detected': True} for n in range(4)}}
    for name, value in status.items():
        objects[name] = NS(get_status=lambda now, value=value: value)
    objects['toolhead'].wait_moves = lambda: events.append('drain-toolchange')


def test_toolhead_cancel_clears_transient_after_verified_release(toolhead_material):
    from wmp_stop_points import check_operation_boundary
    material, objects, state, scripts, callbacks = toolhead_material
    objects['wm_material'] = material
    material.cmd_TOOLHEAD_ACTION(toolhead_command(material, ACTION='dock'))
    variables = state['save_variables']['variables']
    def run(line):
        scripts.append(line)
        if line == 'PARK_CURRENT_TOOL':
            _confirmed_released_transient(objects, variables, scripts)
            variables['current_extruder'] = 99
            material._handle_toolhead_cancel(toolhead_cancel_request(material))
            check_operation_boundary(material.printer, 'after verified tool docking')
        elif line == 'SAVE_VARIABLE VARIABLE=changing_tool VALUE=0':
            variables['changing_tool'] = 0
    objects['gcode'].run_script_from_command = run
    callbacks.pop()(1.)
    assert material.toolhead_operation['cancelled']
    assert material.toolhead_operation['toolchange_cleanup'] == 'cleared'
    assert variables['changing_tool'] == 0
    assert scripts[-3:] == ['M400', 'drain-toolchange', 'SAVE_VARIABLE VARIABLE=changing_tool VALUE=0']


def test_print_cancel_clears_transient_before_other_housekeeping(managed_cancel_cleanup):
    fixture, binding, cleanup, _ = managed_cancel_cleanup
    material, objects, states, *_ = fixture
    variables = objects['save_variables'].values['variables']
    _confirmed_released_transient(objects, variables, cleanup)
    run = objects['gcode'].run_script_from_command
    def record(command):
        run(command)
        if command == 'SAVE_VARIABLE VARIABLE=changing_tool VALUE=0': variables['changing_tool'] = 0
    objects['gcode'].run_script_from_command = record
    result = material._cancellation()._cancel_print_cleanup(binding)
    assert result['state'] == 'complete' and variables['changing_tool'] == 0
    assert cleanup.index('drain-toolchange') < cleanup.index('SAVE_VARIABLE VARIABLE=changing_tool VALUE=0') < cleanup.index('TURN_OFF_HEATERS')


def test_filament_cancel_clears_transient_without_feeding(service_material):
    from types import SimpleNamespace as NS
    from wmp_filament_types import FilamentCancelled
    from wmp_stop_points import check_operation_boundary
    material, objects, state = service_material
    objects['wm_material'] = material
    material.printer.is_shutdown = lambda: False
    variables, calls = state['save_variables']['variables'], []
    variables.update(current_extruder=2, fail_flag=0)
    heater = {'temperature': 25, 'target': 0, 'can_extrude': False}
    objects['extruder2'] = NS(get_status=lambda now: dict(heater))
    plan = material._filament_plan(2, 'load', 1)
    material.filament_operation = dict(id='transient', session=material.session_id, head='h2', action='load', state='running')
    def prepare(head, context):
        _confirmed_released_transient(objects, variables, calls)
        variables['current_extruder'] = 99
        material._handle_filament_cancel(cancellation_request(material, id='transient'))
        check_operation_boundary(material.printer, 'after verified tool docking')
    material._filament_planning()._prepare_service = prepare
    def run(command):
        calls.append(command)
        if command == 'SAVE_VARIABLE VARIABLE=changing_tool VALUE=0': variables['changing_tool'] = 0
        elif command.startswith('SET_HEATER_TEMPERATURE'): heater['target'] = float(command.split('TARGET=')[1])
    objects['gcode'] = NS(run_script_from_command=run)
    with pytest.raises(FilamentCancelled): material._standalone_filament()._execute_filament(FakeCommand(), 2, 'load', plan)
    assert material.filament_operation['state'] == 'failed', material.filament_operation
    assert material.filament_operation['toolchange_cleanup'] == 'cleared'
    assert variables['changing_tool'] == 0 and heater['target'] == 0
    assert all(not command.startswith(('G1', 'G0')) for command in calls)


@pytest.mark.parametrize('appearance',['standard','translucent','gradient','co-extrusion'])
def test_filament_appearance_persists_as_cosmetic_metadata(material, appearance):
    identity={'brand':'Generic','material':'PETG','color':'#ab1234','appearance':appearance,'nozzle_temp':250}
    material.cmd_SET_FILAMENT(profile_command(material,PROFILE=json.dumps(identity).encode().hex()))
    if appearance=='translucent':  # WM-68: saved as Standard with alpha 80
        identity=dict(identity,appearance='standard',color='#ab123480')
    assert material._profiles()[0]['h2']==identity
    from wmp_material_settings import MaterialSettings
    without=dict(identity);without.pop('appearance')
    assert MaterialSettings._filament_recipe(identity)==MaterialSettings._filament_recipe(without)
    # Label-only appearance edits are not a physical spool/recipe change.
    current={'state':'loaded','source':'external:h2','identity':identity}
    previous=dict(current,identity=without)
    assert MaterialSettings._loaded_source_matches(current,previous)


@pytest.mark.parametrize('appearance',['rainbow','',None,True,{},['standard']])
def test_filament_appearance_rejects_invalid_values_without_overwriting(material, appearance):
    material.cmd_SET_FILAMENT(profile_command(material))
    before=material._profiles()
    identity=dict(before[0]['h2'],appearance=appearance)
    with pytest.raises(ValueError,match='appearance'):
        material.cmd_SET_FILAMENT(profile_command(material,PROFILE=json.dumps(identity).encode().hex()))
    assert material._profiles()==before


@pytest.mark.parametrize('change', [None, 'pending-start', 'active-sd'])
def test_clear_cancelled_checks_live_state_and_is_one_shot(change):
    from contextlib import nullcontext
    from types import SimpleNamespace as NS
    from wmp_print_cancel import PrintCancellation

    stats = NS(filename='same.gcode', state='cancelled')
    sd = NS(current_file=None, is_active=lambda: change == 'active-sd', is_cmd_from_sd=lambda: False)
    pause = NS(get_status=lambda _: {'is_paused': False})
    calls = []
    def run(command):
        calls.append(command)
        cancellation.note_sd_reset()
        stats.filename, stats.state = '', 'standby'
    ports = dict(gcode=NS(get_mutex=nullcontext, run_script_from_command=run),
                 print_stats=stats, virtual_sdcard=sd, pause_resume=pause,
                 webhooks=NS(get_status=lambda _: {'state': 'ready'}))
    printer = NS(lookup_object=lambda name, default=None: ports.get(name, default),
                 is_shutdown=lambda: False,
                 get_reactor=lambda: NS(monotonic=lambda: 1.))
    material = NS(printer=printer, session_id='helper',
                  print_submission={'state': 'pending'} if change == 'pending-start' else {},
                  _recovery_lifecycle=lambda: NS(_recovery_attempt_unresolved=lambda: change == 'recovery'))
    cancellation = PrintCancellation(material)
    cancellation._print_cancel = dict(session='helper', id='cancelled', file='same.gcode', state='complete')
    cancellation._clearable_cancel = ('cancelled', 0)
    if change == 'same-file-reset':
        cancellation.note_sd_reset()
    request = CancelWebRequest(session='helper', id='cancelled')
    if change:
        with pytest.raises(ValueError):
            cancellation._handle_clear_cancelled(request)
        assert calls == []
    else:
        cancellation._handle_clear_cancelled(request)
        assert request.response == dict(state='complete')
        with pytest.raises(ValueError, match='No cancelled print'):
            cancellation._handle_clear_cancelled(request)
        assert calls == ['SDCARD_RESET_FILE']


@pytest.mark.parametrize('name,recipe,target', [
    ('PLA', 'pla', 250), ('PLA Silk', 'pla', 250), ('Matte PLA', 'pla', 250),
    ('PLA+', 'pla', 250), ('PLA-CF', 'pla', 250), ('PETG', 'petg', 235),
    ('PCTG', 'petg', 235), ('PET', 'petg', 235), ('ABS', 'abs', 280),
    ('ASA', 'abs', 280), ('HIPS', 'abs', 280), ('WOOD', 'abs', 250),
    ('TPU', 'soft', 250), ('TPE', 'soft', 250), ('PA6', 'pla', 280),
    ('PA12', 'pla', 280), ('PC', 'pla', 300), ('PP', 'pla', 250)])
def test_shared_withdrawal_policy_retains_existing_material_recipes(name, recipe, target):
    from wm_material import withdrawal_recipe
    assert withdrawal_recipe(name) == {'class': recipe, 'target': target}


@pytest.mark.parametrize('kwargs', [
    {'material': 'Custom', 'target_c': 250}, {'material': 'Custom PLA'},
    {'min_temp_c': 260}, {'max_temp_c': 240}, {'min_temp_c': 260, 'max_temp_c': 240},
    {'target_c': float('nan')}, {'target_c': float('inf')}, {'target_c': True},
    {'target_c': '250'}, {'target_c': 0}, {'min_temp_c': False}, {'max_temp_c': -1}])
def test_shared_withdrawal_policy_rejects_invalid_or_incompatible_temperature(kwargs):
    from wm_material import withdrawal_recipe
    with pytest.raises(ValueError): withdrawal_recipe(**dict({'material': 'PLA'}, **kwargs))


def test_withdrawal_planner_is_read_only_before_mount_and_heat(service_material):
    import copy
    material, objects, state = service_material
    before = copy.deepcopy(state)
    profiles = material._profiles()
    result = material._manual_withdrawal_plan('h2', 'PETG')
    assert result == dict(supported=True, allowed=True, reason='', required_target_c=235)
    assert state == before and material._profiles() == profiles
    assert material.filament_operation == {}
    # An explicit target is reviewed, not silently clamped to a profile limit.
    result = material._manual_withdrawal_plan('h2', 'PETG', 230, 240, 238)
    assert result['allowed'] and result['required_target_c'] == 238
    assert not material._manual_withdrawal_plan('h2', 'PETG', 230, 240, 245)['allowed']
    assert state == before


@pytest.mark.parametrize('condition', ['head', 'heater', 'macro', 'heater_max', 'heater_min', 'bad_limit'])
def test_withdrawal_planner_refuses_missing_hardware_and_unsafe_target(service_material, condition):
    material, objects, state = service_material
    head = 'h2'
    if condition == 'head': head = 'T2'
    elif condition == 'heater': objects['extruder2'] = None
    elif condition == 'macro': objects['gcode_macro _TIP_SHAPE_MOVES'] = None
    elif condition == 'old_macro': objects['gcode_macro _TIP_SHAPE_RETRACT'].get_status = lambda now: {}
    else:
        limits = {'max_temp': 350, 'min_extrude_temp': 170}
        if condition == 'heater_max': limits['max_temp'] = 239
        elif condition == 'heater_min': limits['min_extrude_temp'] = 240
        else: limits['max_temp'] = float('nan')
        objects['configfile'].get_status = lambda now: {'settings': {'extruder2': limits}}
    result = material._manual_withdrawal_plan(head, 'PETG')
    assert not result['allowed'] and result['reason']
    assert material.filament_operation == {}


@pytest.mark.parametrize('change', ['operation', 'extrusion', 'offline'])
def test_openace_nozzle_edit_rechecks_idle_before_storage(material, change):
    from types import SimpleNamespace
    state = dict(job=None, operation=None, session_id=7, config_revision=1)
    material.printer.owner = SimpleNamespace(get_status=lambda now: state)
    material._nozzles = SimpleNamespace(save=lambda *args: pytest.fail('Busy request reached storage'))
    if change == 'operation': state['operation'] = 'loading'
    elif change == 'missing': del state['operation']
    elif change == 'offline':
        def unavailable(now): raise RuntimeError('Owner status unavailable')
        material.printer.owner.get_status = unavailable
    else: material._extruder_service = SimpleNamespace(result=dict(state='running'))
    cmd = FakeCommand(HEAD=2, DIAMETER='0.6', MATERIAL=1, EXPECT='a'*64, SESSION='test-session', ID='nozzle-edit')
    with pytest.raises(ValueError): material.cmd_SET_NOZZLE(cmd)


@pytest.mark.parametrize('detected', [True, False])
def test_resume_after_runout_reads_live_head_sensor(paused_origin_material, detected):
    from types import SimpleNamespace

    material, objects, state = paused_origin_material
    material._pause_origin.update(serviced=True, ready=False, filament_required=['h2'])
    material.filament_operation = {'state': 'unknown', 'id': 'old-load'}
    material._filament_service_unresolved = lambda: True
    objects['filament_switch_sensor filament2'] = SimpleNamespace(
        get_status=lambda now: {'enabled': True, 'filament_detected': detected})
    material._filament_state()._filament_sensors_ready_at = 0
    if detected:
        material.cmd_CHECK_RESUME(FakeCommand())
    else:
        with pytest.raises(ValueError, match='Load filament in Head 3'):
            material.cmd_CHECK_RESUME(FakeCommand())
    assert state['paused'] is True


def test_resume_head_check_uses_only_the_current_pause(paused_origin_material, monkeypatch):
    material, objects, state = paused_origin_material
    monkeypatch.setattr(material._material_status(), '_attachment',
                        lambda now: {'state': 'attached', 'head': 'h1'})
    toolhead_status = objects['toolhead'].get_status
    monkeypatch.setattr(objects['toolhead'], 'get_status',
                        lambda now: dict(toolhead_status(now), extruder='extruder1'))

    with pytest.raises(ValueError, match='Mount the head that was printing'):
        material.cmd_CHECK_RESUME(FakeCommand())

    material._pause_origin['file'] = object()
    material.cmd_CHECK_RESUME(FakeCommand())
    assert state['paused'] is True


def test_failed_sd_toolchange_pauses_and_retries_without_saved_retry_data(fault_service_material):
    from types import SimpleNamespace
    material, objects, _ = fault_service_material
    sd = objects['virtual_sdcard']
    pause = objects['pause_resume']
    pause.is_paused = False
    messages, retries = [], []
    objects['gcode'].respond_info = messages.append
    sd.do_resume = lambda: retries.append(sd.file_position)
    objects['gcode_macro _WMP_TOOL_RETURN_BEGIN'] = SimpleNamespace(get_status=lambda now: {'pending': 0})
    boundary = (sd, sd.current_file, 120, 123, material.session_id)

    for _ in range(2):
        assert material._capture_toolchange_pause(boundary, ['T3'], ValueError('tool lookup failed'))
        assert sd.must_pause_work and sd.next_file_position == 120 and pause.is_paused
        assert material._toolchange_pause_status()['retry_available']
        assert material._retry_paused_toolchange(FakeCommand())
        assert not pause.is_paused and not material._toolchange_pause

    assert retries == [120, 120] and objects['gcode'].scripts == []
    assert all('tool lookup failed' in message for message in messages)


def test_pending_tool_return_retry_keeps_saved_position_after_dock_fault(fault_service_material, monkeypatch):
    from types import SimpleNamespace
    material, objects, _ = fault_service_material
    sd = objects['virtual_sdcard']
    objects['gcode'].respond_info = lambda message: None
    objects['gcode_macro START_PRINT'] = SimpleNamespace(get_status=lambda now: {'print_body_ready': True})
    objects['gcode_move'].get_status = lambda now: {'gcode_position': [100., 250., 10., 42.]}
    saved_return = dict(pending=1, success=0, position=[20., 30., 5.])
    objects['gcode_macro _WMP_TOOL_RETURN_BEGIN'] = SimpleNamespace(get_status=lambda now: saved_return)
    objects['gcode_macro _descend_z'] = SimpleNamespace(get_status=lambda now: {'need_descend': 1})
    boundary = (sd, sd.current_file, 120, 123, material.session_id)
    assert material._capture_toolchange_pause(boundary, ['T3'], ValueError('coupling interrupted'))
    repair = material._toolchange_repair()
    seen = []
    monkeypatch.setattr(repair, '_retry_paused_toolchange', lambda _gcmd: seen.append(repair._toolchange_pause) or True)
    assert repair._retry_sd_toolchange(FakeCommand(), repair._toolchange_pause)
    assert seen[0]['state'] == 'paused'
    assert seen[0]['context']['position'] == [20., 30., 5.]
    assert seen[0]['context'] is not saved_return
    assert seen[0]['logical'] == 'T3' and seen[0]['end'] == 123
    assert not objects['gcode'].scripts


@pytest.mark.parametrize('saved,spot', [(None, (-13., 80.)), ([-5., 60.], (-5., 60.))])
def test_recovery_purge_uses_saved_purge_position(recovery_reference_machine, saved, spot):
    material, objects, states, calls, review, request = recovery_reference_machine
    if saved is not None:
        objects['save_variables'].values['variables']['purge_position'] = saved
    result = material._recovery_attempt.run(request, material._recovery_initial_stages(review))
    assert result['state'] == 'complete', result
    travel = [c.split('\n')[0] for c in calls if c.startswith('G1 X')]
    # Leave along the purge X, prime at the purge spot, then go to the wiper at the purge Y.
    assert travel[:4] == ['G1 X%g Y22 F12000' % spot[0], 'G1 X%g Y%g F12000' % spot,
                          'G1 X-13 Y%g F12000' % spot[1], 'G1 X-13 Y240 F12000']


def test_recovery_refuses_malformed_purge_position(recovery_reference_machine):
    material, objects, states, calls, review, request = recovery_reference_machine
    objects['save_variables'].values['variables']['purge_position'] = [-13., 'eighty']
    with pytest.raises(ValueError, match='purge_position'):
        material._recovery_attempt.run(request, material._recovery_initial_stages(review))
    assert not any(c.startswith(('G1 E', 'G1 X-13 Y80')) for c in calls)


@pytest.mark.parametrize('value,expected', [
    (None, [-13.0, 80.0]), ([310, 60.5], [310.0, 60.5]), ((1.5, 2), [1.5, 2.0])])
def test_saved_purge_position_reads_default_or_saved_value(value, expected):
    from wmp_filament_types import saved_purge_position
    assert saved_purge_position({} if value is None else {'purge_position': value}) == expected


@pytest.mark.parametrize('value', [[1.], [1., 2., 3.], 'x', [True, 2.], [float('nan'), 2.], {'x': 1}])
def test_saved_purge_position_rejects_malformed_values(value):
    from wmp_filament_types import saved_purge_position
    with pytest.raises(ValueError, match='purge_position'):
        saved_purge_position({'purge_position': value})
