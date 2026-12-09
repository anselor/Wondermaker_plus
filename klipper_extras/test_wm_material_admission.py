"""WMMaterial tests: execution boundaries, alternate owners, stock ini adoption, status publication, admission and profile repair.
Fixtures and fakes come from test_wm_material.py."""
import json
import os
from pathlib import Path
import pytest
from wm_material import WMMaterial
from test_wm_material import *  # noqa: F401,F403


def test_execution_sampler_distinguishes_busy_commands_from_unscheduled_motion(execution_snapshot_machine):
    """Continuous printing can expose no capturable boundary to the timer.

    Preserve both refusal reasons without flushing lookahead or presenting a
    queued parser position as completed physical execution.
    """
    from types import SimpleNamespace
    material, objects, states = execution_snapshot_machine
    material._execution_stopped = False
    busy = [True]
    objects['gcode'].get_mutex = lambda: SimpleNamespace(test=lambda: busy[0])
    for now in (1., 2., 3.):
        assert material._execution_evidence()._execution_tick(now) == now + 1.
        assert material._execution_state == 'command_busy'
        assert getattr(material, '_pending_execution_snapshot', None) is None
    busy[0] = False
    objects['toolhead'].check_busy = lambda now: (105., 101., False)
    material._execution_evidence()._execution_tick(4.)
    assert material._execution_state == 'refused'
    assert material._execution_error == 'Checkpoint motion has not reached a scheduled boundary'
    assert material._pending_execution_snapshot is None
    objects['toolhead'].check_busy = lambda now: (105., 101., True)
    material._execution_evidence()._execution_tick(5.)
    assert material._execution_state == 'waiting_motion' and material._execution_error == ''
    objects['toolhead'].check_busy = lambda now: (106., 106., True)
    material._execution_evidence()._execution_tick(6.)
    assert material._execution_last_boundary is not None


def test_execution_completed_sd_boundary_waits_for_retained_move_timing(execution_queued_boundary):
    import ast
    from pathlib import Path
    from types import SimpleNamespace as NS
    material, objects, states, tail = execution_queued_boundary
    boundary = material._execution_sd_boundary()
    assert boundary is not None
    material._execution_command_completed(boundary)
    candidate = material._pending_execution_snapshot
    assert candidate['file_position'] == 6  # Successful command, before SD increments its cursor.
    assert candidate['scheduled_print_time'] is None
    assert not material._execution_evidence()._publish_recovery_execution()
    assert len(tail.timing_callbacks) == 1
    states['gcode_move']['gcode_position'][0] = 99.
    # Run the retained scheduling method; it invokes callbacks at move end.
    path = Path(__file__).resolve().parents[1] / 'analysis/fw_1.1.13_payload/root/home/t13dp/klipper/klippy/toolhead.py'
    tree = ast.parse(path.read_text())
    cls = next(n for n in tree.body if isinstance(n, ast.ClassDef) and n.name == 'ToolHead')
    node = next(n for n in cls.body if isinstance(n, ast.FunctionDef) and n.name == '_process_moves')
    namespace = {}
    exec(compile(ast.Module(body=[node], type_ignores=[]), str(path), 'exec'), namespace)
    scheduler = NS(special_queuing_state='', print_time=100., kin_flush_delay=0.,
        note_mcu_movequeue_activity=lambda *args, **kwargs: None,
        _advance_move_time=lambda when: None)
    namespace['_process_moves'](scheduler, [tail])
    assert candidate['scheduled_print_time'] == 104.
    assert candidate['gcode_position'][0] == 1.  # Later parser state never overwrites captured state.
    sd = objects['virtual_sdcard']; sd.file_position = 6; sd.from_sd = False
    objects['toolhead'].check_busy = lambda now: (106., 103., False)
    assert not material._execution_evidence()._publish_recovery_execution()
    objects['toolhead'].check_busy = lambda now: (106., 104., False)
    assert material._execution_evidence()._publish_recovery_execution()
    assert material._pending_execution_snapshot is None
    tail.timing_callbacks[0](107.)  # A late duplicate cannot alter published evidence.
    assert candidate['scheduled_print_time'] == 104.
    assert objects['gcode'].scripts == []


@pytest.mark.parametrize('drift', ['session', 'stop', 'replacement', 'invalid-clock'])
def test_execution_tail_callback_cannot_revive_invalid_candidate(execution_queued_boundary, drift):
    material, objects, states, tail = execution_queued_boundary
    material._execution_command_completed(material._execution_sd_boundary())
    old = material._pending_execution_snapshot
    if drift == 'session': material.session_id = 'new-session'
    elif drift == 'stop': material._execution_stop()
    elif drift == 'replacement': material._pending_execution_snapshot = dict(old)
    tail.timing_callbacks[0](float('nan') if drift == 'invalid-clock' else 104.)
    assert old['scheduled_print_time'] is None
    if drift == 'invalid-clock':
        assert material._pending_execution_snapshot is None
        assert material._execution_error == 'Invalid recovery move scheduling time'


@pytest.mark.parametrize('drift', ['file', 'position', 'next', 'session', 'busy'])
def test_execution_successful_command_still_requires_original_sd_binding(execution_queued_boundary, drift):
    from types import SimpleNamespace
    material, objects, states, tail = execution_queued_boundary
    boundary = material._execution_sd_boundary()
    sd = objects['virtual_sdcard']
    if drift == 'file': sd.current_file = SimpleNamespace(closed=False)
    elif drift == 'position': sd.file_position = 1
    elif drift == 'next': sd.next_file_position = 7
    elif drift == 'session': material.session_id = 'new'
    else: objects['gcode'].get_mutex = lambda: SimpleNamespace(test=lambda: True)
    material._execution_command_completed(boundary)
    assert material._pending_execution_snapshot is None
    assert tail.timing_callbacks == []


@pytest.mark.parametrize('fails', [False, True])
@pytest.mark.parametrize('owner', ['standalone', 'openace', 'AFC'])
def test_sd_observer_runs_only_after_retained_script_success(legacy_cancel_routes, fails, owner):
    import ast
    from pathlib import Path
    fixture, binding, cleanup, handlers, forwarded = legacy_cancel_routes
    material, objects, states, calls, review, request, timers, body, locked = fixture
    # Reinstall around the retained dispatcher, not the earlier fixture stub.
    gcode = objects['gcode']
    path = Path(__file__).resolve().parents[1] / 'analysis/fw_1.1.13_payload/root/home/t13dp/klipper/klippy/gcode.py'
    cls = next(n for n in ast.parse(path.read_text()).body if isinstance(n, ast.ClassDef) and n.name == 'GCodeDispatch')
    method = next(n for n in cls.body if isinstance(n, ast.FunctionDef) and n.name == 'run_script')
    namespace = {}
    exec(compile(ast.Module(body=[method], type_ignores=[]), str(path), 'exec'), namespace)
    events = []
    locked[0] = False
    gcode.mutex = gcode.get_mutex()
    def process(lines, need_ack):
        assert locked[0]
        events.append('dispatch')
        if fails: raise ValueError('command failed')
    gcode._process_commands = process
    gcode.run_script = lambda script: namespace['run_script'](gcode, script)
    del material._cancel_script_wrapper
    material._cancel_routes_ready()
    if owner != 'standalone':
        objects[owner] = object()
    token = object()
    material._execution_evidence()._execution_sd_boundary = lambda: token
    def observe(boundary):
        assert boundary is token and not locked[0]
        events.append('completed')
    material._execution_evidence()._execution_command_completed = observe
    if fails:
        with pytest.raises(ValueError, match='command failed'): gcode.run_script('G1 X10')
    else: gcode.run_script('G1 X10')
    assert events == (['dispatch'] if fails or owner == 'AFC' else ['dispatch', 'completed'])


def test_afc_owner_refuses_standalone_print_before_submission(print_material):
    material, objects, request, path = print_material
    objects['AFC'] = object()
    with pytest.raises(ValueError, match='ownership changed'):
        material.cmd_START_PRINT(start_command(request))
    assert objects['gcode'].scripts == []
    assert material.print_submission['state'] == 'refused'


@pytest.mark.parametrize('action', ['edit', 'confirm'])
def test_afc_owner_preserves_standalone_filament_metadata(filament_check, action):
    material, sensor, command = filament_check
    before = Path(material.profile_path).read_bytes()
    original = material.printer.lookup_object
    material.printer.lookup_object = lambda name, default=None: object() if name == 'AFC' else original(name, default)
    with pytest.raises(ValueError, match='owns filament'):
        if action == 'edit':
            material.cmd_SET_FILAMENT(profile_command(material))
        else:
            material.cmd_CONFIRM_FILAMENT(command)
    assert Path(material.profile_path).read_bytes() == before
    assert not material._filament_checks


def test_afc_cannot_reuse_standalone_pause_for_resume_or_editor(paused_origin_material):
    import copy
    material, objects, state = paused_origin_material
    saved = copy.deepcopy(objects['gcode_move'].saved_states)
    objects['AFC'] = object()
    assert material._paused_filament_status(1).get('available') is not True
    with pytest.raises(ValueError, match='owns paused filament'):
        material.cmd_PREPARE_RESUME_E(FakeCommand())
    assert state['paused'] is True and state['job'] == 'paused'
    assert objects['gcode_move'].saved_states == saved


@pytest.mark.parametrize('queued_change', [None, 'head', 'cleared', 'paused', 'disabled'])
@pytest.mark.parametrize('sensor_name', ['filament0', 'path_0'])
@pytest.mark.parametrize('job,paused,head,expected', [
    ('standby', False, 'h0', False), ('complete', False, 'h0', False),
    ('cancelled', False, 'h0', False), ('paused', True, 'h0', False),
    ('printing', False, 'h1', False), ('printing', False, 'h0', True),
    ('printing', False, 'unknown', False), ('standby', False, 'unknown', False),
    ('paused', True, 'unknown', False),
])
def test_vendor_runout_notification_only_for_active_required_head(sensor_name, job, paused, head, expected, queued_change):
    import importlib.util
    from pathlib import Path
    from types import SimpleNamespace
    from wm_material import WMMaterial
    path = Path(__file__).resolve().parents[1] / 'analysis/fw_1.1.13_payload/root/home/t13dp/klipper/klippy/extras/filament_switch_sensor.py'
    if not path.exists():
        pytest.skip('local vendor analysis source is not distributed')
    spec = importlib.util.spec_from_file_location('vendor_runout_notification', path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    errors, callbacks, pauses, scripts, info = [], [], [], [], []
    reactor = SimpleNamespace(monotonic=lambda: 10., NEVER=float('inf'), register_callback=callbacks.append, pause=lambda until: None)
    objects = {'print_stats': SimpleNamespace(get_status=lambda now: {'state': job}),
               'pause_resume': SimpleNamespace(get_status=lambda now: {'is_paused': paused}, send_pause_command=lambda: pauses.append('pause'))}
    printer = SimpleNamespace(lookup_object=lambda name, default=None: objects.get(name, default),
                              get_reactor=lambda: reactor)
    helper = module.RunoutHelper.__new__(module.RunoutHelper)
    helper.name, helper.printer, helper.reactor = sensor_name, printer, reactor
    helper.gcode = SimpleNamespace(_respond_error=errors.append, run_script=scripts.append, respond_info=info.append)
    objects['gcode'] = helper.gcode
    helper.runout_pause, helper.pause_delay, helper.event_delay = sensor_name.startswith("path_"), .5, 3.
    helper.filament_present, helper.sensor_enabled = True, True
    helper.min_event_systime = 0.
    helper.insert_gcode, helper.runout_gcode = None, SimpleNamespace(render=lambda: "")
    objects['filament_switch_sensor ' + sensor_name] = SimpleNamespace(runout_helper=helper)
    material = WMMaterial.__new__(WMMaterial)
    material.printer = printer
    material._material_status()._attachment = lambda now: ({'state': 'unknown', 'head': ''} if head == 'unknown'
                                       else {'state': 'attached', 'head': head})
    material._filament_state()._guard_filament_notifications()
    wrapper = helper._respond_runout_error
    material._filament_state()._guard_filament_notifications()
    assert helper._respond_runout_error is wrapper
    helper.note_filament_present(False)
    assert helper.filament_present is False
    assert errors == []
    assert bool(info) is (expected or (job == 'printing' and head == 'unknown'))
    if info and head == 'unknown':
        assert sensor_name in info[0] and 'attached head is unknown' in info[0]
    # Existing event dispatch remains intact; its macro owns pause admission.
    assert len(callbacks) == (1 if job == 'printing' else 0)
    helper.note_filament_present(False)
    assert errors == []
    assert len(info) == int(expected or (job == 'printing' and head == 'unknown'))

    if queued_change == 'head':
        material._material_status()._attachment = lambda now: {'state': 'attached', 'head': 'h3'}
    elif queued_change == 'cleared': helper.filament_present = True
    elif queued_change == 'disabled': helper.sensor_enabled = False
    elif queued_change == 'paused':
        objects['pause_resume'].get_status = lambda now: {'is_paused': True}
    for callback in callbacks:
        callback(10.)
    assert bool(pauses) is (expected and sensor_name.startswith('path_') and queued_change is None)
    assert any(script.startswith('PAUSE\n') for script in scripts) is bool(pauses)
    if callbacks:
        assert helper.min_event_systime == 13.  # suppressed callbacks must not stay locked at NEVER


@pytest.mark.parametrize('enabled,present,blocked', [
    (True, False, True), (True, None, False), (True, True, False),
    (False, False, False),
])
def test_resume_requires_active_head_path_clear(paused_origin_material, enabled, present, blocked):
    from types import SimpleNamespace
    material, objects, state = paused_origin_material
    objects['filament_switch_sensor filament2'].get_status(1)['filament_detected'] = True
    objects['filament_switch_sensor path_2'] = SimpleNamespace(
        get_status=lambda now: {'enabled': enabled, 'filament_detected': present})
    objects['filament_switch_sensor path_1'] = SimpleNamespace(
        get_status=lambda now: {'enabled': True, 'filament_detected': False})
    if blocked:
        with pytest.raises(ValueError, match='Check the filament path for Head 3'):
            material.cmd_CHECK_RESUME(FakeCommand())
    else:
        material.cmd_CHECK_RESUME(FakeCommand())
    assert state['paused'] is True and state['job'] == 'paused'


def test_stock_ini_profiles_follow_mapping_and_preserve_on_save(material, tmp_path):
    from types import SimpleNamespace
    material.ini_path = str(tmp_path / 'tmt1.ini')
    Path(material.ini_path).write_text('[slot]\nmaterial0=3\ncolor0=14\nmaterial1=0\ncolor1=0\n')
    original = material.printer.lookup_object
    material.printer.lookup_object = lambda name, default=None: SimpleNamespace(get_status=lambda now: {'variables': {'box_modify_t0': 2, 'box_modify_t1': 0}}) if name == 'save_variables' else original(name, default)
    profiles, revision = material._profiles()
    assert profiles['h2'] == {'brand': 'Generic', 'material': 'PETG', 'color': '#cd001a'}
    assert profiles['h0']['material'] == 'PLA'
    profiles['h2']['brand'] = 'Example'
    material.cmd_SET_FILAMENT(FakeCommand(HEAD=2, EXPECT=revision, PROFILE=json.dumps(profiles['h2']).encode().hex()))
    Path(material.ini_path).write_text('[slot]\nmaterial0=2\ncolor0=0\n')
    saved, _ = material._profiles()
    assert saved == profiles


def test_stock_ini_changes_invalidate_revision_and_ambiguous_heads_are_omitted(material, tmp_path):
    from types import SimpleNamespace
    material.ini_path = str(tmp_path / 'tmt1.ini')
    ini = Path(material.ini_path)
    ini.write_text('[slot]\nmaterial0=3\ncolor0=14\n')
    _, before = material._profiles()
    ini.write_text('[slot]\nmaterial0=0\ncolor0=14\n')
    assert material._profiles()[1] != before
    ini.write_text('[slot]\nmaterial0=3\ncolor0=14\nmaterial1=0\ncolor1=0\nmaterial2=0\ncolor2=18\n')
    original = material.printer.lookup_object
    material.printer.lookup_object = lambda name, default=None: SimpleNamespace(get_status=lambda now: {'variables': {'box_modify_t0': 0, 'box_modify_t1': 0}}) if name == 'save_variables' else original(name, default)
    assert material._profiles()[0] == {}


def test_confirm_existing_filament_persists_without_motion(filament_check):
    material, sensor, _ = filament_check
    material._set_filament_loaded('h2', False)
    _, revision = material._profiles()
    material.cmd_CONFIRM_FILAMENT(FakeCommand(HEAD=2, STATE='loaded', SESSION=material.session_id, EXPECT=revision))
    del material._loaded_flags
    assert material._loaded_filament_status(1)['h2']['state'] == 'loaded'


def test_stock_ini_preserves_exact_orca_colour(material, tmp_path):
    material.ini_path = str(tmp_path / 'tmt1.ini')
    Path(material.ini_path).write_text(SAMPLE)
    profiles, _ = material._profiles()
    assert profiles['h0']['color'] == '#8ED8F8'
    assert profiles['h1']['color'] == '#FF0000'
    assert 'h2' not in profiles and 'h3' not in profiles


@pytest.mark.parametrize('present', [True, False])
def test_first_install_adopts_stock_presence_once(material, tmp_path, present):
    from types import SimpleNamespace
    material.ini_path = str(tmp_path / 'tmt1.ini')
    Path(material.ini_path).write_text('[slot]\nmaterial2=3\ncolor2=14\n')
    sensor = {'filament_detected': present, 'enabled': True}
    original = material.printer.lookup_object
    material.printer.lookup_object = lambda name, default=None: SimpleNamespace(get_status=lambda now: sensor) if name == 'filament_switch_sensor filament2' else original(name, default)
    material._filament_sensors_ready_at = 2
    assert material._loaded_filament_status(1)['h2']['state'] == 'unknown'
    assert not (tmp_path / 'wmp_filament_loaded.json').exists()
    first = material._loaded_filament_status(2)['h2']
    assert first['state'] == ('loaded' if present else 'empty')
    assert (tmp_path / 'wmp_filament_loaded.json').exists()
    if present:
        assert first['identity']['material'] == 'PETG'
    sensor['filament_detected'] = False
    assert material._loaded_filament_status(3)['h2']['state'] == 'empty'
    assert material._loaded_filament_status(3.3)['h2']['state'] == 'empty'  # sustained absence
    sensor['filament_detected'] = True
    del material._loaded_flags
    # Reinsertion at idle reads as loaded without becoming a recorded load.
    assert material._loaded_filament_status(4)['h2']['state'] == 'loaded'
    assert json.loads((tmp_path / 'wmp_filament_loaded.json').read_text())['h2'] is False


@pytest.mark.parametrize('blocker', ['saved_identity', 'saved_empty', 'corrupt_presence', 'busy', 'printing', 'openace'])
def test_stock_adoption_preserves_existing_authority(material, tmp_path, blocker):
    from types import SimpleNamespace
    material.ini_path = str(tmp_path / 'tmt1.ini')
    Path(material.ini_path).write_text('[slot]\nmaterial2=3\ncolor2=14\n')
    original = material.printer.lookup_object
    material.printer.lookup_object = lambda name, default=None: SimpleNamespace(get_status=lambda now: {'filament_detected': True, 'enabled': True}) if name == 'filament_switch_sensor filament2' else original(name, default)
    if blocker == 'saved_identity':
        Path(material.profile_path).write_text('{}')
    elif blocker in ('saved_empty', 'corrupt_presence'):
        (tmp_path / 'wmp_filament_loaded.json').write_text('{"h2": false}' if blocker == 'saved_empty' else 'invalid')
    elif blocker == 'busy':
        material.filament_operation = {'state': 'unknown'}
    elif blocker == 'printing':
        material.printer.state = 'printing'
    else:
        material.printer.owner = object()
    before = (tmp_path / 'wmp_filament_loaded.json').read_bytes() if (tmp_path / 'wmp_filament_loaded.json').exists() else None
    # No first-install adoption is recorded. At idle the head still reads as
    # loaded (owner decision 2026-12-02); never while busy or printing.
    expected = 'empty' if blocker in ('busy', 'printing') else 'loaded'
    assert material._loaded_filament_status(1)['h2']['state'] == expected
    after = (tmp_path / 'wmp_filament_loaded.json').read_bytes() if (tmp_path / 'wmp_filament_loaded.json').exists() else None
    assert after == before


def test_invalid_stock_ini_does_not_adopt_loaded_state(material, tmp_path):
    material.ini_path = str(tmp_path / 'tmt1.ini')
    Path(material.ini_path).write_text('[slot]\nmaterial2=3\nmaterial2=0\ncolor2=14\n')
    with pytest.raises(ValueError, match='Invalid stock filament settings'):
        material._profiles()
    assert material._loaded_filament_status(1)['h2']['state'] == 'unknown'
    assert not (tmp_path / 'wmp_filament_loaded.json').exists()


def test_status_publication_reuses_loaded_profiles_and_commands_reload(service_material, tmp_path, monkeypatch):
    import builtins
    import os
    material, objects, state = service_material
    material.ini_path = str(tmp_path / 'tmt1.ini')
    Path(material.ini_path).write_text('[slot]\nmaterial0=0\n')
    material._mtime, material._slots, material.print_submission = None, {}, {}
    reads = []
    original_open = builtins.open
    def tracked(path, *args, **kwargs):
        if str(path) == material.profile_path:
            reads.append(path)
        return original_open(path, *args, **kwargs)
    monkeypatch.setattr(builtins, 'open', tracked)
    expected = material._material_status()._status_snapshot(1.)
    assert len(reads) > 1
    reads.clear()
    observed = material.get_status(1.)
    material._lane_data(1.)
    assert observed == expected
    assert len(reads) == 0
    assert material._status_observation_cache is None
    # Polling does not reload the profile. Explicit command admission still
    # reloads it, including external edits preserving length and timestamps.
    before = os.stat(material.profile_path)
    content = Path(material.profile_path).read_text()
    assert 'Generic' in content
    Path(material.profile_path).write_text(content.replace('Generic', 'Changed'))
    os.utime(material.profile_path, ns=(before.st_atime_ns, before.st_mtime_ns))
    reads.clear()
    assert material.get_status(2.)['identity_revision'] == observed['identity_revision']
    assert len(reads) == 0
    assert material._profiles()[0]['h2']['brand'] == 'Changed'
    assert len(reads) == 1
    changed = material.get_status(3.)
    assert len(reads) == 1
    assert changed['identity_revision'] != observed['identity_revision']
    assert changed['identities']['h2']['brand'] == 'Changed'
    # A supported save publishes its result without waiting for another read.
    material.cmd_SET_FILAMENT(profile_command(material, EXPECT=changed['identity_revision']))
    reads.clear()
    saved = material.get_status(4.)
    assert saved['identities']['h2']['brand'] == 'Generic'
    assert len(reads) == 0


def test_status_observation_cache_is_isolated_and_cleared_on_exception(material, monkeypatch):
    material.cmd_SET_FILAMENT(profile_command(material))
    def fail(eventtime):
        first = material._profiles()
        first[0]['h2']['brand'] = 'local draft'
        assert material._profiles()[0]['h2']['brand'] != 'local draft'
        raise RuntimeError('publication failed')
    monkeypatch.setattr(material._material_status(), '_status_snapshot', fail)
    with pytest.raises(RuntimeError, match='publication failed'):
        material.get_status(1.)
    assert material._status_observation_cache is None
    assert material._profiles()[0]['h2']['brand'] != 'local draft'


def test_status_observation_cache_restores_outer_publication(material, monkeypatch):
    outer = []
    def nested(eventtime):
        if eventtime == 1.:
            outer.append(material._status_observation_cache)
            assert material.get_status(2.) == {'nested': True}
            assert material._status_observation_cache is outer[0]
        else:
            assert material._status_observation_cache is not outer[0]
        return {'nested': True}
    monkeypatch.setattr(material._material_status(), '_status_snapshot', nested)
    assert material.get_status(1.) == {'nested': True}
    assert material._status_observation_cache is None


@pytest.mark.parametrize('valid_colour', [False, True])
def test_legacy_status_without_profile_does_not_accumulate_parsers(service_material, tmp_path, monkeypatch, valid_colour):
    import gc
    import wm_material
    material, objects, state = service_material
    Path(material.profile_path).unlink(missing_ok=True)
    (tmp_path / 'wmp_filament_loaded.json').unlink(missing_ok=True)
    material.ini_path = str(tmp_path / 'tmt1.ini')
    rows = ''.join('material%d=0\n' % i + ('color%d=1\n' % i if valid_colour else '')
                   for i in range(4))
    Path(material.ini_path).write_text('[slot]\n' + rows)
    material._mtime, material._slots, material.print_submission = None, {}, {}
    material._material_settings()._status_profiles_snapshot = None
    parser_type = wm_material.configparser.ConfigParser
    created = []
    def counted(*args, **kwargs):
        created.append(1)
        return parser_type(*args, **kwargs)
    monkeypatch.setattr(wm_material.configparser, 'ConfigParser', counted)
    material.get_status(0.)
    assert created
    created.clear()
    gc.collect()
    baseline = sum(type(obj) is parser_type for obj in gc.get_objects())
    enabled = gc.isenabled()
    gc.disable()  # Vendor Klipper collects only when its reactor has idle time.
    try:
        for tick in range(100):
            material.get_status(float(tick + 1))
            material._lane_data(float(tick + 1))
        assert not created
        assert sum(type(obj) is parser_type for obj in gc.get_objects()) == baseline
    finally:
        gc.collect()
        if enabled:
            gc.enable()


@pytest.mark.parametrize('owner', ['openace', 'AFC'])
def test_alternate_owner_direct_pause_helpers_without_standalone_context(paused_origin_material, owner):
    material, objects, state = paused_origin_material
    material._pause_origin = None
    objects[owner] = object()
    from types import SimpleNamespace
    objects['gcode'] = SimpleNamespace(scripts=[])
    objects['gcode'].run_script_from_command = objects['gcode'].scripts.append
    before = list(objects['gcode'].scripts)
    material.cmd_CAPTURE_PAUSE(FakeCommand())
    material.cmd_CHECK_RESUME(FakeCommand())
    assert material._pause_origin is None
    assert objects['gcode'].scripts == before
    with pytest.raises(ValueError, match='owns paused filament'):
        material.cmd_RESTORE_RESUME_E(FakeCommand())
    assert objects['gcode'].scripts == before


@pytest.mark.parametrize('owner', ['openace', 'AFC'])
@pytest.mark.parametrize('entry', ['cmd_CAPTURE_PAUSE', 'cmd_PREPARE_RESUME_E', 'cmd_RESTORE_RESUME_E'])
def test_pause_owner_handover_never_erases_or_reuses_standalone_context(paused_origin_material, owner, entry):
    material, objects, state = paused_origin_material
    origin = material._pause_origin
    from types import SimpleNamespace
    objects['gcode'] = SimpleNamespace(scripts=[])
    objects['gcode'].run_script_from_command = objects['gcode'].scripts.append
    before = list(objects['gcode'].scripts)
    objects[owner] = object()
    with pytest.raises(ValueError, match='owns paused filament'):
        getattr(material, entry)(FakeCommand())
    assert material._pause_origin is origin
    assert state['paused'] is True
    assert objects['gcode'].scripts == before


@pytest.mark.parametrize('change', ['session', 'openace', 'AFC'])
def test_resume_recheck_after_heating_uses_live_state_and_requires_current_owner(paused_origin_material, change):
    material, objects, state = paused_origin_material
    objects['filament_switch_sensor filament2'].get_status(1)['filament_detected'] = True
    material.cmd_CHECK_RESUME(FakeCommand())
    origin = material._pause_origin
    if change == 'session':
        material.session_id = 'replacement-session'
    else:
        objects[change] = object()
    from types import SimpleNamespace
    objects['gcode'] = SimpleNamespace(scripts=[])
    objects['gcode'].run_script_from_command = objects['gcode'].scripts.append
    before = list(objects['gcode'].scripts)
    if change == 'session':
        material.cmd_CHECK_RESUME(FakeCommand())
    else:
        with pytest.raises(ValueError, match='owns paused filament'):
            material.cmd_PREPARE_RESUME_E(FakeCommand())
    assert material._pause_origin is origin
    assert state['paused'] is True
    assert objects['gcode'].scripts == before


@pytest.mark.parametrize('owner', ['openace', 'AFC'])
def test_alternate_owner_resume_is_not_gated_by_wm_recovery_history(paused_origin_material, owner):
    material, objects, state = paused_origin_material
    material._pause_origin = None
    objects[owner] = object()
    def unresolved():
        raise ValueError('Resolve the recovery attempt first')
    material._recovery_lifecycle()._require_no_recovery_attempt = unresolved
    material.cmd_CHECK_RESUME(FakeCommand())
    assert state['paused'] is True


@pytest.mark.parametrize('runout_enabled', [True, False])
def test_paused_operator_check_survives_polling_and_admits_resume(paused_origin_material, runout_enabled, tmp_path):
    from types import SimpleNamespace
    material, objects, state = paused_origin_material
    calls = []
    objects['gcode'] = SimpleNamespace(run_script_from_command=calls.append)
    objects['filament_switch_sensor filament2'] = SimpleNamespace(
        get_status=lambda now: {'enabled': runout_enabled, 'filament_detected': True})
    material._set_filament_loaded('h2', False)
    material._pause_origin['filament_required'] = ['h2']
    material.filament_operation = {'state': 'unknown', 'id': 'old-failed-attempt'}
    material.cmd_CHECK_RESUME(FakeCommand())
    material.ini_path = str(tmp_path / 'tmt1.ini')
    Path(material.ini_path).write_text('[slot]\nmaterial2=3\n')
    material._mtime, material._slots, material.print_submission = None, {}, {}
    status = material.get_status(1.)
    assert status['filament_check_protocol'] == 1
    command = FakeCommand(HEAD=2, STATE='loaded', SESSION=status['session_id'],
                          EXPECT=status['identity_revision'])
    material.cmd_CONFIRM_FILAMENT(command)
    for now in (1, 2, 3):
        assert material._filament_status(now)['h2']['state'] == 'loaded'
        assert material._loaded_filament_status(now)['h2']['state'] == 'loaded'
    material.cmd_CHECK_RESUME(FakeCommand())
    assert calls == []  # No homing, heating, extrusion, or automatic resume.
    assert state['paused'] is True


@pytest.mark.parametrize('change', ['head', 'running', 'sensor', 'worker', 'cancel', 'recovery', 'identification'])
def test_paused_operator_check_rejects_current_conflicts(paused_origin_material, change):
    import io
    from types import SimpleNamespace
    material, objects, state = paused_origin_material
    objects['filament_switch_sensor filament2'] = SimpleNamespace(
        get_status=lambda now: {'filament_detected': change != 'sensor'})
    command = FakeCommand(HEAD=1 if change == 'head' else 2, STATE='loaded',
                          SESSION=material.session_id,
                          EXPECT='old' if change == 'identity' else material._profiles()[1])
    if change == 'file': objects['virtual_sdcard'].current_file = io.StringIO('replacement')
    if change == 'running': material.filament_operation = {'state': 'running'}
    if change == 'worker': state['active'] = True
    if change == 'cancel': material._print_cancel = {'state': 'pending'}
    if change == 'recovery': material._recovery_attempt = SimpleNamespace(busy=True, record=None)
    if change == 'identification':
        objects['wmp_recovery'] = SimpleNamespace(get_status=lambda now: {'identification': {'state': 'running'}})
    material._set_filament_loaded('h2', False)
    with pytest.raises(ValueError):
        material.cmd_CONFIRM_FILAMENT(command)
    assert material._filament_checks == {}
    assert material._filament_state()._load_filament_flags().get('h2', False) is False


@pytest.mark.parametrize('history', ['cancel', 'recovery', 'corrupt_recovery'])
def test_history_does_not_block_new_metadata_or_print_admission(material, history):
    from types import SimpleNamespace
    if history == 'cancel': material._print_cancel = {'state': 'unknown'}
    elif history == 'recovery':
        material._recovery_attempt = SimpleNamespace(busy=False, record={'state': 'unknown'})
    else: material._recovery_restore_error = 'Saved journal is unreadable'
    material.cmd_SET_FILAMENT(profile_command(material))
    assert material._print_admission(FakeCommand()) is material.printer


@pytest.mark.parametrize('active', ['cancel', 'recovery', 'queued_recovery'])
def test_live_work_still_blocks_new_metadata_and_print(material, active):
    from types import SimpleNamespace
    if active == 'cancel': material._print_cancel = {'state': 'pending'}
    elif active == 'recovery': material._recovery_attempt = SimpleNamespace(busy=True, record=None)
    else: material._recovery_pending_worker = {'armed': False}
    with pytest.raises(ValueError): material.cmd_SET_FILAMENT(profile_command(material))
    with pytest.raises(ValueError): material._print_admission(FakeCommand())


def test_stopped_error_allows_metadata_and_print_but_not_live_worker(material):
    material.printer.state = 'error'
    material.cmd_SET_FILAMENT(profile_command(material))
    assert material._print_admission(FakeCommand()) is material.printer
    material.printer.sd_active = True
    with pytest.raises(ValueError):
        material.cmd_SET_FILAMENT(profile_command(material, PROFILE=json.dumps(dict(material._profiles()[0]["h2"], material="PLA")).encode().hex()))
    with pytest.raises(ValueError): material._print_admission(FakeCommand())
    material.printer.sd_active = False
    material.printer.paused = True
    with pytest.raises(ValueError): material._print_admission(FakeCommand())


def test_fresh_filament_attempt_rechecks_current_state_without_replaying_history(sequence_material, monkeypatch):
    material, objects = sequence_material
    material.filament_operation = {'id': 'old', 'state': 'unknown'}
    calls = []
    monkeypatch.setattr('wm_material.run_standalone_extrusion_sequence', lambda printer, script: calls.append(script))
    request = sequence_command(material)
    material.cmd_FILAMENT_SEQUENCE(request)
    assert calls == ['G1 E80 F400', 'G1 E50 F400']
    assert material.filament_operation['state'] == 'complete'


@pytest.mark.parametrize('history', ['tool', 'filament', 'cancel', 'recovery', 'corrupt_recovery'])
def test_stopped_error_print_submission_ignores_history_and_dispatches_once(print_material, history):
    from types import SimpleNamespace
    material, objects, request, path = print_material
    material.printer.state = 'error'
    if history == 'tool': material.toolhead_operation = {'state': 'unknown'}
    elif history == 'filament': material.filament_operation = {'state': 'unknown'}
    elif history == 'cancel': material._print_cancel = {'state': 'unknown'}
    elif history == 'recovery': material._recovery_attempt = SimpleNamespace(busy=False, record={'state': 'unknown'})
    else: material._recovery_restore_error = 'Unreadable old recovery result'
    command = start_command(request)
    material.cmd_START_PRINT(command)
    assert material.print_submission['state'] == 'submitted'
    assert objects['gcode'].scripts.count('SDCARD_PRINT_FILE FILENAME="part.gcode"') == 1
    assert objects['gcode'].scripts.count('SDCARD_PRINT_FILE FILENAME="part.gcode"') == 1


@pytest.mark.parametrize('operation', ['filament_operation', 'toolhead_operation'])
def test_new_print_cannot_overtake_queued_material_work(print_material, operation):
    material, objects, request, path = print_material
    setattr(material, operation, {'state': 'running', 'id': 'queued'})
    with pytest.raises(ValueError, match='running'):
        material.cmd_START_PRINT(start_command(request))
    assert objects['gcode'].scripts == []
    assert material.print_submission['state'] == 'refused'


@pytest.mark.parametrize('attribute,value,detail', [
    ('state', 'printing', 'A print is running.'),
    ('paused', True, 'The print is paused.'),
    ('sd_active', True, 'A print is running.'),
    ('from_sd', True, 'A print is running.'),
])
def test_idle_admission_diagnostic_names_predicate_without_poll_logging(material, attribute, value, detail, caplog):
    setattr(material.printer, attribute, value)
    assert material._idle_for_filament_settings(1) is False
    assert material._idle_settings_refusal == detail
    assert not caplog.records
    with pytest.raises(ValueError) as error:
        material._toolheads()._toolhead_context(2, "take", 1)
    assert detail in str(error.value)
    setattr(material.printer, attribute, 'standby' if attribute == 'state' else False)
    assert material._idle_for_filament_settings(1) is True
    assert material._idle_settings_refusal == ''


@pytest.mark.parametrize('action', ['scan', 'review'])
@pytest.mark.parametrize('paused', [False, True])
def test_profile_reads_do_not_require_machine_idle(material, monkeypatch, action, paused):
    from types import SimpleNamespace as NS
    material.printer.state = 'paused' if paused else 'printing'
    material.printer.paused, material.printer.sd_active = paused, True
    material._profile_import_busy = False
    workers, callbacks, reads = [], [], []
    material._profile_importer = NS(
        scan=lambda: reads.append('scan') or {'state': 'scanned'},
        review=lambda token: reads.append('review') or {'state': 'reviewed'})
    material.printer.register_async_callback = callbacks.append
    monkeypatch.setattr('wm_material.threading.Thread', lambda target, **kw: NS(start=lambda: workers.append(target)))
    material.cmd_PROFILE_IMPORT(FakeCommand(ACTION=action, ID='read-profile', FILE='a' * 64))
    workers.pop()(); callbacks.pop()(1)
    assert reads == [action] and not material._profile_import_busy
    assert material.printer.sd_active and material.printer.paused is paused
    with pytest.raises(ValueError, match='Profile import save requires an idle printer'):
        material.cmd_PROFILE_IMPORT(FakeCommand(ACTION='save', ID='write-profile', TOKEN='b' * 48))
    assert not workers


def test_invalid_profile_entry_preserved_by_unrelated_save(material):
    from pathlib import Path
    path = Path(material.profile_path)
    bad = {'h0': {'material': 'PLA'}, 'future': {'untouched': [1, None]}}
    good = {'brand': 'Generic', 'material': 'PLA', 'color': '#ffffff'}
    raw = dict(bad, h2=good)
    path.write_text(json.dumps(raw))
    profiles, revision = material._profiles()
    assert profiles == {'h2': good}
    assert set(material._profile_entry_errors) == set(bad)
    command = profile_command(material)
    material.cmd_SET_FILAMENT(command)
    saved = json.loads(path.read_text())
    assert all(saved[key] == value for key, value in bad.items())
    assert saved['h2']['material'] == 'PETG'
    assert material._profiles()[0] == {'h2': saved['h2']}
    assert material._profiles()[1] != revision


def test_explicit_profile_repair_replaces_only_selected_invalid_entry(material):
    from pathlib import Path
    path = Path(material.profile_path)
    path.write_text(json.dumps({'h2': {'bad': True}, 'h1': {'keep': 'invalid'}}))
    material.cmd_SET_FILAMENT(profile_command(material))
    raw = json.loads(path.read_text())
    assert raw['h1'] == {'keep': 'invalid'}
    assert raw['h2']['material'] == 'PETG'
    assert set(material._profile_entry_errors) == {'h1'}


def test_partial_profiles_status_reports_errors_without_disabling_valid_edits(material):
    from pathlib import Path
    path = Path(material.profile_path)
    path.write_text(json.dumps({'h0': {'bad': True}}))
    material._material_status()._refresh = lambda: None
    material._mtime = 1
    material._slots = {}
    material.ini_path = '/unused/test.ini'
    material.print_submission = {}
    material.filament_operation = {}
    material._material_status()._attachment = lambda now: {'state': 'unknown', 'head': ''}
    material._filament_state()._filament_status = lambda now: {}
    status = material.get_status(1)
    assert status['identity_writable'] is True
    assert 'h0' in status['identity_entry_errors']
    assert 'entry preserved' in status['identity_error']


def test_load_completes_from_corrupt_history_without_fabricating_old_material(sequence_material, monkeypatch):
    from pathlib import Path
    material, _ = sequence_material
    path = Path(material.profile_path).with_name('wmp_hotend_materials.json')
    path.write_text('{broken')
    moves = []
    monkeypatch.setattr('wm_material.run_standalone_extrusion_sequence', lambda printer, script: moves.append(script))
    material.cmd_FILAMENT_SEQUENCE(sequence_command(material))
    assert moves and material.filament_operation['state'] == 'complete'
    assert next(path.parent.glob(path.name + '.invalid-*')).read_text() == '{broken'
    assert material._hotend_material_history()['h2'] == {
        'state': 'purged', 'materials': [material._profiles()[0]['h2']], 'unknown_residue': False}


def test_checkpoint_capture_allows_absent_optional_auxiliary(execution_snapshot_machine):
    material, objects, states = execution_snapshot_machine
    objects.pop('fan_generic auxiliary_fan')
    snapshot = material._execution_evidence()._recovery_execution_snapshot()
    assert snapshot['fans'] == {'fan': .75}
    assert snapshot['heater_targets'] == {'extruder2': 220.5, 'heater_bed': 55.}


def test_recovery_optional_fan_disappears_after_review_is_reported(recovery_reference_machine, caplog):
    material, objects, states, calls, review, request = recovery_reference_machine
    stages = material._recovery_initial_stages(review)
    objects.pop('fan_generic auxiliary_fan')
    assert material._recovery_attempt.run(request, stages)['state'] == 'complete'
    assert 'restoration skipped' in caplog.text



@pytest.mark.parametrize('entry', ['timer', 'completed_sd'])
def test_sampler_observation_scope_restores_even_when_publication_fails(execution_queued_boundary, monkeypatch, entry):
    material, objects, states, tail = execution_queued_boundary
    previous={('outer',): 'untouched'}
    material._status_observation_cache=previous
    def fail():
        assert material._status_observation_cache is not previous
        raise ValueError('publication failed')
    monkeypatch.setattr(material._execution_evidence(),'_publish_recovery_execution',fail)
    if entry=='timer': material._execution_evidence()._execution_tick(1.)
    else: material._execution_command_completed(material._execution_sd_boundary())
    assert material._status_observation_cache is previous
    assert material._execution_error=='publication failed'


@pytest.mark.parametrize('operation,expected_errors', [
    ({'state': 'running', 'action': 'unload', 'head': 'h0', 'phase': 'removing'}, 0),
    ({'state': 'running', 'action': 'unload', 'head': 'h0', 'phase': 'feeding'}, 0),
    ({'state': 'running', 'action': 'unload', 'head': 'h2', 'phase': 'removing'}, 1),
    ({'state': 'complete', 'action': 'unload', 'head': 'h0'}, 1),
    ({}, 1),
])
def test_openace_keeps_vendor_runout_errors_except_during_a_wm_unload_of_that_head(operation, expected_errors):
    """Owner, 2026-12-09: pulling the filament out at "Pull the filament out"
    printed "!! ZRU-M002: Toolhead 1 runout/broken..." with openACE installed.
    During WM+'s own Unload of that head the vendor error is dropped; otherwise
    openACE installs keep the vendor behaviour."""
    import importlib.util
    from pathlib import Path
    from types import SimpleNamespace
    from wm_material import WMMaterial
    path = Path(__file__).resolve().parents[1] / 'analysis/fw_1.1.13_payload/root/home/t13dp/klipper/klippy/extras/filament_switch_sensor.py'
    if not path.exists():
        pytest.skip('local vendor analysis source is not distributed')
    spec = importlib.util.spec_from_file_location('vendor_runout_unload', path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    errors, callbacks = [], []
    reactor = SimpleNamespace(monotonic=lambda: 10., NEVER=float('inf'), register_callback=callbacks.append, pause=lambda until: None)
    objects = {'print_stats': SimpleNamespace(get_status=lambda now: {'state': 'standby'}),
               'pause_resume': SimpleNamespace(get_status=lambda now: {'is_paused': False}),
               'openace': object()}
    printer = SimpleNamespace(lookup_object=lambda name, default=None: objects.get(name, default),
                              get_reactor=lambda: reactor)
    helper = module.RunoutHelper.__new__(module.RunoutHelper)
    helper.name, helper.printer, helper.reactor = 'filament0', printer, reactor
    helper.gcode = SimpleNamespace(_respond_error=errors.append, run_script=lambda script: None, respond_info=lambda text: None)
    objects['gcode'] = helper.gcode
    helper.runout_pause, helper.pause_delay, helper.event_delay = False, .5, 3.
    helper.filament_present, helper.sensor_enabled = True, True
    helper.min_event_systime = 0.
    helper.insert_gcode, helper.runout_gcode = None, SimpleNamespace(render=lambda: "")
    objects['filament_switch_sensor filament0'] = SimpleNamespace(runout_helper=helper)
    material = WMMaterial.__new__(WMMaterial)
    material.printer = printer
    material.filament_operation = dict(operation)
    material._filament_state()._guard_filament_notifications()
    helper.note_filament_present(False)
    assert len(errors) == expected_errors
