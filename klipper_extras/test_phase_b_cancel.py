"""Cancellation remains available without diagnostic storage or unsafe travel."""
import pytest

pytest_plugins = ['test_wm_material']


def test_nested_cancel_retires_inner_and_outer_macro_tails(guarded_legacy_dispatch):
    fixture, dispatcher, events, waiting, vendor = guarded_legacy_dispatch
    material, objects, *unused = fixture
    dispatcher.run_script_from_command = lambda script: vendor.GCodeDispatch.run_script_from_command(dispatcher, script)
    dispatcher.gcode_handlers['INNER'] = lambda command: dispatcher.run_script_from_command('CANCEL_PRINT\nG1 X99')
    dispatcher.gcode_handlers['OUTER'] = lambda command: dispatcher.run_script_from_command('INNER\nM104 S250')
    with pytest.raises(vendor.CommandError, match='remaining macro commands retired'):
        dispatcher.run_script('OUTER\nG1 X100')
    assert objects['virtual_sdcard'].must_pause_work
    assert material._print_cancel['state'] == 'pending'
    assert not set(events).intersection({'move', 'heat', 'stock-cancel'})
    # The retained SD error callback may submit CANCEL_PRINT again; same-job
    # cancellation coalesces rather than becoming a second cleanup operation.
    request = material._print_cancel['id']
    dispatcher.run_script('CANCEL_PRINT')
    assert material._print_cancel['id'] == request


def test_fast_fence_dispatches_only_original_commands(guarded_legacy_dispatch):
    fixture, dispatcher, events, waiting, vendor = guarded_legacy_dispatch
    dispatcher.gcode_handlers['WMP_CHECK_SCRIPT_GENERATION'] = lambda command: pytest.fail('synthetic guard dispatched')
    dispatcher.run_script('G1 X1\n; comment\nG1 X2')
    assert events == ['move', 'move']


@pytest.mark.parametrize('script', [
    'M118 Idle timeout, all heaters off\nSET_HEATER_TEMPERATURE HEATER=extruder TARGET=0\nSET_HEATER_TEMPERATURE HEATER=extruder1 TARGET=0',
    'M104 S0\nM140 S0',
    'TURN_OFF_HEATERS\nRESPOND MSG="Cooling"',
])
def test_live_cancel_allows_multiline_cooling(guarded_legacy_dispatch, script):
    fixture, dispatcher, events, waiting, vendor = guarded_legacy_dispatch
    material = fixture[0]
    material._print_cancel = {'state': 'pending'}
    for name in ('M118', 'RESPOND', 'SET_HEATER_TEMPERATURE', 'M104', 'M140'):
        dispatcher.gcode_handlers[name] = lambda command: events.append(command.get_command())
    dispatcher.run_script(script)
    assert len(events) == len(script.splitlines())


@pytest.mark.parametrize('tail', ['G1 X5', 'M104 S200', 'SET_HEATER_TEMPERATURE HEATER=extruder TARGET=200',
    'SET_HEATER_TEMPERATURE HEATER=extruder TARGET=0 TARGET=200'])
def test_cooling_does_not_authorize_movement_or_heating_tail(guarded_legacy_dispatch, tail):
    fixture, dispatcher, events, waiting, vendor = guarded_legacy_dispatch
    fixture[0]._print_cancel = {'state': 'pending'}
    with pytest.raises(vendor.CommandError, match='invalidated'):
        dispatcher.run_script('TURN_OFF_HEATERS\n' + tail)
    assert events == []


def test_nonmotion_housekeeping_is_restored_without_travel(managed_cancel_cleanup):
    fixture, binding, cleanup, original_worker = managed_cancel_cleanup
    material = fixture[0]
    material._cancellation()._cancel_print_cleanup(binding)
    for command in ('M107', 'BED_MESH_CLEAR', 'M220 S100', 'RESET_FLOW_EXTRUDER',
                    'SET_VELOCITY_LIMIT VELOCITY=500 ACCEL=10000', 'SET_IDLE_TIMEOUT TIMEOUT=600',
                    '_WMP_CASE_LIGHT_PRINT_END'):
        assert command in cleanup
    assert not any(command.startswith('SAVE_VARIABLE') for command in cleanup)
    assert 'M84' not in cleanup
    assert not set(command.split()[0] for command in cleanup).intersection(
        {'G0', 'G1', 'G28', 'E_axis_move', 'WIPE_NOZZLE', 'PARK_CURRENT_TOOL'})


def test_cancel_completes_after_retained_sd_error_unwind(managed_cancel_intent):
    fixture, binding, cleanup, original_worker = managed_cancel_intent
    material, objects, states, calls, review, request, timers, body, locked = fixture
    sd, stats = objects['virtual_sdcard'], objects['print_stats']
    reactor, gcode = material.printer.get_reactor(), objects['gcode']
    failure = 'Command invalidated by cancellation or restart; review again'
    dispatched = []
    def dispatch(line):
        dispatched.append(line)
        material._begin_print_cancel('screen-stop-during-command', binding)
        if line != 'CANCEL_PRINT':
            raise gcode.error(failure)
        # Retained SD on_error submits Cancel again; it coalesces the same job.
    gcode.run_script = dispatch
    locked[0] = False
    sd.do_resume()
    original_worker(reactor.monotonic())
    assert dispatched == ['G1 X2', 'CANCEL_PRINT']
    assert stats.state == 'error' and stats.print_start_time is None
    assert sd.current_file is binding['handle'] and not binding['handle'].closed
    assert not sd.is_active() and not sd.is_cmd_from_sd()

    timers[-1].callback(reactor.monotonic())  # Deferred command-owned cleanup.
    assert material._print_cancel['state'] == 'complete'
    assert {'name': 'cancelling', 'state': 'complete'} in material._print_cancel['stages']
    assert sd.current_file is None and binding['handle'].closed
    assert not sd.is_active() and not sd.is_cmd_from_sd()
    assert not objects['pause_resume'].get_status(1)['is_paused']
    assert stats.state == 'error' and stats.error_message == failure
    assert not set(command.split()[0] for command in cleanup).intersection(
        {'G0', 'G1', 'G28', 'PARK_CURRENT_TOOL', 'UNLOCK', 'LOCK'})


@pytest.mark.parametrize('changed', ['active', 'sd-command', 'replacement', 'printing'])
def test_error_label_does_not_substitute_for_confirmed_sd_stop(managed_cancel_cleanup, changed):
    from io import StringIO
    fixture, binding, cleanup, original_worker = managed_cancel_cleanup
    material, objects, states, calls, review, request, timers, body, locked = fixture
    sd, stats = objects['virtual_sdcard'], objects['print_stats']
    stats.note_error('original print failure')
    original = sd.do_cancel
    replacement = StringIO('G1 X99\n')
    def cancel():
        original()
        if changed == 'active': sd.work_timer = object()
        elif changed == 'sd-command': sd.cmd_from_sd = True
        elif changed == 'replacement': sd.current_file = replacement
        else: stats.state = 'printing'
    sd.do_cancel = cancel
    phases = []
    with pytest.raises(ValueError):
        material._cancellation()._cancel_print_cleanup(binding, lambda *stage: phases.append(stage))
    assert ('cancelling', 'complete') not in phases
    assert ('cancelling', 'failed') in phases
    if changed == 'replacement':
        assert sd.current_file is replacement and not replacement.closed


def test_cancel_resolution_can_finish_original_open_error_file(interrupted_print_cancel):
    from test_wm_material import cancel_resolution_review, confirm_cancel_resolution
    fixture, binding, cleanup, original_worker = interrupted_print_cancel
    material, objects, states, calls, review, request, timers, body, locked = fixture
    objects['print_stats'].note_error('cancel interrupted a tool change')
    reviewed = cancel_resolution_review(material)
    assert reviewed['action'] == 'finish_cleanup' and not cleanup
    locked[0] = True
    confirm_cancel_resolution(material, reviewed)
    assert binding['handle'].closed and objects['virtual_sdcard'].current_file is None
    assert material._print_cancel['state'] == 'complete'
    assert objects['print_stats'].state == 'error'

