"""WMMaterial tests: power-loss checkpoints, execution snapshots and recovery preparation, continuation and resume.
Fixtures and fakes come from test_wm_material.py."""
import json
from pathlib import Path
import pytest
from test_wm_material import *  # noqa: F401,F403


def test_single_checkpoint_is_written_only_after_motion_settles(execution_snapshot_machine):
    import json
    from pathlib import Path
    from types import SimpleNamespace

    material, objects, states = execution_snapshot_machine
    evidence = material._execution_evidence()
    bed_mesh = objects['bed_mesh']
    original_status = bed_mesh.get_status
    profile = {'points': [[.15, .15], [.15, .15]],
               'mesh_params': {'x_count': 2, 'y_count': 2, 'min_x': 0., 'max_x': 300.,
                               'min_y': 0., 'max_y': 300., 'mesh_x_pps': 0, 'mesh_y_pps': 0,
                               'algo': 'direct', 'tension': .2}}
    bed_mesh.get_status = lambda now: dict(original_status(now), profiles={'wmp_print': profile})
    evidence._deposition_envelope = SimpleNamespace(failed=False, record={'max_z': 2.})
    target = Path(evidence._power_loss_checkpoint_path())

    assert evidence._queue_recovery_execution()
    assert not evidence._publish_recovery_execution()
    assert not target.exists()

    states['gcode_move']['gcode_position'][0] = 50.
    objects['toolhead'].check_busy = lambda now: (105., 100., False)
    assert evidence._publish_recovery_execution()
    saved = json.loads(target.read_text())
    assert saved['file_position'] == 6 and saved['state']['gcode_position'][0] == 1.
    assert saved['state']['head'] == 'h2' and saved['mesh'] == profile
    assert saved['clearance_z'] == 2.
    assert evidence._checkpoint_writer.reserve_height(4.)
    storage = material._recovery_storage()
    assert storage._read_power_loss_checkpoint() == dict(saved, clearance_z=4.)
    target.write_text(json.dumps(dict(saved, file_position=5)))
    with pytest.raises(ValueError, match="not at the start of a line"):
        storage._read_power_loss_checkpoint()
    target.write_text(json.dumps(dict(saved, file=dict(saved['file'], size=100))))
    with pytest.raises(ValueError, match="Print file changed since it was saved"):
        storage._read_power_loss_checkpoint()
    target.write_text(json.dumps(dict(saved, state=dict(saved['state'], machine_position=[1., 2.]))))
    with pytest.raises(ValueError, match="Invalid execution coordinates"):
        storage._read_power_loss_checkpoint()
    ace_route = {'owner': 'openace', 'tool': 7, 'map': {'source': 'override', 'pairs': [[7, 13]]}}
    target.write_text(json.dumps(dict(saved, route=ace_route)))
    assert storage._read_power_loss_checkpoint()['route'] == ace_route
    ace_route['map']['pairs'].append([7, 14])
    target.write_text(json.dumps(dict(saved, route=ace_route)))
    with pytest.raises(ValueError, match="duplicate sliced tools"):
        storage._read_power_loss_checkpoint()
    target.write_text(json.dumps(dict(saved, mesh=dict(profile, points=[[.15]]))))
    with pytest.raises(ValueError, match="Invalid saved bed mesh grid"):
        storage._read_power_loss_checkpoint()
    assert storage._retire_power_loss_checkpoint()
    assert not storage._retire_power_loss_checkpoint()
    with pytest.raises(FileNotFoundError):
        storage._read_power_loss_checkpoint()


def test_recovery_review_requires_the_explicit_idle_openace_owner(recovery_machine):
    from types import SimpleNamespace as NS

    (material, objects, path, checkpoint, marker, chash, jhash), states = recovery_machine
    status = {"operation": None, "job": {"active": False, "current_tool": None}}
    objects["openace"] = NS(get_status=lambda now: status)
    service = material._recovery_review_service()
    with pytest.raises(ValueError, match="Another filament manager"):
        service._recovery_machine_state(material.session_id)
    result = service._recovery_machine_state(material.session_id, owner="openace")
    assert result["attachment"] == {"state": "attached", "head": "h2"}
    status["operation"] = "feed"
    with pytest.raises(ValueError, match="openACE is busy"):
        service._recovery_machine_state(material.session_id, owner="openace")
    assert objects["gcode"].scripts == []


def test_execution_snapshot_captures_completed_position_and_head_together(execution_snapshot_machine):
    material, objects, states = execution_snapshot_machine
    result = material._execution_evidence()._recovery_execution_snapshot()
    assert result['file_position'] == 6 and result['head'] == 'h2'
    assert result['mapping'] == [2, 1, 2, 3]
    assert result['mesh']['points'] == [[.15, .15], [.15, .15]] and result['probe_head'] == 1
    assert result['heater_targets'] == {'extruder2': 220.5, 'heater_bed': 55.}
    assert result['fans'] == {'fan': .75, 'fan_generic auxiliary_fan': .5}
    assert result['total_duration'] == 541.5
    assert result['absolute_extrude'] is False
    assert result['scheduled_print_time'] == 100. and result['observed_print_time'] == 98.
    assert result['gcode_position'] == [1., 2., .2, 12.]
    states['gcode_move']['gcode_position'][0] = 99.
    assert result['gcode_position'][0] == 1.
    assert objects['gcode'].scripts == []


@pytest.mark.parametrize('drift', [
    'in_command', 'inactive', 'paused', 'startup', 'operation', 'attachment', 'extruder', 'saved_head', 'position',
    'coordinate', 'mode', 'speed', 'origin', 'file', 'lookahead', 'motion_clock'])
def test_execution_snapshot_refuses_incoherent_state(execution_snapshot_machine, drift):
    material, objects, states = execution_snapshot_machine
    if drift == 'in_command': objects['virtual_sdcard'].from_sd = True
    elif drift == 'inactive': objects['virtual_sdcard'].active = False
    elif drift == 'paused': objects['pause_resume'].values['is_paused'] = True
    elif drift == 'startup': states['gcode_macro START_PRINT']['print_body_ready'] = False
    elif drift == 'owner': material.printer.owner = object()
    elif drift == 'operation': material.filament_operation = {'state': 'running'}
    elif drift == 'fault': objects['save_variables'].values['variables']['fail_flag'] = -3
    elif drift == 'mapping': objects['save_variables'].values['variables']['box_modify_t0'] = 0
    elif drift == 'attachment': material._material_status()._attachment = lambda now: {'state': 'unknown', 'head': ''}
    elif drift == 'extruder': states['toolhead']['extruder'] = 'extruder'
    elif drift == 'saved_head': objects['save_variables'].values['variables']['current_extruder'] = 0
    elif drift == 'loaded': material._filament_state()._loaded_filament_status = lambda now: {'h2': {'state': 'inserted'}}
    elif drift == 'position': objects['virtual_sdcard'].get_status = lambda now: {'file_position': 0}
    elif drift == 'coordinate': states['gcode_move']['gcode_position'][0] = float('nan')
    elif drift == 'mode': states['gcode_move']['absolute_extrude'] = 1
    elif drift == 'speed': states['gcode_move']['speed'] = 0
    elif drift == 'origin': states['gcode_move']['homing_origin'] = [0., 0.]
    elif drift == 'lookahead': objects['toolhead'].check_busy = lambda now: (100., 98., False)
    elif drift == 'motion_clock': objects['toolhead'].check_busy = lambda now: (float('nan'), 98., True)
    else: objects['virtual_sdcard'].current_file = None
    with pytest.raises(ValueError):
        material._execution_evidence()._recovery_execution_snapshot()
    assert objects['gcode'].scripts == []


def test_disconnect_discards_pending_execution_snapshot(execution_snapshot_machine):
    material, objects, states = execution_snapshot_machine
    material._execution_evidence()._queue_recovery_execution()
    material._filament_sensors_unavailable()
    assert material._pending_execution_snapshot is None
    assert material._execution_evidence()._publish_recovery_execution() is False


@pytest.mark.parametrize('drift', ['target', 'target_limit', 'bed', 'fan', 'fan_value', 'duration'])
def test_execution_snapshot_requires_coherent_thermal_state(execution_snapshot_machine, drift):
    material, objects, states = execution_snapshot_machine
    if drift == 'target': states['extruder2']['target'] = float('nan')
    elif drift == 'target_limit': states['extruder2']['target'] = 350.
    elif drift == 'bed': del objects['heater_bed']
    elif drift == 'fan': del objects['fan']
    elif drift == 'fan_value': states['fan']['speed'] = 255
    else: states['print_stats']['total_duration'] = -1.
    with pytest.raises(ValueError):
        material._execution_evidence()._recovery_execution_snapshot()
    assert objects['gcode'].scripts == []


def test_execution_capture_refuses_external_command(execution_snapshot_machine):
    from types import SimpleNamespace
    material, objects, states = execution_snapshot_machine
    objects['gcode'].get_mutex = lambda: SimpleNamespace(test=lambda: True)
    with pytest.raises(ValueError, match='G-code command'):
        material._execution_evidence()._queue_recovery_execution()
    assert getattr(material, '_pending_execution_snapshot', None) is None


def test_execution_sampling_does_not_enumerate_files(execution_snapshot_machine):
    material, objects, states = execution_snapshot_machine
    objects['virtual_sdcard'].get_file_list = lambda *args: pytest.fail('sampling enumerated files')
    assert material._execution_evidence()._queue_recovery_execution()
    objects['toolhead'].check_busy = lambda now: (105., 101., True)
    assert material._execution_evidence()._publish_recovery_execution()


def test_execution_sampler_publishes_once_per_boundary(execution_snapshot_machine, monkeypatch):
    material, objects, states = execution_snapshot_machine
    material._execution_stopped = False
    writes = []
    original = material._write_recovery_json
    def write(path, record):
        writes.append(record)
        original(path, record)
    monkeypatch.setattr(material._recovery_storage(), '_write_recovery_json', write)
    assert material._execution_evidence()._execution_tick(1.) == 2.
    assert material._pending_execution_snapshot is not None
    assert material._execution_evidence()._execution_tick(2.) == 3.
    assert not writes
    objects['toolhead'].check_busy = lambda now: (105., 101., True)
    material._execution_evidence()._execution_tick(3.)
    material._execution_evidence()._execution_tick(4.)
    assert len(writes) == 1
    assert material._pending_execution_snapshot is None


def test_execution_sampler_idle_does_not_read_evidence(execution_snapshot_machine, monkeypatch):
    material, objects, states = execution_snapshot_machine
    material._execution_stopped = False
    objects['virtual_sdcard'].active = False
    monkeypatch.setattr(material._recovery_storage(), '_recovery_read_bytes', lambda *args: pytest.fail('idle evidence read'))
    assert material._execution_evidence()._execution_tick(1.) == 2.


def test_execution_sampler_storage_failure_recovers(execution_snapshot_machine, monkeypatch):
    material, objects, states = execution_snapshot_machine
    material._execution_stopped = False
    material._execution_evidence()._execution_tick(1.)
    objects['toolhead'].check_busy = lambda now: (105., 101., True)
    original = material._write_recovery_json
    def fail(*args):
        raise OSError('storage unavailable')
    monkeypatch.setattr(material._recovery_storage(), '_write_recovery_json', fail)
    assert material._execution_evidence()._execution_tick(2.) == 3.
    assert material._execution_error == 'storage unavailable'
    assert material._pending_execution_snapshot is None
    monkeypatch.setattr(material._recovery_storage(), '_write_recovery_json', original)
    material._execution_evidence()._execution_tick(3.)
    objects['toolhead'].check_busy = lambda now: (106., 106., True)
    material._execution_evidence()._execution_tick(4.)
    assert material._execution_error == ''
    assert material._execution_last_boundary


def test_execution_timer_reuses_handle_and_stops(execution_snapshot_machine):
    material, objects, states = execution_snapshot_machine
    reactor = material.printer.get_reactor()
    registered, updated = [], []
    reactor.NEVER = float('inf')
    def register(callback, when):
        registered.append((callback, when))
        return 'timer-handle'
    reactor.register_timer = register
    reactor.update_timer = lambda handle, when: updated.append((handle, when))
    material._execution_ready()
    material._execution_ready()
    assert len(registered) == 1
    assert updated[0][0] == 'timer-handle'
    material._execution_evidence()._queue_recovery_execution()
    material._execution_stop()
    assert material._pending_execution_snapshot is None
    assert updated[-1] == ('timer-handle', reactor.NEVER)
    assert material._execution_evidence()._execution_tick(1.) == reactor.NEVER


def test_execution_snapshot_preserves_g92_and_mesh_coordinates(execution_snapshot_machine):
    material, objects, states = execution_snapshot_machine
    states['gcode_move']['extrude_factor'] = 1.5
    snapshot = material._execution_evidence()._recovery_execution_snapshot()
    # G92 base differs from homing origin; mesh further transforms machine Z.
    assert snapshot['parser_position'] == [11., 22., .3, 24.]
    assert snapshot['machine_position'] == [11., 22., .45, 24.]
    base = [snapshot['parser_position'][i] - snapshot['gcode_position'][i]
            * (snapshot['extrude_factor'] if i == 3 else 1.) for i in range(4)]
    assert base == pytest.approx([10., 20., .1, 6.])
    assert base != snapshot['homing_origin']


@pytest.mark.parametrize('field', ['parser_position', 'machine_position'])
def test_execution_capture_requires_full_coordinate_evidence(execution_snapshot_machine, field):
    material, objects, states = execution_snapshot_machine
    state = states['gcode_move' if field == 'parser_position' else 'toolhead']
    state['position'] = [0., 0., float('nan'), 0.]
    with pytest.raises(ValueError, match='G-code state'):
        material._execution_evidence()._recovery_execution_snapshot()


def test_recovery_reference_stages_use_bottom_z_then_xy(recovery_reference_machine):
    material, objects, states, calls, review, request = recovery_reference_machine
    stages = material._recovery_initial_stages(review)
    result = material._recovery_attempt.run(request, stages)
    assert calls[:5] == [*CHECKPOINT_CONTEXT, '_WMP_HOME_Z_BOTTOM', 'G28 X Y\nM400']
    assert calls[5:10] == ['BED_MESH_CLEAR', 'G90', 'M220 S100',
                          'SET_GCODE_OFFSET X=0 Y=0 Z=0 MOVE=0', 'G92 X11 Y22 Z300']
    assert calls[10:12] == ['G90\nSET_GCODE_OFFSET X=0 Y=0 Z=0 MOVE=0',
                          'ACTIVATE_EXTRUDER EXTRUDER=extruder2\nSAVE_VARIABLE VARIABLE=current_extruder VALUE=2']
    assert calls[12] == 'LOAD SAVED MESH'
    assert calls[13] == 'BED_MESH_OFFSET X=0 Y=0 ZFADE=0'
    assert calls[14:18] == ['SET_HEATER_TEMPERATURE HEATER=extruder2 TARGET=220.5',
                         'SET_HEATER_TEMPERATURE HEATER=heater_bed TARGET=55',
                         'M99106 S191.25', 'SET_FAN_SPEED FAN=auxiliary_fan SPEED=0.5']
    assert result['state'] == 'complete'
    assert all(stage['state'] == 'complete' for stage in result['stages'])


def test_recovery_preparation_accepts_native_toolhead_coordinates(recovery_reference_machine):
    material, objects, states, calls, review, request = recovery_reference_machine
    use_native_toolhead_coordinates(objects)
    result = material._recovery_attempt.run(request, material._recovery_initial_stages(review))
    assert result["state"] == "complete", result
    assert all(stage["state"] == "complete" for stage in result["stages"])


def test_recovery_preparation_accepts_native_tuple_calibration(recovery_reference_machine):
    material, objects, states, calls, review, request = recovery_reference_machine
    use_native_tuple_offsets(objects)
    result = material._recovery_attempt.run(request, material._recovery_initial_stages(review))
    assert result['state'] == 'complete'
    assert all(stage['state'] == 'complete' for stage in result['stages'])
    assert calls[:5] == [*CHECKPOINT_CONTEXT, '_WMP_HOME_Z_BOTTOM', 'G28 X Y\nM400']


@pytest.mark.parametrize('failure', ['context', 'bottom_z', 'home_xy', 'attachment', 'owner', 'session', 'loaded', 'service'])
def test_recovery_reference_failure_stops_later_motion(recovery_reference_machine, failure):
    material, objects, states, calls, review, request = recovery_reference_machine
    stages = material._recovery_initial_stages(review)
    original = objects['gcode'].run_script_from_command
    def dispatch(script):
        if failure == 'context' and script == CHECKPOINT_CONTEXT[0]:
            calls.append(script)
            return
        if failure == 'bottom_z' and script == '_WMP_HOME_Z_BOTTOM':
            calls.append(script)
            return
        if failure == 'home_xy' and script.startswith('G28'):
            calls.append(script)
            return
        original(script)
        if script == CHECKPOINT_CONTEXT[-1]:
            if failure == 'attachment':
                material._material_status()._attachment = lambda now: {'state': 'empty'}
            elif failure == 'owner':
                objects['AFC'] = object()
            elif failure == 'session':
                material.session_id = 'restarted'
            elif failure == 'loaded':
                material._filament_state()._sensor_filament_status = lambda now, include_identity=True: {'h2': {'state': 'empty'}}
            elif failure == 'service':
                material.filament_operation = {'state': 'running'}
    objects['gcode'].run_script_from_command = dispatch
    with pytest.raises(ValueError):
        material._recovery_attempt.run(request, stages)
    assert material._recovery_attempt.record['state'] == 'unknown'
    expected = 5 if failure == 'home_xy' else 4 if failure == 'bottom_z' else 3
    assert len(calls) == expected


@pytest.mark.parametrize('ignored', ['SET_HEATER_TEMPERATURE', 'M99106', 'SET_FAN_SPEED'])
def test_recovery_initial_stages_require_target_readback(recovery_reference_machine, ignored):
    material, objects, states, calls, review, request = recovery_reference_machine
    stages = material._recovery_initial_stages(review)
    states['extruder2']['target'] = 0.
    states['heater_bed']['target'] = 0.
    states['fan']['speed'] = states['fan_generic auxiliary_fan']['speed'] = 0.
    original = objects['gcode'].run_script_from_command
    def dispatch(script):
        if script.startswith(ignored):
            calls.append(script)
        else:
            original(script)
    objects['gcode'].run_script_from_command = dispatch
    with pytest.raises(ValueError, match='not confirmed'):
        material._recovery_attempt.run(request, stages)
    assert material._recovery_attempt.record['state'] == 'unknown'
    if ignored == 'SET_HEATER_TEMPERATURE':
        assert not any(call.startswith('M99106') for call in calls)


def test_recovery_target_acceptance_does_not_claim_temperature_ready(recovery_reference_machine):
    material, objects, states, calls, review, request = recovery_reference_machine
    stages = material._recovery_initial_stages(review)
    material._recovery_attempt.run(request, stages[:next(i for i, stage in enumerate(stages) if stage[0] == 'heating')])
    assert states['extruder2']['temperature'] == 25.
    assert states['extruder2']['target'] == 220.5
    assert not any(call.startswith(('M104', 'M109', 'M24')) for call in calls)


def test_recovery_wait_requires_stable_temperatures_and_reports_progress(recovery_reference_machine):
    material, objects, states, calls, review, request = recovery_reference_machine
    material._recovery_attempt.run(request, material._recovery_initial_stages(review))
    assert material.printer.monotonic() >= 3.5
    assert material._recovery_temperatures['extruder2'] == {'temperature': 220.5, 'target': 220.5}
    assert {'name': 'heating', 'state': 'complete'} in material._recovery_attempt.record['stages']


@pytest.mark.parametrize('failure', ['cancel', 'target', 'sensor', 'clock'])
def test_recovery_wait_stops_on_changed_state(recovery_reference_machine, failure):
    material, objects, states, calls, review, request = recovery_reference_machine
    cancelled = [False]
    warm = material.printer.pause
    def pause(when):
        warm(when)
        if failure == 'cancel':
            cancelled[0] = True
        elif failure == 'target':
            states['extruder2']['target'] = 210.
        elif failure == 'sensor':
            states['extruder2']['temperature'] = float('nan')
        elif failure == 'fault':
            objects['save_variables'].values['variables']['fail_flag'] = -3
        else:
            material.printer.monotonic = lambda: -1.
        return when
    material.printer.pause = pause
    stages = material._recovery_initial_stages(review, cancelled=lambda: cancelled[0])
    stages.append(('must_not_run', lambda: calls.append('unsafe continuation'), lambda: True))
    with pytest.raises(ValueError):
        material._recovery_attempt.run(request, stages)
    assert material._recovery_attempt.record['state'] == 'unknown'
    assert 'unsafe continuation' not in calls


def test_recovery_wait_timeout_does_not_submit_commands(recovery_reference_machine):
    material, objects, states, calls, review, request = recovery_reference_machine
    clock = [1.]
    material.printer.monotonic = lambda: clock[0]
    material.printer.pause = lambda when: clock.__setitem__(0, when)
    with pytest.raises(ValueError, match='timeout'):
        material._recovery_motion()._wait_recovery_temperatures(review['execution'], lambda: None, lambda: False, timeout=1.)
    assert clock[0] == 2.
    assert calls == []


def test_recovery_wait_restarts_stability_after_temperature_excursion(recovery_reference_machine):
    material, objects, states, calls, review, request = recovery_reference_machine
    warm = material.printer.pause
    def pause(when):
        warm(when)
        if when == 2.5:
            states['extruder2']['temperature'] = 210.
        return when
    material.printer.pause = pause
    material._recovery_motion()._wait_recovery_temperatures(review['execution'], lambda: None, lambda: False)
    assert material.printer.monotonic() == 5.
    assert calls == []


@pytest.mark.parametrize('failure', ['cancel', 'heater_off', 'journal'])
def test_recovery_failure_cleans_heaters_without_resolving_outcome(recovery_reference_machine, failure):
    material, objects, states, calls, review, request = recovery_reference_machine
    stopped = [False]
    warm = material.printer.pause
    def pause(when):
        warm(when)
        stopped[0] = True
        if failure == 'fault':
            objects['save_variables'].values['variables']['fail_flag'] = -3
        return when
    material.printer.pause = pause
    original = objects['gcode'].run_script_from_command
    def dispatch(script):
        if failure == 'heater_off' and script == 'SET_HEATER_TEMPERATURE HEATER=extruder2 TARGET=0':
            calls.append(script)
            raise RuntimeError('heater off reply lost')
        original(script)
    objects['gcode'].run_script_from_command = dispatch
    persist = material._recovery_attempt.persist
    def write(record):
        if failure == 'journal' and 'cleanup' in record:
            raise OSError('cleanup receipt disk failed')
        persist(record)
    material._recovery_attempt.persist = write
    cancelled = lambda: stopped[0] and failure != 'fault'
    stages = material._recovery_initial_stages(review, cancelled)
    with pytest.raises(ValueError, match='stopped|fault state'):
        material._run_recovery_stages(request, review, stages, cancelled)
    assert states['heater_bed']['target'] == 0.
    assert not material._recovery_lifecycle()._recovery_attempt_unresolved()
    receipt = material._recovery_attempt_status()
    assert receipt['state'] == 'unknown'
    assert receipt['cleanup']['state'] == ('unknown' if failure == 'heater_off' else 'complete')
    if failure != 'heater_off':
        assert states['extruder2']['target'] == 0.
    assert all(call.startswith('SET_HEATER_TEMPERATURE') for call in calls[-2:])
    if failure != 'journal':
        material._restore_recovery_attempt()
        assert not material._recovery_lifecycle()._recovery_attempt_unresolved()


def test_recovery_cancel_before_heating_does_not_change_manual_targets(recovery_reference_machine):
    material, objects, states, calls, review, request = recovery_reference_machine
    result = material._run_recovery_stages(request, review, material._recovery_initial_stages(review), lambda: True)
    assert result['state'] == 'stopped'
    assert result['cleanup'] == {'state': 'complete', 'heaters': {}, 'error': ''}
    assert states['extruder2']['target'] == 220.5
    assert calls == []
    assert not material._recovery_lifecycle()._recovery_attempt_unresolved()


def test_recovery_cleanup_does_not_command_a_new_owner(recovery_reference_machine):
    material, objects, states, calls, review, request = recovery_reference_machine
    objects['AFC'] = object()
    result = material._recovery_lifecycle()._stop_recovery_heaters(review)
    assert result['state'] == 'unknown'
    assert not any(result['heaters'].values())
    assert calls == []


def test_recovery_selects_verified_physical_head_without_stock_retry(recovery_head_machine):
    material, objects, states, calls, context = recovery_head_machine
    assert material._recovery_motion()._recovery_select_head(2, context, lambda: None)
    assert material._attachment(1) == {'state': 'attached', 'head': 'h2'}
    assert calls.count('_UNLOCK_TOOL T=1 SERVICE=1') == 1
    assert calls.count('_LOCK_TOOL T=2 SERVICE=1 RECOVERY=1') == 1
    assert not any(cmd.startswith('_CHECK_CHANGE_TOOL ') for cmd in calls)
    assert not any(line.startswith(('LOCK', 'UNLOCK', '_CHANGE_TOOL', 'G28', 'G1 Z'))
                   for cmd in calls for line in cmd.splitlines())
    assert not any('VARIABLE=fail_flag' in cmd for cmd in calls)
    assert calls[-1].startswith('ACTIVATE_EXTRUDER EXTRUDER=extruder2')


@pytest.mark.parametrize('failure', ['bottom', 'axes', 'calibration', 'fault', 'attachment'])
def test_recovery_head_preconditions_prevent_commands(recovery_head_machine, failure):
    material, objects, states, calls, context = recovery_head_machine
    if failure == 'bottom': states['toolhead']['position'][2] = 349
    elif failure == 'axes': states['toolhead']['homed_axes'] = 'xy'
    elif failure == 'calibration': context['positions'][2] = [999, 330]
    elif failure == 'fault': states['save_variables']['variables']['fail_flag'] = -3
    else: states['custom_hall']['Raw'] = 4900
    with pytest.raises(ValueError):
        material._recovery_motion()._recovery_select_head(2, context, lambda: None)
    assert calls == []


@pytest.mark.parametrize('failure', ['dock', 'mount', 'activation'])
def test_recovery_head_failure_does_not_continue_or_retry(recovery_head_machine, failure):
    material, objects, states, calls, context = recovery_head_machine
    original = objects['gcode'].run_script_from_command
    def dispatch(script):
        if ((failure == 'dock' and script.startswith('_UNLOCK_TOOL ')) or
                (failure == 'mount' and script.startswith('_LOCK_TOOL '))):
            calls.append(script)
            raise ValueError('shared dock/mount verification failed')
        original(script)
        if failure == 'activation' and script.startswith('ACTIVATE_EXTRUDER'):
            states['toolhead']['extruder'] = 'extruder1'
    objects['gcode'].run_script_from_command = dispatch
    with pytest.raises(ValueError):
        material._recovery_motion()._recovery_select_head(2, context, lambda: None)
    expected = {'dock': '_UNLOCK_TOOL', 'mount': '_LOCK_TOOL', 'activation': 'ACTIVATE_EXTRUDER'}[failure]
    assert calls[-1].startswith(expected)
    assert sum(cmd.startswith('_UNLOCK_TOOL ') for cmd in calls) <= 1
    assert sum(cmd.startswith('_LOCK_TOOL ') for cmd in calls) <= 1


@pytest.mark.parametrize('initial', ['same', 'empty'])
def test_recovery_head_selection_same_or_empty_carriage(recovery_head_machine, initial):
    material, objects, states, calls, context = recovery_head_machine
    states['filament_switch_sensor docked1']['filament_detected'] = True
    if initial == 'same':
        states['filament_switch_sensor docked2']['filament_detected'] = False
    else:
        states['custom_hall']['Raw'] = 4900
        states['filament_switch_sensor sensor_b']['filament_detected'] = False
    context['attachment'] = material._attachment(1)
    assert material._recovery_motion()._recovery_select_head(2, context, lambda: None)
    assert not any(cmd.startswith('_UNLOCK_TOOL ') for cmd in calls)
    assert sum(cmd.startswith('_LOCK_TOOL ') for cmd in calls) == (initial == 'empty')
    if initial == 'same':
        assert not any('G1 ' in cmd for cmd in calls)


def test_recovery_fault_while_docking_prevents_unlock(recovery_head_machine):
    material, objects, states, calls, context = recovery_head_machine
    original = objects['gcode'].run_script_from_command
    def dispatch(script):
        original(script)
        if script.startswith('_UNLOCK_TOOL '):
            states['save_variables']['variables']['fail_flag'] = -3
    objects['gcode'].run_script_from_command = dispatch
    with pytest.raises(ValueError, match='fault state changed'):
        material._recovery_motion()._recovery_select_head(2, context, lambda: None)
    assert not any('ECHELON' in cmd for cmd in calls)
    assert states['save_variables']['variables']['fail_flag'] == -3


def test_recovery_runner_reconciles_intended_head_change_before_heating(recovery_reference_machine):
    material, objects, states, calls, review, request = recovery_reference_machine
    attachment = {'state': 'attached', 'head': 'h1'}
    material._material_status()._attachment = lambda now: dict(attachment)
    review['machine']['attachment'] = dict(attachment)
    def select(head, context, guard):
        receipt = material._recovery_attempt.record
        assert receipt['state'] == 'running'
        assert {'name': 'select_head', 'state': 'running'} in receipt['stages']
        assert head == 2 and context['attachment'] == attachment
        assert not any(cmd.startswith('SET_HEATER') for cmd in calls)
        guard()
        attachment.update(state='empty', head='')
        guard()  # Allowed only inside the explicitly owned selection sequence.
        attachment.update(state='attached', head='h2')
        states['toolhead']['extruder'] = 'extruder2'
        objects['save_variables'].values['variables']['current_extruder'] = 2
        guard()
        return True
    material._recovery_motion()._recovery_select_head = select
    material._run_recovery_stages(request, review, material._recovery_initial_stages(review))
    assert material._recovery_attempt.record['state'] == 'complete'
    assert any(cmd.startswith('SET_HEATER') for cmd in calls)


@pytest.mark.parametrize('failure', ['cancel', 'unconfirmed', 'exception'])
def test_recovery_selection_failure_blocks_heating_and_retains_attempt(recovery_reference_machine, failure):
    material, objects, states, calls, review, request = recovery_reference_machine
    cancelled = [False]
    def select(head, context, guard):
        if failure == 'cancel': cancelled[0] = True
        elif failure == 'fault': objects['save_variables'].values['variables']['fail_flag'] = -3
        elif failure == 'unconfirmed':
            material._material_status()._attachment = lambda now: {'state': 'unknown', 'head': ''}
            return True
        else:
            raise ValueError('coupling failed')
        guard()
    material._recovery_motion()._recovery_select_head = select
    stages = material._recovery_initial_stages(review, lambda: cancelled[0])
    with pytest.raises(ValueError):
        material._run_recovery_stages(request, review, stages, lambda: cancelled[0])
    assert material._recovery_attempt.record['state'] == 'unknown'
    assert {'name': 'select_head', 'state': 'running'} in material._recovery_attempt.record['stages']
    assert not any(cmd.startswith('SET_HEATER') for cmd in calls)
    assert material._recovery_attempt.record['cleanup'] == {'state': 'complete', 'heaters': {}, 'error': ''}


@pytest.mark.parametrize('fault', ['ignored', 'z', 'e', 'busy', 'cancel'])
def test_recovery_purge_travel_failure_stops_and_cleans_heaters(recovery_reference_machine, fault):
    material, objects, states, calls, review, request = recovery_reference_machine
    cancelled = [False]
    original = objects['gcode'].run_script_from_command
    def dispatch(script):
        moving = script.startswith('G1 X-13 Y')
        if moving and fault == 'ignored': calls.append(script)
        else: original(script)
        if moving:
            if fault == 'z': states['toolhead']['position'][2] -= 1.
            elif fault == 'e': states['toolhead']['position'][3] += 1.
            elif fault == 'busy': objects['toolhead'].check_busy = lambda now: (105., 104., True)
            elif fault == 'cancel': cancelled[0] = True
    objects['gcode'].run_script_from_command = dispatch
    stages = material._recovery_initial_stages(review, lambda: cancelled[0])
    with pytest.raises(ValueError):
        material._run_recovery_stages(request, review, stages, lambda: cancelled[0])
    assert material._recovery_attempt.record['state'] == 'unknown'
    assert sum(cmd.startswith('G1 X-13 Y') for cmd in calls) == 1
    assert states['extruder2']['target'] == states['heater_bed']['target'] == 0.


@pytest.mark.parametrize('points', [[], [[0., 0.], [999., 80.]], [[-13., float('nan')]], [[True, 80.]]])
def test_recovery_xy_validates_entire_route_before_setup(recovery_reference_machine, points):
    material, objects, states, calls, review, request = recovery_reference_machine
    states['toolhead']['position'][2] = 300.
    states['wmp_recovery'].update(z_reference_valid=True, homing=False)
    with pytest.raises(ValueError, match='path exceeds'):
        material._recovery_motion()._recovery_bottom_xy(points, lambda: None)
    assert calls == []


def test_recovery_prime_uses_configured_amount_and_head_limit(recovery_reference_machine):
    material, objects, states, calls, review, request = recovery_reference_machine
    material.recovery_purge_mm = 60.
    states['configfile']['settings']['extruder2']['max_extrude_only_distance'] = 20.
    material._run_recovery_stages(request, review, material._recovery_initial_stages(review))
    assert [cmd for cmd in calls if cmd.startswith('G1 E')] == ['G1 E20 F400\nM400'] * 3
    assert states['toolhead']['position'] == [11., 22., .45, 84.]
    assert {'name': 'prime', 'state': 'complete'} in material._recovery_attempt.record['stages']


@pytest.mark.parametrize('fault', ['cold', 'ignored', 'lost_reply', 'z', 'target', 'cancel'])
def test_recovery_prime_failure_is_not_repeated(recovery_reference_machine, fault):
    material, objects, states, calls, review, request = recovery_reference_machine
    cancelled = [False]
    original = objects['gcode'].run_script_from_command
    def dispatch(script):
        extruding = script.startswith('G1 E')
        if extruding and fault == 'ignored': calls.append(script)
        else: original(script)
        if fault == 'cold' and script == 'G1 X-13 Y80 F12000\nM400':
            states['extruder2']['can_extrude'] = False
        if extruding:
            if fault == 'lost_reply': raise ValueError('lost reply after extrusion')
            if fault == 'z': states['toolhead']['position'][2] -= 1.
            if fault == 'target': states['extruder2']['target'] -= 10.
            if fault == 'cancel': cancelled[0] = True
    objects['gcode'].run_script_from_command = dispatch
    stages = material._recovery_initial_stages(review, lambda: cancelled[0])
    with pytest.raises(ValueError):
        material._run_recovery_stages(request, review, stages, lambda: cancelled[0])
    assert sum(cmd.startswith('G1 E') for cmd in calls) == (0 if fault == 'cold' else 1)
    assert material._recovery_attempt.record['state'] == 'unknown'
    assert states['extruder2']['target'] == states['heater_bed']['target'] == 0.


def test_recovery_wipe_uses_saved_position_and_speed_without_extruding(recovery_reference_machine):
    from types import SimpleNamespace
    material, objects, states, calls, review, request = recovery_reference_machine
    objects['save_variables'].values['variables']['wipe_position'] = [-12., 230.]
    objects['gcode_macro WIPE_NOZZLE'] = SimpleNamespace(get_status=lambda now: {'wipe_speed': 6000.})
    material._run_recovery_stages(request, review, material._recovery_initial_stages(review))
    wipe_moves = [cmd for cmd in calls if cmd.startswith('G1 X-12') and 'F6000' in cmd]
    assert wipe_moves == ['G1 X-12 Y80 F6000\nM400'] + [
        'G1 X-12 Y230 F6000\nM400', 'G1 X-12 Y265 F6000\nM400'] * 4
    assert states['toolhead']['position'] == [11., 22., .45, 74.]
    assert {'name': 'wipe', 'state': 'complete'} in material._recovery_attempt.record['stages']
    assert not any(cmd.startswith('WIPE_NOZZLE') for cmd in calls)


@pytest.mark.parametrize('fault', ['ignored', 'cancel', 'calibration'])
def test_recovery_wipe_failure_retains_prime_and_stops(recovery_reference_machine, fault):
    material, objects, states, calls, review, request = recovery_reference_machine
    original = objects['gcode'].run_script_from_command
    cancelled = [False]
    def dispatch(script):
        wiping = script == 'G1 X-13 Y240 F12000\nM400'
        if wiping and fault == 'ignored': calls.append(script)
        else: original(script)
        if wiping:
            if fault == 'cancel': cancelled[0] = True
            if fault == 'calibration': objects['save_variables'].values['variables']['wipe_position'] = [-12., 240.]
    objects['gcode'].run_script_from_command = dispatch
    with pytest.raises(ValueError):
        material._run_recovery_stages(request, review,
            material._recovery_initial_stages(review, lambda: cancelled[0]), lambda: cancelled[0])
    assert {'name': 'prime', 'state': 'complete'} in material._recovery_attempt.record['stages']
    assert material._recovery_attempt.record['state'] == 'unknown'
    assert states['toolhead']['position'][3] == 74.
    assert not any(cmd == 'G1 X-13 Y275 F12000\nM400' for cmd in calls)
    assert states['extruder2']['target'] == states['heater_bed']['target'] == 0.


@pytest.mark.parametrize('fault', ['ignored', 'xy', 'e', 'busy', 'cancel'])
def test_recovery_return_failure_prevents_continuation(recovery_reference_machine, fault):
    material, objects, states, calls, review, request = recovery_reference_machine
    original = objects['gcode'].run_script_from_command
    cancelled, loads = [False], [0]
    def dispatch(script):
        vertical = script.startswith('G1 Z')
        if vertical and fault == 'ignored': calls.append(script)
        else: original(script)
        if vertical:
            if fault == 'xy': states['toolhead']['position'][0] += 1.
            if fault == 'e': states['toolhead']['position'][3] += 1.
            if fault == 'busy': objects['toolhead'].check_busy = lambda now: (105., 104., True)
            if fault == 'cancel': cancelled[0] = True
    objects['gcode'].run_script_from_command = dispatch
    evidence = material._execution_evidence()
    load_mesh = evidence._load_checkpoint_mesh
    def counted_load(mesh, saved):
        load_mesh(mesh, saved)
        loads[0] += 1
        if fault == 'mesh' and loads[0] == 2:
            objects['bed_mesh'].fade_target = .01
    evidence._load_checkpoint_mesh = counted_load
    with pytest.raises(ValueError):
        material._run_recovery_stages(request, review,
            material._recovery_initial_stages(review, lambda: cancelled[0]), lambda: cancelled[0])
    assert material._recovery_attempt.record['state'] == 'unknown'
    assert sum(cmd.startswith('G1 Z') for cmd in calls) == 1
    assert sum(cmd.startswith('G1 E') for cmd in calls) == 2
    assert states['extruder2']['target'] == states['heater_bed']['target'] == 0.
    assert not any(cmd.startswith(('M24', 'M9924', 'RESUME')) for cmd in calls)
    assert loads[0] == (2 if fault == 'mesh' else 1)


def test_recovery_return_xy_precedes_vertical_and_mesh(recovery_reference_machine):
    material, objects, states, calls, review, request = recovery_reference_machine
    material._run_recovery_stages(request, review, material._recovery_initial_stages(review))
    vertical = next(i for i, cmd in enumerate(calls) if cmd.startswith('G1 Z'))
    xy = calls.index('G1 X11 Y22 F12000\nM400')
    final_mesh = max(i for i, cmd in enumerate(calls) if cmd == 'LOAD SAVED MESH')
    assert xy < vertical < final_mesh
    assert states['toolhead']['position'][:3] == review['execution']['machine_position'][:3]
    assert states['toolhead']['position'][3] == review['execution']['machine_position'][3] + 50.
    assert [item['name'] for item in material._recovery_attempt.record['stages'][-5:]] == [
        'return_xy', 'return_z', 'return_mesh', 'restore_parser', 'select_file']


@pytest.mark.parametrize('absolute,extrude', [(True, True), (True, False), (False, True), (False, False)])
def test_recovery_chain_restores_parser_after_priming(recovery_reference_machine, absolute, extrude):
    material, objects, states, calls, review, request = recovery_reference_machine
    execution = review['execution']
    execution.update(absolute_coordinates=absolute, absolute_extrude=extrude,
                     speed=12000., speed_factor=.8, extrude_factor=1.5)
    material._run_recovery_stages(request, review, material._recovery_initial_stages(review))
    parser = states['gcode_move']
    for name in ('gcode_position', 'homing_origin', 'speed', 'speed_factor', 'extrude_factor'):
        assert parser[name] == pytest.approx(execution[name])
    assert parser['absolute_coordinates'] is absolute
    assert parser['absolute_extrude'] is extrude
    assert parser['position'][:3] == pytest.approx(execution['parser_position'][:3])
    assert parser['position'][3] == states['toolhead']['position'][3] == 74.
    assert {'name': 'restore_parser', 'state': 'complete'} in material._recovery_attempt.record['stages']
    assert not any(cmd.startswith(('M24', 'M9924', 'RESUME')) for cmd in calls)


@pytest.mark.parametrize('fault', ['ignored', 'cancel'])
def test_recovery_parser_stage_failure_preserves_hold(recovery_reference_machine, fault):
    material, objects, states, calls, review, request = recovery_reference_machine
    original = objects['gcode'].run_script_from_command
    cancelled = [False]
    def dispatch(script):
        restoring = any(s['name'] == 'restore_parser' and s['state'] == 'running'
                        for s in material._recovery_attempt.record['stages'])
        if restoring and script.startswith('G92') and fault == 'ignored': calls.append(script)
        else: original(script)
        if restoring and script.startswith('SET_GCODE_OFFSET'):
            if fault == 'cancel': cancelled[0] = True
            if fault == 'stock_fault': objects['save_variables'].values['variables']['fail_flag'] = -3
    objects['gcode'].run_script_from_command = dispatch
    with pytest.raises(ValueError):
        material._run_recovery_stages(request, review,
            material._recovery_initial_stages(review, lambda: cancelled[0]), lambda: cancelled[0])
    assert material._recovery_attempt.record['state'] == 'unknown'
    assert {'name': 'restore_parser', 'state': 'running'} in material._recovery_attempt.record['stages']
    assert states['toolhead']['position'][3] == 74.
    assert states['extruder2']['target'] == states['heater_bed']['target'] == 0.
    if fault != 'ignored': assert not any(cmd.startswith('G1 F') for cmd in calls)


@pytest.mark.parametrize('failure', ['ignored_seek', 'lost_seek_reply', 'owner_after_load'])
def test_recovery_file_stage_failure_retains_attempt_without_start(recovery_reference_machine, failure):
    material, objects, states, calls, review, request = recovery_reference_machine
    sd = objects['virtual_sdcard']
    if failure == 'ignored_seek':
        sd.cmd_M26 = lambda command: None
    elif failure == 'lost_seek_reply':
        original = sd.cmd_M26
        def seek(command):
            original(command)
            raise RuntimeError('lost file seek reply')
        sd.cmd_M26 = seek
    else:
        original = sd._load_file
        def load(*args, **kwargs):
            original(*args, **kwargs)
            objects['AFC'] = object()
        sd._load_file = load
    with pytest.raises((ValueError, RuntimeError)):
        material._run_recovery_stages(request, review, material._recovery_initial_stages(review))
    receipt = material._recovery_attempt.record
    # After manager handoff, preserve the last owned journal rather than
    # rewriting it or cleaning the replacement owner's machine.
    assert receipt['state'] == ('running' if failure == 'owner_after_load' else 'unknown')
    if failure == 'owner_after_load': assert 'cleanup' not in receipt
    assert receipt['stages'][-1] == {'name': 'select_file', 'state': 'running'}
    assert {'name': 'restore_parser', 'state': 'complete'} in receipt['stages']
    assert sd.work_timer is None and not sd.is_active()
    assert not any(command.startswith(('M24', 'M9924', 'SDCARD_PRINT_FILE')) for command in calls)
    assert sum(command.startswith('G1 E25 ') for command in calls) == 2


def test_recovery_file_stage_records_seek_without_starting_worker(recovery_reference_machine):
    material, objects, states, calls, review, request = recovery_reference_machine
    material._run_recovery_stages(request, review, material._recovery_initial_stages(review))
    sd = objects['virtual_sdcard']
    assert material._recovery_attempt.record['stages'][-1] == {'name': 'select_file', 'state': 'complete'}
    assert sd.file_position == sd.current_file.tell() == review['execution']['file_position']
    assert sd.current_file.readline() == 'G1 X2\n'
    assert sd.work_timer is None and not sd.is_active()


def test_recovery_full_chain_restores_routes_accounting_and_exact_sd_line(recovery_continuation_machine):
    material, objects, states, calls, review, request, timers, body, mutex = recovery_continuation_machine
    saved = objects['save_variables'].values['variables']
    for i in range(4):
        saved['box_modify_t%d' % i] = saved['box_modify_t%d_backup' % i] = i
    stages = material._recovery_initial_stages(review, continue_print=True)
    result = material._run_recovery_stages(request, review, stages)
    assert result['state'] == 'complete'
    assert [s['name'] for s in result['stages'][-3:]] == ['restore_routes', 'accounting', 'start_file']
    assert [saved['box_modify_t%d' % i] for i in range(4)] == review['execution']['mapping']
    assert states['gcode_macro START_PRINT']['print_body_ready'] is True
    assert states['gcode_macro _WMP_RECOVERY_BEGIN']['active'] is False
    assert body == [] and timers[0].when == 0.
    mutex[0] = False
    timers[0].callback(material.printer.monotonic())
    assert body == ['G1 X2']
    stats = objects['print_stats'].get_status(material.printer.monotonic())
    assert stats['state'] == 'complete' and stats['total_duration'] == 541.5
    assert stats['print_duration'] == 500. and stats['filament_used'] == 123.


@pytest.mark.parametrize("source", ["default_frozen", "override"])
@pytest.mark.parametrize("fail_selection", [False, True])
def test_openace_recovery_prelude_does_not_dispatch_sd(
        recovery_continuation_machine, source, fail_selection):
    from types import SimpleNamespace as NS

    material, objects, states, calls, review, request, timers, body, mutex = recovery_continuation_machine
    execution = dict(review["execution"], openace_tool=7)
    execution["openace_map"] = {"source": source, "pairs": [[7, 13]]}
    command = 'OPENACE_JOB_MAP MAP="[[7,13]]"'  # The saved pairs, whatever their source.
    objects["openace"] = object()
    objects["print_stats"] = NS(state="printing", filename=execution["file"]["path"])
    sd = objects["virtual_sdcard"]
    sd.file_position = execution["file_position"]
    commands = []

    def dispatch(script):
        commands.append(script)
        assert not sd.is_active() and not sd.is_cmd_from_sd()
        if fail_selection and script == "T7":
            raise ValueError("openACE source unavailable")

    objects["gcode"].run_script_from_command = dispatch
    worker = material._recovery_worker()
    if fail_selection:
        with pytest.raises(ValueError, match="openACE source unavailable"):
            worker._restore_openace_route(execution, lambda: None)
    else:
        worker._restore_openace_route(execution, lambda: None)
    assert commands == [command, "T7"]
    assert sd.file_position == execution["file_position"]
    assert timers == [] and body == []


@pytest.mark.parametrize("map_fails_first", [False, True])
def test_openace_recovery_retries_selection_before_dispatching_saved_cursor(
        recovery_continuation_machine, map_fails_first):
    material, objects, states, calls, review, request, timers, body, mutex = recovery_continuation_machine
    execution = dict(review["execution"], openace_tool=7)
    material._recovery_select_file(execution, lambda: None)
    material._recovery_start_accounting(execution, lambda: None)
    execution["openace_map"] = {"source": "override", "pairs": [[7, 13]]}
    objects["openace"] = object()
    runner = material._recovery_attempt
    runner.record = {"state": "running", "request": request}
    runner.busy = True
    runner.persist = lambda record: None
    commands = []
    ready = False

    map_command = 'OPENACE_JOB_MAP MAP="[[7,13]]"'
    def dispatch(script):
        commands.append(script)
        if map_fails_first and script == map_command and len(commands) == 1:
            raise material.printer.command_error("openACE could not establish the map")
        if script == "T7" and not ready:
            raise material.printer.command_error("openACE slot is empty")

    objects["gcode"].run_script_from_command = dispatch
    checkpoint = dict(review["checkpoint"], route={"owner": "openace", "tool": 7, "map": execution["openace_map"]})
    material._recovery_queue_worker(execution, lambda: None, checkpoint=checkpoint)
    runner.record["state"] = "complete"
    material._recovery_pending_worker["armed"] = True
    mutex[0] = False
    timers[0].callback(1.)
    sd = objects["virtual_sdcard"]
    assert objects["print_stats"].state == "paused" and sd.work_timer is None
    assert material._recovery_attempt_status()["retry_saved_tool"] is True
    assert "retry_saved_tool" not in runner.record
    assert runner.record["continuation"]["error"] == (
        "openACE could not establish the map" if map_fails_first else "openACE slot is empty")
    assert not body and sd.file_position == execution["file_position"]
    assert sd.work_handler(2.) == material.printer.get_reactor().NEVER and not body
    mutex[0] = True
    worker = material._recovery_worker()
    # An impatient stock resume can queue the held worker. Explicit retry
    # cancels that timer and keeps the exact saved offset.
    sd.work_timer = timers[0]
    sd.file_position += 1
    for _ in range(2):
        with pytest.raises(ValueError, match="openACE slot is empty"):
            worker.cmd_RECOVERY_RETRY_TOOL(FakeCommand())
        assert sd.work_timer is None and sd.file_position == execution["file_position"]
    ready = True
    worker.cmd_RECOVERY_RETRY_TOOL(FakeCommand())
    expected = ([map_command, map_command, "T7", "T7", "T7"] if map_fails_first
                else [map_command, "T7", "T7", "T7", "T7"])
    assert commands == expected
    assert not body and sd.file_position == execution["file_position"]
    mutex[0] = False
    timers[-1].callback(3.)
    assert body == ["G1 X2"]


@pytest.mark.parametrize('ignored', ['box_modify_t0 VALUE=', 'box_modify_t0_backup',
                                    'VARIABLE=active VALUE=False', 'VARIABLE=print_body_ready VALUE=True'])
def test_recovery_route_readback_failure_prevents_worker(recovery_continuation_machine, ignored):
    material, objects, states, calls, review, request, timers, body, mutex = recovery_continuation_machine
    saved = objects['save_variables'].values['variables']
    saved['box_modify_t0'] = saved['box_modify_t0_backup'] = 0
    original = objects['gcode'].run_script_from_command
    objects['gcode'].run_script_from_command = lambda script: None if ignored in script else original(script)
    with pytest.raises(ValueError, match='not confirmed'):
        material._run_recovery_stages(request, review,
            material._recovery_initial_stages(review, continue_print=True))
    assert timers == [] and body == []
    assert material._recovery_attempt.record['state'] == 'unknown'
    assert states['extruder2']['target'] == 0.


@pytest.mark.parametrize('failure', ['activation', 'accounting_reply', 'stop_after_accounting'])
def test_recovery_final_handoff_failure_stops_owned_accounting(recovery_continuation_machine, failure):
    material, objects, states, calls, review, request, timers, body, mutex = recovery_continuation_machine
    reactor = material.printer.get_reactor()
    cancelled = lambda: False
    if failure == 'activation':
        original = reactor.update_timer
        def update(timer, when):
            original(timer, when)
            raise RuntimeError('lost activation reply')
        reactor.update_timer = update
    elif failure == 'accounting_reply':
        original = objects['print_stats'].note_start
        def start():
            original()
            raise RuntimeError('lost accounting reply')
        objects['print_stats'].note_start = start
    else:
        cancelled = lambda: any(stage['name'] == 'accounting' and stage['state'] == 'complete'
            for stage in (material._recovery_attempt.record or {}).get('stages', []))
    stages = material._recovery_initial_stages(review, cancelled, continue_print=True)
    if failure == 'stop_after_accounting':
        material._run_recovery_stages(request, review, stages, cancelled)
    else:
        with pytest.raises(RuntimeError): material._run_recovery_stages(request, review, stages, cancelled)
    assert objects['print_stats'].state == 'cancelled'
    assert objects['virtual_sdcard'].work_timer is None
    assert states['extruder2']['target'] == states['heater_bed']['target'] == 0.
    assert material._recovery_attempt.record['state'] in ('unknown', 'stopped')
    mutex[0] = False
    for timer in timers: timer.callback(reactor.monotonic())
    assert body == []


def test_recovery_accounting_cleanup_does_not_cancel_changed_job(recovery_continuation_machine):
    material, objects, states, calls, review, request, timers, body, mutex = recovery_continuation_machine
    stats = objects['print_stats']
    original = stats.note_start
    def start():
        original()
        stats.filename = 'another-job.gcode'
        raise RuntimeError('context changed during accounting')
    stats.note_start = start
    cancelled = []
    stats.note_cancel = lambda: cancelled.append(True)
    with pytest.raises(RuntimeError):
        material._run_recovery_stages(request, review,
            material._recovery_initial_stages(review, continue_print=True))
    assert cancelled == [] and stats.filename == 'another-job.gcode'
    assert material._recovery_attempt.record['cleanup']['state'] == 'unknown'
    assert timers == [] and body == []


@pytest.mark.parametrize('failure', ['command', 'unexpected'])
def test_recovered_worker_error_never_runs_stock_cancel_motion(recovery_continuation_machine, failure):
    material, objects, states, calls, review, request, timers, body, mutex = recovery_continuation_machine
    sd = objects['virtual_sdcard']
    original_template = sd.on_error_gcode
    def dispatch(line):
        body.append(line)
        if line == 'G1 X2':
            if failure == 'command': raise ValueError('injected command error')
            raise RuntimeError('unexpected dispatch failure')
    objects['gcode'].run_script = dispatch
    material._run_recovery_stages(request, review,
        material._recovery_initial_stages(review, continue_print=True))
    mutex[0] = False
    timers[0].callback(material.printer.monotonic())
    assert body.count('G1 X2') == 1 and 'CANCEL_PRINT' not in body
    assert 'TURN_OFF_HEATERS' in body
    assert sd.on_error_gcode is original_template
    assert sd.file_position == review['execution']['file_position']
    assert material._recovery_attempt.record['state'] == 'unknown'
    assert material._recovery_attempt.record['continuation']['state'] == 'unknown'
    assert not material._recovery_lifecycle()._recovery_attempt_unresolved()


def test_recovered_worker_intentional_pause_is_not_dispatch_failure(recovery_continuation_machine):
    material, objects, states, calls, review, request, timers, body, mutex = recovery_continuation_machine
    sd = objects['virtual_sdcard']
    def dispatch(line):
        body.append(line)
        sd.must_pause_work = True
    objects['gcode'].run_script = dispatch
    material._run_recovery_stages(request, review,
        material._recovery_initial_stages(review, continue_print=True))
    mutex[0] = False
    timers[0].callback(material.printer.monotonic())
    assert body == ['G1 X2']
    assert material._recovery_attempt.record['state'] == 'complete'
    assert material._recovery_attempt.record['continuation']['state'] == 'paused'
    assert objects['print_stats'].state == 'paused'


@pytest.mark.parametrize('position,allowed', [(300., True), (305., False)])
def test_recovery_xy_uses_endstop_not_axis_maximum(recovery_reference_machine, position, allowed):
    material, objects, states, calls, review, request = recovery_reference_machine
    states['toolhead']['position'][2] = position
    states['toolhead']['homed_axes'] = 'xyz'
    states['wmp_recovery'].update(z_reference_valid=True, homing=False)
    if allowed:
        result = material._recovery_motion()._recovery_bottom_xy([[-13., 80.]], lambda: None)
        assert result[2] == 300.
    else:
        with pytest.raises(ValueError, match='bottom reference'):
            material._recovery_motion()._recovery_bottom_xy([[-13., 80.]], lambda: None)
        assert calls == []


@pytest.mark.parametrize('setting', [None, True, float('nan'), 306., -6.])
def test_recovery_invalid_endstop_refused_before_any_stage(recovery_reference_machine, setting):
    material, objects, states, calls, review, request = recovery_reference_machine
    states['configfile']['settings']['stepper_z']['position_endstop'] = setting
    with pytest.raises(ValueError, match='bottom endstop'):
        material._recovery_initial_stages(review)
    assert calls == []


def test_recovery_endstop_change_during_preparation_stops_chain(recovery_reference_machine):
    material, objects, states, calls, review, request = recovery_reference_machine
    stages = material._recovery_initial_stages(review)
    original = objects['gcode'].run_script_from_command
    def dispatch(script):
        original(script)
        if script == '_WMP_HOME_Z_BOTTOM':
            states['configfile']['settings']['stepper_z']['position_endstop'] = 301.
    objects['gcode'].run_script_from_command = dispatch
    with pytest.raises(ValueError, match='endstop changed'):
        material._run_recovery_stages(request, review, stages)
    assert calls == [*CHECKPOINT_CONTEXT, '_WMP_HOME_Z_BOTTOM',
                     'SET_GCODE_VARIABLE MACRO=_WMP_RECOVERY_BEGIN VARIABLE=active VALUE=False']
    assert states['gcode_macro _WMP_RECOVERY_BEGIN']['active'] is False


def test_recovery_wrong_bottom_position_prevents_xy_homing(recovery_reference_machine):
    material, objects, states, calls, review, request = recovery_reference_machine
    original = objects['gcode'].run_script_from_command
    def dispatch(script):
        original(script)
        if script == '_WMP_HOME_Z_BOTTOM':
            states['toolhead']['position'][2] = 305.
    objects['gcode'].run_script_from_command = dispatch
    with pytest.raises(ValueError, match='not confirmed: bottom_z'):
        material._run_recovery_stages(request, review, material._recovery_initial_stages(review))
    assert calls == [*CHECKPOINT_CONTEXT, '_WMP_HOME_Z_BOTTOM',
                     'SET_GCODE_VARIABLE MACRO=_WMP_RECOVERY_BEGIN VARIABLE=active VALUE=False']
    assert states['gcode_macro _WMP_RECOVERY_BEGIN']['active'] is False


def test_recovery_continuation_refuses_unsupported_queue_before_preparation(recovery_continuation_machine):
    material, objects, states, calls, review, request, timers, body, mutex = recovery_continuation_machine
    del objects['toolhead'].lookahead
    with pytest.raises(ValueError, match='supported deposition observer'):
        material._recovery_initial_stages(review, continue_print=True)
    assert calls == [] and timers == [] and body == []


def test_recovered_pause_resume_error_retains_managed_cleanup(recovery_continuation_machine):
    material, objects, states, calls, review, request, timers, body, mutex = recovery_continuation_machine
    sd = objects['virtual_sdcard']
    reactor = material.printer.get_reactor()
    material._run_recovery_stages(request, review,
        material._recovery_initial_stages(review, continue_print=True))
    # Pause while the retained vendor worker yields after reading, before it
    # dispatches the first remaining line. Resume must execute that line once.
    old_pause = reactor.pause
    def pause_before_dispatch(when):
        sd.must_pause_work = True
        return old_pause(when)
    reactor.pause = pause_before_dispatch
    mutex[0] = False
    timers[0].callback(reactor.monotonic())
    assert body == [] and objects['print_stats'].state == 'paused'
    assert material._recovery_attempt.record['continuation']['state'] == 'paused'
    reactor.pause = old_pause
    def fail_command(line):
        body.append(line)
        if line == 'G1 X2':
            raise ValueError('command failure after later Resume')
    objects['gcode'].run_script = fail_command
    sd.do_resume()  # Same native entry used by pause_resume and M24.
    timers[-1].callback(reactor.monotonic())
    assert body.count('G1 X2') == 1
    assert 'CANCEL_PRINT' not in body
    assert 'TURN_OFF_HEATERS' in body
    assert material._recovery_attempt.record['continuation']['state'] == 'unknown'


def test_recovered_repeated_resume_keeps_accounting_and_releases_owner(paused_recovery_worker):
    fixture, original, pause_before_dispatch = paused_recovery_worker
    material, objects, states, calls, review, request, timers, body, mutex = fixture
    sd, reactor = objects['virtual_sdcard'], material.printer.get_reactor()
    preparation = list(calls)
    old_pause = reactor.pause
    reactor.pause = pause_before_dispatch
    sd.do_resume()
    timers[-1].callback(reactor.monotonic())
    assert body == [] and material._recovery_attempt.record['continuation']['state'] == 'paused'
    reactor.pause = old_pause
    sd.do_resume()
    timers[-1].callback(reactor.monotonic())
    assert body == ['G1 X2'] and calls == preparation
    assert material._recovery_attempt.record['continuation']['state'] == 'complete'
    assert sd.work_handler is original and material._recovery_paused_worker is None
    stats = objects['print_stats'].get_status(reactor.monotonic())
    assert stats['filament_used'] == 123. and stats['print_duration'] == 500.


@pytest.mark.parametrize('change', ['session', 'owner', 'file'])
def test_recovered_resume_rejects_changed_binding_before_dispatch(paused_recovery_worker, change):
    fixture, original, pause_before_dispatch = paused_recovery_worker
    material, objects, states, calls, review, request, timers, body, mutex = fixture
    sd = objects['virtual_sdcard']
    if change == 'session': material.session_id = 'another-session'
    elif change == 'owner': objects['openace'] = object()
    else: objects['print_stats'].filename = 'another.gcode'
    with pytest.raises(ValueError, match='no longer owns'):
        material.cmd_CHECK_RESUME(FakeCommand())
    sd.do_resume()  # A direct native caller also cannot dispatch the SD body.
    timers[-1].callback(material.printer.monotonic())
    assert 'G1 X2' not in body and 'CANCEL_PRINT' not in body
    assert material._recovery_attempt.record['state'] == 'unknown'


def test_recovered_pause_reset_restores_only_owned_handler(paused_recovery_worker):
    fixture, original, pause_before_dispatch = paused_recovery_worker
    material, objects, states, calls, review, request, timers, body, mutex = fixture
    material._filament_checks = {}
    material._clear_filament_checks()
    assert objects['virtual_sdcard'].work_handler is original
    assert material._recovery_paused_worker is None and body == []
