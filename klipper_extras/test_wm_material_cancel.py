"""WMMaterial tests: managed and legacy print cancel, cancel timers, cancel resolution and the cancel hold.
Fixtures and fakes come from test_wm_material.py."""
import json
from pathlib import Path
import pytest
from test_wm_material import *  # noqa: F401,F403


def test_managed_cancel_cleanup_preserves_evidence_and_lowers_bed(managed_cancel_cleanup):
    fixture, binding, cleanup, original_worker = managed_cancel_cleanup
    material, objects, states, calls, review, request, timers, body, mutex = fixture
    material.filament_operation = {'state': 'unknown', 'id': 'partial-feed'}
    material.toolhead_operation = {'state': 'unknown', 'id': 'partial-dock'}
    before = (dict(material.filament_operation), dict(material.toolhead_operation))
    material._material_status()._attachment = lambda now: pytest.fail('Cancellation must not select a physical motion from attachment')
    phases = []
    result = material._cancellation()._cancel_print_cleanup(binding, lambda name, state="running": phases.append((name, state)))
    assert result['state'] == 'complete'
    assert phases == [('stopping', 'complete')] + [(name, state) for name in material._CANCEL_STAGES[1:] for state in ('running', 'complete')]
    assert cleanup[:5] == ['M400', 'TURN_OFF_HEATERS', '_WMP_PRINT_CONTEXT_CLEAR RETIRE_CHECKPOINT=1',
                       'SET_GCODE_VARIABLE MACRO=START_PRINT VARIABLE=print_body_ready VALUE=False', 'CLEAR_PAUSE']
    assert cleanup.index('BED_MESH_CLEAR') < cleanup.index('_WMP_PRINT_LOWER_BED PARK=1')
    assert cleanup[cleanup.index('_WMP_PRINT_LOWER_BED PARK=1') + 1] == 'M400'
    assert binding['handle'].closed and objects['virtual_sdcard'].current_file is None
    assert objects['print_stats'].state == 'cancelled'
    assert objects['print_stats'].filament_used == 123.
    assert objects['pause_resume'].get_status(1)['is_paused'] is False
    assert (material.filament_operation, material.toolhead_operation) == before
    assert objects['virtual_sdcard'].work_handler is original_worker
    assert material._recovery_attempt.record['continuation']['state'] == 'cancelled'


@pytest.mark.parametrize('failure', ['drain', 'heater', 'context', 'body', 'file', 'pause'])
def test_managed_cancel_partial_cleanup_cannot_report_complete(managed_cancel_cleanup, failure):
    fixture, binding, cleanup, original_worker = managed_cancel_cleanup
    material, objects, states, calls, review, request, timers, body, mutex = fixture
    original = objects['gcode'].run_script_from_command
    faulty = {'drain': 'M400', 'heater': 'TURN_OFF_HEATERS', 'context': '_WMP_PRINT_CONTEXT_CLEAR RETIRE_CHECKPOINT=1',
              'body': 'SET_GCODE_VARIABLE MACRO=START_PRINT VARIABLE=print_body_ready VALUE=False',
              'pause': 'CLEAR_PAUSE'}.get(failure)
    def run(command):
        if command == faulty:
            cleanup.append(command)
            raise ValueError('injected ' + failure)
        original(command)
    objects['gcode'].run_script_from_command = run
    if failure == 'file':
        def fail_cancel(): raise ValueError('injected file')
        objects['virtual_sdcard'].do_cancel = fail_cancel
    with pytest.raises(ValueError, match='injected'):
        material._cancellation()._cancel_print_cleanup(binding)
    assert objects['pause_resume'].get_status(1)['is_paused'] is (failure == 'pause')
    assert (material._recovery_paused_worker is not None) is (failure == 'pause')
    if failure == 'drain':
        assert cleanup[:2] == ['M400', 'TURN_OFF_HEATERS']
        assert 'M84' not in cleanup
        assert not any(command.startswith('_WMP_PRINT_LOWER_BED') for command in cleanup)
    assert (objects['virtual_sdcard'].current_file is binding['handle']) is (failure == 'file')


@pytest.mark.parametrize('change', ['handle', 'active'])
def test_managed_cancel_cleanup_requires_stopped_bound_job(managed_cancel_cleanup, change):
    import io
    fixture, binding, cleanup, original_worker = managed_cancel_cleanup
    material, objects, states, calls, review, request, timers, body, mutex = fixture
    if change == 'handle': objects['virtual_sdcard'].current_file = io.StringIO('another print')
    else: objects['virtual_sdcard'].work_timer = object()
    with pytest.raises(ValueError, match='Cancel cleanup stopped'):
        material._cancellation()._cancel_print_cleanup(binding)
    assert cleanup == [] and not binding['handle'].closed


@pytest.mark.parametrize('exit_path', ['complete', 'superseded', 'terminal', 'owner',
                                     'job', 'cleanup', 'status'])
def test_print_cancel_terminal_paths_unregister_timer(tracked_cancel_timers, monkeypatch, exit_path):
    fixture, registered = tracked_cancel_timers
    machine, binding, cleanup, original_worker = fixture
    material, objects, states, calls, review, request, timers, body, locked = machine
    reactor = material.printer.get_reactor()
    material._begin_print_cancel('timer-terminal', binding)
    worker = timers[-1]
    assert len(registered) == 2
    locked[0] = False
    if exit_path == 'superseded': material._print_cancel['id'] = 'newer-request'
    elif exit_path == 'terminal': material._print_cancel['state'] = 'unknown'
    elif exit_path == 'owner': objects['openace'] = object()
    elif exit_path == 'job': objects['print_stats'].filename = 'another.gcode'
    elif exit_path == 'cleanup':
        monkeypatch.setattr(material._cancellation(), '_cancel_print_cleanup', lambda *args: (_ for _ in ()).throw(ValueError('cleanup fault')))
    elif exit_path == 'status':
        monkeypatch.setattr(objects['virtual_sdcard'], 'is_active', lambda: (_ for _ in ()).throw(ValueError('status fault')))
    assert worker.callback(2.) == reactor.NEVER
    assert len(registered) == 1 and worker not in registered
    if exit_path == 'complete': assert material._print_cancel['state'] == 'complete'
    elif exit_path == 'superseded': assert material._print_cancel['id'] == 'newer-request'
    else: assert material._print_cancel['state'] == 'unknown'
    # A stale direct callback cannot redo cleanup or unregister another timer.
    before = list(cleanup)
    assert worker.callback(3.) == reactor.NEVER
    assert cleanup == before and len(registered) == 1


@pytest.mark.parametrize('wait_for', ['mutex', 'sd', 'sd_command'])
def test_print_cancel_wait_retains_only_live_timer(tracked_cancel_timers, monkeypatch, wait_for):
    fixture, registered = tracked_cancel_timers
    machine, binding, cleanup, original_worker = fixture
    material, objects, states, calls, review, request, timers, body, locked = machine
    material._begin_print_cancel('timer-wait', binding)
    locked[0] = wait_for == 'mutex'
    sd = objects['virtual_sdcard']
    monkeypatch.setattr(sd, 'is_active', lambda: wait_for == 'sd')
    monkeypatch.setattr(sd, 'is_cmd_from_sd', lambda: wait_for == 'sd_command')
    worker = timers[-1]
    for now in (1., 2., 3.):
        assert worker.callback(now) == now + .05
        assert len(registered) == 2 and cleanup == []
    material._print_cancel['state'] = 'unknown'
    assert worker.callback(4.) == material.printer.get_reactor().NEVER
    assert len(registered) == 1


@pytest.mark.parametrize('failure', ['registration', 'missing_handle', 'activation', 'activation_journal'])
def test_print_cancel_timer_setup_failure_preserves_unknown_fence(tracked_cancel_timers, monkeypatch, failure):
    fixture, registered = tracked_cancel_timers
    machine, binding, cleanup, original_worker = fixture
    material, objects, states, calls, review, request, timers, body, locked = machine
    reactor = material.printer.get_reactor()
    if failure == 'registration':
        monkeypatch.setattr(reactor, 'register_timer', lambda *args: (_ for _ in ()).throw(ValueError('registration fault')))
    elif failure == 'missing_handle':
        monkeypatch.setattr(reactor, 'register_timer', lambda *args: None)
    else:
        def activate(timer, when):
            timer.when = when  # Include scheduling before the exception.
            if failure == 'activation_journal':
                monkeypatch.setattr(material._recovery_storage(), '_write_recovery_json', lambda *args: (_ for _ in ()).throw(OSError('journal fault')))
            raise ValueError('activation fault')
        monkeypatch.setattr(reactor, 'update_timer', activate)
    with pytest.raises(ValueError):
        material._begin_print_cancel('timer-setup', binding)
    assert len(registered) == 1 and cleanup == []
    assert material._print_cancel['state'] == 'unknown'
    assert not material._print_cancel_active()
    if failure.startswith('activation'):
        assert timers[-1].callback(2.) == reactor.NEVER
        assert len(registered) == 1 and cleanup == []


def test_repeated_resolved_cancellations_do_not_accumulate_timers(tracked_cancel_timers, monkeypatch):
    fixture, registered = tracked_cancel_timers
    machine, binding, cleanup, original_worker = fixture
    material, objects, states, calls, review, request, timers, body, locked = machine
    # Isolate timer lifetime from SD close/reopen; retain actual admission,
    # cancellation receipt persistence, dispatch and terminal handling.
    monkeypatch.setattr(material._cancellation(), '_cancel_print_cleanup', lambda *args: None)
    locked[0] = False
    for number in range(20):
        material._begin_print_cancel('timer-repeat-%d' % number, binding)
        assert len(registered) == 2
        timers[-1].callback(float(number))
        assert material._print_cancel['state'] == 'complete'
        assert len(registered) == 1


def test_print_cancel_intent_fences_queued_work_and_waits_for_owner(managed_cancel_intent):
    fixture, binding, cleanup, original_worker = managed_cancel_intent
    material, objects, states, calls, review, request, timers, body, locked = fixture
    material.filament_operation = {'id': 'feed', 'session': material.session_id, 'state': 'running'}
    result = material._begin_print_cancel('cancel-print', binding)
    assert result['state'] == 'pending' and cleanup == []
    assert material.filament_operation['cancel_requested'] is True
    assert objects['virtual_sdcard'].must_pause_work is True
    assert not material._filament_context_valid({'pause_origin': {}}, 1)
    assert not material._idle_for_filament_settings(1)
    with pytest.raises(ValueError, match='cancellation'):
        material.cmd_CHECK_RESUME(FakeCommand())
    worker = timers[-1]
    assert worker.callback(1) == 1.05 and cleanup == []
    locked[0] = False
    assert worker.callback(2) == material.printer.get_reactor().NEVER
    assert material._print_cancel['state'] == 'complete'
    assert not material._cancellation()._print_cancel_unresolved()
    assert material.filament_operation['state'] == 'running'  # Not fabricated as completed.
    before = list(cleanup)
    worker.callback(3)
    with pytest.raises(ValueError, match='Nothing is printing'):
        material._begin_print_cancel('cancel-print', binding)
    assert cleanup == before


@pytest.mark.parametrize('change', ['owner', 'file'])
def test_print_cancel_intent_does_not_cleanup_replaced_job(managed_cancel_intent, change):
    fixture, binding, cleanup, original_worker = managed_cancel_intent
    material, objects, states, calls, review, request, timers, body, locked = fixture
    material._begin_print_cancel('cancel-print', binding)
    if change == 'owner': objects['AFC'] = object()
    else: objects['print_stats'].filename = 'new.gcode'
    locked[0] = False
    timers[-1].callback(2)
    assert material._print_cancel['state'] == 'unknown' and cleanup == []
    assert not material._print_cancel_active()


def test_cancel_cleanup_journal_failure_does_not_prevent_file_and_pause_cleanup(managed_cancel_cleanup):
    fixture, binding, cleanup, original_worker = managed_cancel_cleanup
    material, objects, states, calls, review, request, timers, body, mutex = fixture
    def fail_progress(name, state='running'): raise OSError('progress storage failed')
    result = material._cancellation()._cancel_print_cleanup(binding, fail_progress)
    assert result['state'] == 'complete'
    assert any('progress storage failed' in warning for warning in result['warnings'])
    assert cleanup[:2] == ['M400', 'TURN_OFF_HEATERS']
    assert objects['virtual_sdcard'].current_file is None and binding['handle'].closed
    assert objects['pause_resume'].get_status(1)['is_paused'] is False


def test_print_cancel_waits_for_sd_worker_before_cleanup(managed_cancel_intent):
    fixture, binding, cleanup, original_worker = managed_cancel_intent
    material, objects, states, calls, review, request, timers, body, locked = fixture
    material._begin_print_cancel('cancel-print', binding)
    locked[0] = False
    sd = objects['virtual_sdcard']
    sd.work_timer = object()
    assert timers[-1].callback(2) == 2.05 and cleanup == []
    sd.work_timer = None
    timers[-1].callback(3)
    assert material._print_cancel['state'] == 'complete'


@pytest.mark.parametrize("job_state", ["printing", "paused", "error"])
def test_public_print_cancel_review_is_optional_and_repeat_press_coalesces(managed_cancel_intent, job_state):
    fixture, binding, cleanup, original_worker = managed_cancel_intent
    material, objects, states, calls, review, request, timers, body, locked = fixture
    objects["print_stats"].state = job_state
    count = len(timers)
    reviewed = print_cancel_review(material, binding)
    assert reviewed['file'] == binding['file'] and reviewed['token']
    assert len(timers) == count and cleanup == []
    assert not material._print_cancel_active()
    confirmation = CancelWebRequest(id='stop-now')
    material._handle_print_cancel(confirmation)
    assert confirmation.response['state'] == 'pending'
    assert len(timers) == count + 1 and cleanup == []
    receipt = dict(material._print_cancel)
    material._handle_print_cancel(CancelWebRequest(**reviewed))
    assert material._print_cancel == receipt and len(timers) == count + 1
    locked[0] = False
    timers[-1].callback(material.printer.monotonic())
    assert material._print_cancel['state'] == 'complete'


def test_public_print_cancel_lost_reply_preserves_receipt_without_resubmission(managed_cancel_intent):
    fixture, binding, cleanup, original_worker = managed_cancel_intent
    material, objects, states, calls, review, request, timers, body, locked = fixture
    reviewed = print_cancel_review(material, binding)
    class LostReply(CancelWebRequest):
        def send(self, value): raise OSError('reply disconnected')
    with pytest.raises(ValueError, match='reply disconnected'):
        material._handle_print_cancel(LostReply(**reviewed))
    receipt = dict(material._print_cancel)
    count = len(timers)
    again = CancelWebRequest(**reviewed)
    material._handle_print_cancel(again)
    assert again.response['id'] == receipt['id'] and again.response['state'] == 'pending'
    assert material._print_cancel == receipt and len(timers) == count and cleanup == []


def test_cancel_resolution_finishes_original_open_file_only_after_confirmation(interrupted_print_cancel):
    from pathlib import Path
    fixture, binding, cleanup, original_worker = interrupted_print_cancel
    material, objects, states, calls, review, request, timers, body, locked = fixture
    reviewed = cancel_resolution_review(material)
    assert reviewed['action'] == 'finish_cleanup'
    assert cleanup == []
    locked[0] = True
    confirm_cancel_resolution(material, reviewed)
    assert binding['handle'].closed and objects['print_stats'].state == 'cancelled'
    assert material._print_cancel_resolution['state'] == 'complete'
    assert material._print_cancel['state'] == 'complete'
    assert material._print_cancel_resolution['state'] == 'complete'


def test_cancel_resolution_failure_keeps_result_but_finishes_independent_cleanup(interrupted_print_cancel):
    fixture, binding, cleanup, original_worker = interrupted_print_cancel
    material, objects, states, calls, review, request, timers, body, locked = fixture
    reviewed = cancel_resolution_review(material)
    original = objects['gcode'].run_script_from_command
    def fail_drain(command):
        if command == 'M400': raise ValueError('drain failed')
        original(command)
    objects['gcode'].run_script_from_command = fail_drain
    locked[0] = True
    with pytest.raises(ValueError, match='drain failed'): confirm_cancel_resolution(material, reviewed)
    assert material._print_cancel_resolution['state'] == 'unknown'
    assert material._print_cancel['state'] == 'unknown' and binding['handle'].closed
    objects['gcode'].run_script_from_command = original
    locked[0] = False
    fresh = cancel_resolution_review(material, 'resolve-again')
    locked[0] = True
    confirm_cancel_resolution(material, fresh)
    assert material._print_cancel['state'] == 'complete'


def test_cancel_resolution_finishes_idle_heater_and_pause_cleanup(managed_cancel_intent):
    fixture, binding, cleanup, original_worker = managed_cancel_intent
    material, objects, states, calls, review, request, timers, body, locked = fixture
    material._begin_print_cancel('cancel-print', binding)
    locked[0] = False
    timers[-1].callback(2)
    material._print_cancel.update(state='unknown')
    objects['pause_resume'].get_status(1)['is_paused'] = True
    states['extruder2']['target'] = 100.
    cleanup.clear()
    reviewed = cancel_resolution_review(material)
    assert reviewed['action'] == 'finish_idle_cleanup'
    locked[0] = True
    confirm_cancel_resolution(material, reviewed)
    assert states['extruder2']['target'] == 0
    assert objects['pause_resume'].get_status(1)['is_paused'] is False
    assert material._print_cancel['state'] == 'complete'
    assert not any(command.startswith('_WMP_PRINT_LOWER_BED') for command in cleanup)


def test_cancel_resolution_lost_response_does_not_replace_completed_receipt(interrupted_print_cancel):
    fixture, binding, cleanup, original_worker = interrupted_print_cancel
    material = fixture[0]
    reviewed = cancel_resolution_review(material)
    fixture[-1][0] = True
    command = FakeCommand(REQUEST=json.dumps(reviewed).encode().hex())
    def lose_reply(message): raise OSError('reply lost')
    command.respond_info = lose_reply
    with pytest.raises(OSError, match='reply lost'):
        material.cmd_RESOLVE_PRINT_CANCEL(command)
    assert material._print_cancel['state'] == 'complete'
    assert material._print_cancel_resolution['state'] == 'complete'
    assert material._recovery_attempt.record['continuation']['state'] == 'cancelled'


def test_cancel_generation_retires_toolhead_callback_after_hold_cleared(toolhead_material):
    material, objects, state, scripts, callbacks = toolhead_material
    material.cmd_TOOLHEAD_ACTION(toolhead_command(material))
    material._command_generation = 1
    material._print_cancel = {'state': 'complete'}
    callbacks.pop()(1)
    assert scripts == []
    assert material.toolhead_operation['state'] == 'refused'
    assert 'print cancel' in material.toolhead_operation['message']


def test_cancel_stages_keep_failed_drain_when_heater_cleanup_completes(managed_cancel_intent):
    fixture, binding, cleanup, original_worker = managed_cancel_intent
    material, objects, states, calls, review, request, timers, body, locked = fixture
    original = objects['gcode'].run_script_from_command
    def fail_drain(command):
        if command == 'M400': raise ValueError('drain interrupted')
        original(command)
    objects['gcode'].run_script_from_command = fail_drain
    material._begin_print_cancel('stage-failure', binding)
    locked[0] = False
    timers[-1].callback(2)
    stages = {s['name']: s['state'] for s in material._print_cancel['stages']}
    assert stages == {'stopping': 'complete', 'draining': 'failed', 'cooling': 'complete',
                      'invalidating': 'complete', 'cancelling': 'complete', 'clearing_pause': 'complete'}
    assert material._print_cancel['state'] == 'unknown'
    assert binding['handle'].closed


@pytest.mark.parametrize('script', ['CANCEL_PRINT', 'cancel_print ; stop', 'N17cancel_print',
    'M400\nCANCEL_PRINT\nG28', 'CANCEL_PRINT\nCANCEL_PRINT', 'CANCEL_PRINT OTHER=1'])
def test_legacy_cancel_records_intent_before_mutex_without_batch_side_effects(legacy_cancel_routes, script):
    fixture, binding, cleanup, handlers, forwarded = legacy_cancel_routes
    material, objects, states, calls, review, request, timers, body, locked = fixture
    assert locked[0]  # A service owns commands; original run_script would wait.
    material.filament_operation = {'state': 'running', 'session': material.session_id}
    objects['gcode'].run_script(script)
    assert forwarded == [] and cleanup == []
    assert material._print_cancel['state'] == 'pending'
    assert material._cancellation()._print_cancel_live_binding['handle'] is binding['handle']
    assert material.filament_operation['cancel_requested'] is True
    assert objects['virtual_sdcard'].must_pause_work
    objects['gcode'].run_script(script)  # Same live job coalesces without another worker.
    assert forwarded == []
    locked[0] = False
    timers[-1].callback(1.)
    assert material._print_cancel['state'] == 'complete'
    assert objects['print_stats'].state == 'cancelled'
    assert 'G28' not in cleanup


@pytest.mark.parametrize('script', ['M25', '; CANCEL_PRINT', 'RESPOND MSG="CANCEL_PRINT"',
    'SET_GCODE_VARIABLE MACRO=CANCEL_PRINT VARIABLE=x VALUE=1', 'CANCEL_PRINT1', 'MY_CANCEL_PRINT'])
def test_legacy_cancel_does_not_intercept_other_commands(legacy_cancel_routes, script):
    fixture, binding, cleanup, handlers, forwarded = legacy_cancel_routes
    material, objects, *unused = fixture
    objects['gcode'].run_script(script)
    assert len(forwarded) == 1
    if material._script_command_names(script):
        assert forwarded[0].endswith('\n' + script)
        assert forwarded[0].startswith('WMP_CHECK_SCRIPT_GENERATION ')
    else:
        assert forwarded == [script]
    assert not getattr(material, '_print_cancel', {})


def test_nested_cancel_stops_before_unwinding_and_other_owner_keeps_route(legacy_cancel_routes):
    fixture, binding, cleanup, handlers, forwarded = legacy_cancel_routes
    material, objects, *unused = fixture
    with pytest.raises(ValueError, match='remaining macro commands retired'):
        handlers['CANCEL_PRINT'](FakeCommand())
    assert forwarded == [] and cleanup == []
    objects['openace'] = object()
    objects['gcode'].run_script('M400\nCANCEL_PRINT\nG28')
    handlers['CANCEL_PRINT'](FakeCommand())
    assert forwarded == ['M400\nCANCEL_PRINT\nG28', 'stock-cancel']
    original = objects['gcode'].run_script
    material._cancel_routes_ready()
    assert objects['gcode'].run_script is original


def test_standard_remote_cancel_uses_independent_managed_ingress(legacy_cancel_routes):
    import ast
    from pathlib import Path
    from types import SimpleNamespace
    fixture, binding, cleanup, handlers, forwarded = legacy_cancel_routes
    material, objects, *unused = fixture
    path = Path(__file__).resolve().parents[1] / 'analysis/fw_1.1.13_payload/root/home/t13dp/klipper/klippy/extras/pause_resume.py'
    cls = next(node for node in ast.parse(path.read_text()).body if isinstance(node, ast.ClassDef))
    method = next(node for node in cls.body if isinstance(node, ast.FunctionDef) and node.name == '_handle_cancel_request')
    namespace = {}
    exec(compile(ast.Module(body=[method], type_ignores=[]), str(path), 'exec'), namespace)
    namespace['_handle_cancel_request'](SimpleNamespace(gcode=objects['gcode']), object())
    assert material._print_cancel['state'] == 'pending' and forwarded == [] and cleanup == []


def test_sd_cancel_ingress_waits_for_dispatch_exit_before_cleanup(legacy_cancel_routes):
    fixture, binding, cleanup, handlers, forwarded = legacy_cancel_routes
    material, objects, states, calls, review, request, timers, body, locked = fixture
    sd = objects['virtual_sdcard']
    sd.cmd_from_sd = True
    objects['gcode'].run_script('CANCEL_PRINT')
    locked[0] = False
    assert timers[-1].callback(1.) == 1.05 and cleanup == []
    sd.cmd_from_sd = False
    objects['print_stats'].state = 'error'  # The SD error handler finishes its stack.
    timers[-1].callback(2.)
    assert material._print_cancel['state'] == 'complete' and forwarded == []


@pytest.mark.parametrize('command', ['RESTART', 'FIRMWARE_RESTART'])
@pytest.mark.parametrize('ready', [False, True])
def test_explicit_shutdown_restart_isolated_from_cancel_hold(guarded_legacy_dispatch, command, ready):
    fixture, dispatcher, events, waiting, vendor = guarded_legacy_dispatch
    material = fixture[0]
    material._print_cancel = {'state': 'unknown', 'id': 'keep-evidence'}
    dispatcher.is_printer_ready = ready
    dispatcher.gcode_handlers[command] = lambda gcmd: events.append('restart-request')
    dispatcher.run_script(command.lower() + ' ; explicit recovery')
    assert events == ['restart-request']
    assert material._print_cancel == {'state': 'unknown', 'id': 'keep-evidence'}


def test_shutdown_restart_batch_cannot_bypass_cancel_hold(guarded_legacy_dispatch):
    fixture, dispatcher, events, waiting, vendor = guarded_legacy_dispatch
    material = fixture[0]
    material._print_cancel = {'state': 'pending'}
    dispatcher.is_printer_ready = False
    dispatcher.gcode_handlers['RESTART'] = lambda gcmd: events.append('restart-request')
    with pytest.raises(vendor.CommandError, match='invalidated'):
        dispatcher.run_script('RESTART\nG1 X10')
    assert 'restart-request' not in events and 'move' not in events


@pytest.mark.parametrize('change', ['cancel_pending', 'cancel_complete', 'session', 'owner'])
def test_legacy_batch_queued_before_cancel_cannot_run_after_mutex_wait(guarded_legacy_dispatch, change):
    fixture, dispatcher, events, waiting, vendor = guarded_legacy_dispatch
    material, objects, states, calls, review, request, timers, body, locked = fixture
    def after_wait():
        if change == 'session': material.session_id = 'new-session'
        elif change == 'owner': objects['openace'] = object()
        else:
            locked[0] = False
            dispatcher.run_script('CANCEL_PRINT')
            assert material._print_cancel['state'] == 'pending'
            if change == 'cancel_complete':
                timers[-1].callback(2.)
                assert material._print_cancel['state'] == 'complete'
    waiting[0] = after_wait
    with pytest.raises(vendor.CommandError): dispatcher.run_script('M104 S220\nG1 X10')
    assert 'heat' not in events and 'move' not in events and 'stock-cancel' not in events


@pytest.mark.parametrize('state', ['pending', 'unknown'])
@pytest.mark.parametrize('script', ['M104 S220\nG1 X10', 'TURN_OFF_HEATERS\nG1 X10',
    'WMP_RESOLVE_PRINT_CANCEL REQUEST=abcd\nM104 S220'])
def test_cancel_hold_rejects_entire_non_resolution_batch(guarded_legacy_dispatch, state, script):
    fixture, dispatcher, events, waiting, vendor = guarded_legacy_dispatch
    material, *unused = fixture
    material._print_cancel = {'state': state}
    if state == 'pending':
        with pytest.raises(vendor.CommandError): dispatcher.run_script(script)
        assert not set(events).intersection({'heat', 'move', 'resolution', 'heaters-off'})
    else:
        dispatcher.run_script(script)
        assert 'move' in events or 'heat' in events


@pytest.mark.parametrize('script,event', [('TURN_OFF_HEATERS', 'heaters-off'),
    ('; reviewed cleanup\nWMP_RESOLVE_PRINT_CANCEL REQUEST=abcd', 'resolution'), ('M112', 'emergency-stop')])
def test_cancel_hold_keeps_scoped_cleanup_and_emergency_available(guarded_legacy_dispatch, script, event):
    fixture, dispatcher, events, waiting, vendor = guarded_legacy_dispatch
    material, *unused = fixture
    material._print_cancel = {'state': 'unknown'}
    dispatcher.run_script(script)
    assert events == [event]


def test_script_queued_during_hold_is_retired_even_if_hold_clears_before_dispatch(guarded_legacy_dispatch):
    fixture, dispatcher, events, waiting, vendor = guarded_legacy_dispatch
    material, *unused = fixture
    material._command_generation = 1
    material._print_cancel = {'state': 'pending'}
    def complete():
        material._command_generation = 2
        material._print_cancel = {'state': 'complete'}
    waiting[0] = complete
    with pytest.raises(vendor.CommandError): dispatcher.run_script('M104 S220\nG1 X10')
    assert 'heat' not in events and 'move' not in events
    events.clear()
    dispatcher.run_script('M104 S220\nG1 X10')  # Fresh command after cleanup.
    assert events == ['heat', 'move']


def test_cancel_during_first_command_retires_remaining_script_lines(guarded_legacy_dispatch):
    fixture, dispatcher, events, waiting, vendor = guarded_legacy_dispatch
    material, *unused = fixture
    def heated(command):
        events.append('accepted-heat-finished')
        material._command_generation = 1
        material._print_cancel = {'state': 'pending'}
    dispatcher.gcode_handlers['M104'] = heated
    with pytest.raises(vendor.CommandError): dispatcher.run_script('M104 S220\n; next command must not run\nG1 X10')
    assert 'accepted-heat-finished' in events and 'move' not in events
