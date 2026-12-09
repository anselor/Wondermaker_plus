"""WM physical manual service with public manager-owned filament assignments."""
import copy
import json
from pathlib import Path
from types import SimpleNamespace

import pytest

from test_wm_material import material, sequence_material, service_material, FakeCommand, cancellation_request
from wm_material import FilamentCancelled


@pytest.fixture
def managed_manual(service_material, monkeypatch):
    wm, objects, state = service_material
    metadata = dict(session_id=7, config_revision=3, operation=None, job=None,
        default_tool_map={'2': dict(head='h2', unit=None, slot=None)},
        loaded={'h2': dict(state='empty')},
        inventory={'h2': dict(material='PETG', color='123456', nozzle_temp=240,
                              vendor='Maker', line='Basic', spool_id='spool-7')})
    objects['openace'] = SimpleNamespace(get_status=lambda now: copy.deepcopy(metadata))
    receipts = {}
    def begin(request_id, head, role):
        metadata['loaded'][head]['state'] = 'unknown'
        receipts[request_id] = dict(handle=request_id, request_id=request_id,
            head=head, role=role, state='pending', metadata='unknown', reason='')
        return copy.deepcopy(receipts[request_id])
    def finish(handle, outcome):
        record = receipts[handle]
        record.update(state=outcome, metadata=('loaded' if record['role'] == 'load'
                      else 'empty') if outcome == 'complete' else 'unknown')
        metadata['loaded'][record['head']]['state'] = record['metadata']
        return copy.deepcopy(record)
    objects['openace'].manual_filament = SimpleNamespace(begin=begin, finish=finish,
        lookup=lambda request_id: copy.deepcopy(receipts.get(request_id)))
    from wmp_openace_adapter import OpenAceAdapter
    wm._extruder_service = SimpleNamespace(ace=OpenAceAdapter(wm.printer, None),
                                         journal_error=None, result={})
    heater = dict(target=0., temperature=240., can_extrude=True)
    objects['extruder2'] = SimpleNamespace(get_status=lambda now: dict(heater))
    commands, feeds = [], []
    state['filament_switch_sensor filament2']['filament_detected'] = True
    def run(command):
        commands.append(command)
        if command.startswith('ACTIVATE_EXTRUDER'):
            state['toolhead']['extruder'] = 'extruder2'
        if command.startswith('SET_HEATER_TEMPERATURE'):
            heater['target'] = float(command.split('TARGET=')[1])
            heater['temperature'] = heater['target']
    objects['gcode'] = SimpleNamespace(run_script_from_command=run)
    monkeypatch.setattr('wm_material.wmp_printer_motion.run_extrusion_recipe',
                        lambda printer, sequence: feeds.append(sequence))
    def no_profiles():
        raise AssertionError('Managed manual service read WM filament profiles')
    wm._profiles = no_profiles
    return wm, objects, state, metadata, heater, commands, feeds


@pytest.mark.parametrize('action', ['load', 'unload'])
def test_wm_manual_plan_and_physical_execution_use_owner_metadata(managed_manual, action):
    wm, objects, state, metadata, heater, commands, feeds = managed_manual
    profile_before = Path(wm.profile_path).read_bytes()
    metadata_before = copy.deepcopy(metadata)
    plan = wm._manual_filament_plan(2, action, 1., metadata)
    assert plan['metadata_owner'] == 'openace' and plan.get('owner') != 'openace'
    assert plan['identity']['material'] == 'PETG'
    assert plan['target'] == 240  # r4 uses the configured spool target in both directions.
    assert plan['metadata_context']['assignment']['spool_id'] == 'spool-7'
    wm.filament_operation = dict(id='manual', session=wm.session_id, head='h2',
                                 action=action, state='running')
    wm._standalone_filament()._execute_filament(FakeCommand(), 2, action, plan)
    assert wm.filament_operation['state'] == 'complete'
    assert wm.filament_operation['physical_owner'] == 'wm'
    assert wm.filament_operation['physical_outcome']['completed'] is True
    assert heater['target'] == 0
    assert feeds == (['G1 E80 F400', 'G1 E50 F400'] if action == 'load'
                     else ['_TIP_SHAPE_MOVES CLASS=petg ACE_ASSIST=0\nG1 E-50 F400'])  # tail clears the gears (019e111)
    assert ('WIPE_NOZZLE XY_ONLY=1\nM400' in commands) is (action == 'load')
    assert Path(wm.profile_path).read_bytes() == profile_before
    assert metadata['inventory'] == metadata_before['inventory']
    assert not (Path(wm.profile_path).parent / 'wmp_filament_loaded.json').exists()


def test_manual_plan_uses_physical_sensor_not_manager_presence(managed_manual):
    wm, objects, state, metadata, heater, commands, feeds = managed_manual
    metadata['loaded']['h2']['state'] = 'loaded'
    state['filament_switch_sensor filament2']['filament_detected'] = False
    # Unload runs with a clear inlet sensor: a tail can sit past it in the hotend.
    assert wm._manual_filament_plan(2, 'unload', 1., metadata)['action'] == 'unload'
    state['filament_switch_sensor filament2']['filament_detected'] = None
    with pytest.raises(ValueError, match='sensor is not reporting'):
        wm._manual_filament_plan(2, 'load', 1., metadata)
    assert not commands and not feeds


@pytest.mark.parametrize('result_state', ['complete', 'unknown'])
def test_manual_preparation_coordinates_departing_head_once(managed_manual, result_state):
    wm, objects, state, metadata, heater, commands, feeds = managed_manual
    attachment = dict(state='attached', head='h0')
    wm._attachment = lambda now: dict(attachment)
    requests = []
    def prepare(session, request_id, head, action):
        requests.append((session, request_id, head, action))
        return 'reviewed-head'
    def execute(prepared):
        assert prepared == 'reviewed-head'
        attachment['head'] = 'h2'
        return dict(state=result_state)
    wm._toolhead_adapter = lambda: SimpleNamespace(prepare_head=prepare, run_head=execute)
    plan = wm._manual_filament_plan(2, 'load', 1., metadata)
    wm.filament_operation = dict(id='manual', session=wm.session_id, head='h2', state='running')
    if result_state == 'complete':
        wm._standalone_filament()._execute_filament(FakeCommand(), 2, 'load', plan)
        assert len(feeds) == 2 and wm.filament_operation['state'] == 'complete'
    else:
        with pytest.raises(ValueError, match='Head change did not complete'):
            wm._standalone_filament()._execute_filament(FakeCommand(), 2, 'load', plan)
        assert not feeds and wm.filament_operation['state'] == 'failed'
        assert heater['target'] == 0
    assert len(requests) == 1 and requests[0][2:] == ('h2', 'take')
    assert not any('UNLOCK' in command or '\nLOCK' in command for command in commands)
    assert wm._head_command_context is None


@pytest.mark.parametrize('action', ['load', 'unload'])
@pytest.mark.parametrize('entry', ['screen', 'console'])
def test_manual_public_entry_queues_wm_work_once(managed_manual, action, entry):
    from contextlib import nullcontext
    wm, objects, state, metadata, heater, commands, feeds = managed_manual
    queue = []
    wm.printer.register_callback = queue.append
    objects['gcode'].get_mutex = nullcontext
    plan = (wm._openace_load_plans(2, 1.)[0] if action == 'load'
            else wm._filament_plan(2, action, 1.))
    request = FakeCommand(HEAD='2', ACTION=action, ID='manual-entry')
    if entry == 'console':
        request.args.pop('TOKEN', None)
        objects['gcode'].create_gcode_command = lambda name, line, args: FakeCommand(**args)
        wm.cmd_FILAMENT_SERVICE(request)
    else:
        wm.cmd_FILAMENT_SEQUENCE(request)
    assert wm.filament_operation['state'] == 'running' and len(queue) == 1
    assert wm.filament_operation['openace_cancel_supported']
    assert not commands and not feeds
    queue.pop()(1.)
    assert wm.filament_operation['state'] == 'complete'
    assert len(feeds) == (2 if action == 'load' else 1)


@pytest.mark.parametrize('change', ['stop', 'spool', 'route'])
def test_manual_queued_dispatch_rechecks_stop_and_assignment(managed_manual, change):
    from contextlib import nullcontext
    wm, objects, state, metadata, heater, commands, feeds = managed_manual
    queue = []
    wm.printer.register_callback = queue.append
    objects['gcode'].get_mutex = nullcontext
    plan = wm._openace_load_plans(2, 1.)[0]
    wm.cmd_FILAMENT_SEQUENCE(FakeCommand(HEAD='2', ACTION='load', ID='manual-entry'))
    if change == 'stop':
        request = cancellation_request(wm, id='manual-entry')
        wm._handle_filament_cancel(request)
        assert request.response == dict(id='manual-entry', session=wm.session_id, state='requested')
    elif change == 'spool': metadata['inventory']['h2']['spool_id'] = 'replacement'
    else: metadata['default_tool_map']['2']['unit'] = 'ace0'
    queue.pop()(1.)
    if change == 'spool':
        # A changed spool record is not a refusal: the press runs with it.
        assert wm.filament_operation['state'] == 'complete'
        return
    assert not feeds
    assert not any(command.startswith(('G1', 'G28', 'ACTIVATE_EXTRUDER')) for command in commands)
    assert wm.filament_operation['state'] == 'refused'


@pytest.mark.parametrize('phase', ['heating', 'inserting', 'feeding', 'head'])
def test_manual_stop_during_work_stops_without_replaying_feed(managed_manual, monkeypatch, phase):
    wm, objects, state, metadata, heater, commands, feeds = managed_manual
    stopped = []
    def stop():
        request = cancellation_request(wm, id='manual-stop')
        wm._handle_filament_cancel(request)
        assert request.response['state'] == 'requested'
        stopped.append(True)
    if phase == 'heating':
        original = objects['gcode'].run_script_from_command
        def heat(command):
            original(command)
            if command.startswith('SET_HEATER_TEMPERATURE') and not command.endswith('TARGET=0'):
                stop()
        objects['gcode'].run_script_from_command = heat
    elif phase == 'inserting':
        state['filament_switch_sensor filament2']['filament_detected'] = False
        wm.printer.pause = lambda wake: stop()
    elif phase == 'feeding':
        def feed(printer, sequence):
            feeds.append(sequence)
            stop()
        monkeypatch.setattr('wm_material.wmp_printer_motion.run_extrusion_recipe', feed)
    else:
        wm._attachment = lambda now: dict(state='attached', head='h0')
        cancellations = []
        def execute(prepared):
            stop()
            return dict(state='interrupted', reason='Stopped head change')
        def cancel(session, request_id, reason):
            cancellations.append((session, request_id))
            return dict(state='accepted')
        wm._toolhead_adapter = lambda: SimpleNamespace(
            prepare_head=lambda *args: args, run_head=execute, stop=cancel)
    plan = wm._openace_load_plans(2, 1.)[0]
    wm.filament_operation = dict(id='manual-stop', session=wm.session_id, head='h2', state='running')
    with pytest.raises((ValueError, FilamentCancelled)):
        wm._standalone_filament()._execute_filament(FakeCommand(), 2, 'load', plan)
    assert stopped == [True]
    assert wm.filament_operation['state'] == 'failed' and heater['target'] == 0
    assert len(feeds) == (1 if phase == 'feeding' else 0)
    assert 'physical_outcome' not in wm.filament_operation
    if phase == 'head':
        child = wm.filament_operation['head_service']
        assert cancellations == [(child['session'], child['id'])]


@pytest.fixture
def interrupted_manual(managed_manual):
    wm, objects, state, metadata, heater, commands, feeds = managed_manual
    wm.filament_operation = dict(id='manual-interrupted', session=wm.session_id,
        head='h2', action='load', state='unknown', physical_owner='wm', metadata_owner='openace',
        metadata_context=dict(session_id=1, config_revision=1, assignment={}),
        openace_recovery_supported=True)
    heater['target'] = 240
    wm._standalone_filament()._persist_filament_operation()
    request = FakeCommand(HEAD='2', ID='manual-interrupted', SESSION=wm.session_id, GENERATION='0')
    return managed_manual, request


def test_manual_parser_failure_is_not_erased_by_motion_drain(managed_manual, monkeypatch):
    wm, objects, state, metadata, heater, commands, feeds = managed_manual
    def fail(printer, sequence):
        error = ValueError('Parser restoration failed')
        error.motion_result = dict(dispatch='completed', barrier='settled', parser='failed')
        raise error
    monkeypatch.setattr('wm_material.wmp_printer_motion.run_extrusion_recipe', fail)
    plan = wm._openace_load_plans(2, 1.)[0]
    wm.filament_operation = dict(id='manual-parser', session=wm.session_id, head='h2', action='load', state='running')
    with pytest.raises(ValueError, match='Parser restoration failed'):
        wm._standalone_filament()._execute_filament(FakeCommand(), 2, 'load', plan)
    assert wm.filament_operation['state'] == 'unknown'
    assert wm.filament_operation['motion_result']['parser'] == 'failed'
    commands.clear()
    # The next press stops the head and reads the sensor; nothing is replayed.
    wm.cmd_RECOVER_FILAMENT(FakeCommand(HEAD='2'))
    assert commands == ['M400', 'SET_HEATER_TEMPERATURE HEATER=extruder2 TARGET=0']
    assert wm.filament_operation['state'] == 'failed'
    assert wm.filament_operation['motion_result']['parser'] == 'failed'  # Historical evidence stays intact.


def test_restart_keeps_backend_owned_operation_policy_separate(managed_manual):
    wm, objects, state, metadata, heater, commands, feeds = managed_manual
    wm.printer.command_error = ValueError
    wm.filament_operation = dict(state='running', physical_owner='openace')
    wm._restart_requested(0)
    assert not commands and not feeds


def test_manual_load_unload_with_public_metadata_producer(managed_manual, monkeypatch, tmp_path):
    """Optional actual-producer pairing; WM physical execution is emulated."""
    import importlib.util
    import os
    path = os.environ.get('OPENACE_MANUAL_METADATA_FACTORY')
    if not path:
        pytest.skip('Supply the public manual metadata factory for offline pairing')
    spec = importlib.util.spec_from_file_location('openace_manual_metadata_pairing', path)
    factory = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(factory)
    case = factory.boot(tmp_path / 'producer')
    wm, objects, state, metadata, heater, commands, feeds = managed_manual
    objects['openace'] = SimpleNamespace(manual_filament=case.host.manual_filament,
                                         get_status=lambda now: case.report())
    reports = []
    try:
        for action in ('load', 'unload'):
            plan = wm._manual_filament_plan(2, action, 1., case.report())
            def move(printer, sequence):
                assert case.report()['loaded']['h2']['state'] == 'unknown'
                feeds.append(sequence)
                case.set_presence('h2', action == 'load')
                state['filament_switch_sensor filament2']['filament_detected'] = action == 'load'
            monkeypatch.setattr('wm_material.wmp_printer_motion.run_extrusion_recipe', move)
            wm.filament_operation = dict(id='paired-' + action, session=wm.session_id,
                                         head='h2', state='running')
            wm._standalone_filament()._execute_filament(FakeCommand(), 2, action, plan)
            operation = copy.deepcopy(wm.filament_operation)
            assert operation['state'] == 'complete'
            assert operation['physical_outcome']['metadata_reported'] is True
            expected = 'loaded' if action == 'load' else 'empty'
            assert operation['metadata_observation']['metadata'] == expected
            assert case.report()['loaded']['h2']['state'] == expected
            assert case.host.manual_filament.lookup(operation['metadata_request_id']) == operation['metadata_observation']
            reports.append(operation)
            count = len(feeds)
            with pytest.raises(ValueError, match='already attempted'):
                wm._standalone_filament()._execute_filament(FakeCommand(), 2, action, plan)
            assert len(feeds) == count
        (tmp_path / 'wm-manual-metadata-report.json').write_text(json.dumps(dict(
            operations=reports, emulated_physical_procedure=True,
            actual_metadata_producer=True, printer_contact=False), indent=2))
    finally:
        case.close()


def test_old_manual_callback_cannot_execute_a_new_request(managed_manual):
    from contextlib import nullcontext
    wm, objects, state, metadata, heater, commands, feeds = managed_manual
    queue = []
    wm.printer.register_callback = queue.append
    objects['gcode'].get_mutex = nullcontext
    def submit(request_id):
        plan = wm._openace_load_plans(2, 1.)[0]
        wm.cmd_FILAMENT_SEQUENCE(FakeCommand(HEAD='2', ACTION='load', ID=request_id))
        return queue.pop()
    old = submit('old-manual')
    old(1.)
    assert len(feeds) == 2
    current = submit('new-manual')
    pending = copy.deepcopy(wm.filament_operation)
    old(1.)
    assert wm.filament_operation == pending and len(feeds) == 2
    current(1.)
    assert wm.filament_operation['id'] == 'new-manual'
    assert wm.filament_operation['state'] == 'complete' and len(feeds) == 4


@pytest.mark.parametrize('action', ['load', 'unload'])
def test_manual_enqueue_then_raise_never_executes(managed_manual, action):
    from contextlib import nullcontext
    wm, objects, state, metadata, heater, commands, feeds = managed_manual
    queue = []
    def schedule(callback):
        queue.append(callback)
        raise ValueError('callback scheduling failed')
    wm.printer.register_callback = schedule
    objects['gcode'].get_mutex = nullcontext
    plan = (wm._openace_load_plans(2, 1.)[0] if action == 'load'
            else wm._filament_plan(2, action, 1.))
    with pytest.raises(ValueError, match='callback scheduling failed'):
        wm.cmd_FILAMENT_SEQUENCE(FakeCommand(HEAD='2', ACTION=action,
            ID='manual-schedule-failure'))
    assert wm.filament_operation['state'] == 'refused'
    queue.pop()(1.)
    assert not commands and not feeds
    assert wm.filament_operation['state'] == 'refused'


@pytest.mark.parametrize("paused", [False, True])
@pytest.mark.parametrize("action, fail_report, timeout", [("load", False, False), ("unload", False, False), ("load", True, False), ("unload", False, True)])
def test_direct_report_only_after_wm_physical_service(managed_manual, action, fail_report, timeout, paused):
    wm, objects, state, metadata, heater, commands, feeds = managed_manual
    owner = objects["openace"]
    del owner.manual_filament
    if paused:
        owner.operation = None
        owner.job_active = True
        objects["print_stats"] = SimpleNamespace(get_status=lambda now: {"state": "paused"})
        objects["pause_resume"] = SimpleNamespace(get_status=lambda now: {"is_paused": True})
        state["toolhead"]["extruder"] = "extruder2"
        metadata["heads"] = [dict(id="h2", feed="direct")]
    objects["openace_ui"] = SimpleNamespace(get_status=lambda now: {
        "heads": [dict(id="h2", state=metadata["loaded"]["h2"]["state"])]})
    gcode = objects["gcode"]
    gcode.ready_gcode_handlers = {"OPENACE_LOADED_DIRECT": object(), "OPENACE_UNLOADED_DIRECT": object()}
    original = gcode.run_script_from_command
    report = "OPENACE_%s_DIRECT HEAD=h2" % ("LOADED" if action == "load" else "UNLOADED")
    reported = "loaded" if action == "load" else "empty"

    def dispatch(command):
        original(command)
        if command == report:
            assert feeds and heater["target"] == 0
            if not fail_report:
                metadata["loaded"]["h2"]["state"] = reported

    gcode.run_script_from_command = dispatch
    if action == "unload":
        metadata["loaded"]["h2"]["state"] = "loaded"
        def remove_filament(wake):
            assert wm.filament_operation["phase"] == "removing"
            assert heater["target"] == 0
            if timeout:
                wm.printer.monotonic = lambda: wake + 181
            else:
                state["filament_switch_sensor filament2"]["filament_detected"] = False
        wm.printer.pause = remove_filament
    if paused and action == "load":
        sensor = state["filament_switch_sensor filament2"]
        sensor["filament_detected"] = False

        def insert_filament(wake):
            sensor["filament_detected"] = True

        wm.printer.pause = insert_filament
    plan = wm._filament_plan(2, action, 1.) if paused else wm._manual_filament_plan(2, action, 1., metadata)
    assert bool(plan.get("paused_direct")) == paused
    assert plan["direct_report"]
    service = wm._standalone_filament()
    if paused:
        from contextlib import nullcontext
        queue = []
        wm.printer.register_callback = queue.append
        gcode.get_mutex = nullcontext
        wm.cmd_FILAMENT_SEQUENCE(FakeCommand(HEAD="2", ACTION=action,
            ID="paused-handfed"))
        assert len(queue) == 1 and not commands and not feeds
        queue.pop()(1.)
    else:
        wm.filament_operation = dict(id="manual", session=wm.session_id, head="h2", state="running")
        service._execute_filament(FakeCommand(), 2, action, plan)
    # The finished procedure is reported once, also when the person has not
    # pulled the withdrawn filament out yet; nothing is read back.
    assert heater["target"] == 0
    assert [command for command in commands if command.startswith("OPENACE_")] == [report]
    if paused:
        assert not any(token in command for token in ("G28", "DOCK", "_CHANGE_TOOL", "WIPE", "_WMP_XY_TRAVEL", "RESUME") for command in commands)
        assert state["toolhead"]["position"] == [100, 100, 20, 0]
    assert wm.filament_operation["state"] == "complete"
    assert not wm._filament_service_unresolved()
    assert wm.filament_operation["physical_outcome"]["metadata_reported"]
    if not fail_report:
        assert metadata["loaded"]["h2"]["state"] == reported
    if action == "unload":
        # Still at the sensor when the pull prompt timed out: say so.
        assert wm.filament_operation["message"] == (
            "Filament unloaded. Please remove filament." if timeout else "Filament unloaded.")
