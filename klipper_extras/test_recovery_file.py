"""Recovery handoff uses the retained vendor SD loader, without running a print."""
import hashlib
import importlib.util
import os
from contextlib import nullcontext
from pathlib import Path
from types import SimpleNamespace as NS
import pytest
from wm_material import WMMaterial
from wmp_print_cancel import PrintCancellation

SOURCE = Path(__file__).resolve().parents[1] / 'analysis/fw_1.1.13_payload/root/home/t13dp/klipper/klippy/extras/virtual_sdcard.py'


@pytest.fixture
def file_machine(tmp_path):
    if not SOURCE.exists():
        pytest.skip('retained vendor SD loader unavailable')
    spec = importlib.util.spec_from_file_location('recovery_vendor_sd', SOURCE)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    events = []
    sd = module.VirtualSD.__new__(module.VirtualSD)
    sd.sdcard_dirname = str(tmp_path)
    sd.current_file = sd.work_timer = None
    sd.file_position = sd.file_size = 0
    sd.cmd_from_sd = False
    sd.print_stats = NS(reset=lambda: events.append('reset'),
                        set_current_file=lambda name: events.append(('selected', name)))
    def command(name, line, args):
        return NS(error=lambda message: ValueError(message), respond_raw=lambda msg: events.append(('response', msg)),
                  get_int=lambda key, **kwargs: int(args[key]))
    gcode = NS(get_mutex=lambda: NS(test=lambda: True), create_gcode_command=command,
               error=lambda msg: ValueError(msg))
    objects = {'gcode': gcode, 'virtual_sdcard': sd}
    reactor = NS(monotonic=lambda: 1., pause=lambda when: None)
    printer = NS(lookup_object=lambda name, default=None: objects.get(name, default),
                 get_reactor=lambda: reactor, send_event=lambda name: events.append(name))
    sd.printer = printer
    sd.gcode = gcode
    material = WMMaterial.__new__(WMMaterial)
    material.printer = printer
    objects["wm_material"] = material
    def make(name='job.gcode'):
        path = tmp_path / name
        path.parent.mkdir(parents=True, exist_ok=True)
        prefix = '; café\r\n'.encode()
        content = prefix + b'G1 X1\nG1 X2\n'
        path.write_bytes(content)
        return {'file': {'path': name, 'size': len(content), 'modified': path.stat().st_mtime,
                         'sha256': hashlib.sha256(content).hexdigest()}, 'file_position': len(prefix)}, path
    yield material, sd, objects, events, reactor, make
    if sd.current_file is not None:
        sd.current_file.close()


def test_clear_cancelled_uses_vendor_sd_reset_and_print_stats(file_machine):
    material, sd, objects, events, _, make = file_machine
    _, path = make()
    source = SOURCE.with_name('print_stats.py')
    if not source.is_file():
        pytest.skip('retained vendor print statistics unavailable')
    spec = importlib.util.spec_from_file_location('vendor_print_stats', source)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    stats = module.PrintStats.__new__(module.PrintStats)
    stats.reset()
    stats.state, stats.filename = 'cancelled', path.name
    sd.print_stats = objects['print_stats'] = stats
    sd.file_position = sd.file_size = path.stat().st_size
    material.printer.is_shutdown = lambda: False
    owner = NS(printer=material.printer, session_id='wm', print_submission={},
               _recovery_lifecycle=lambda: NS(_recovery_attempt_unresolved=lambda: False))
    cancellation = PrintCancellation(owner)
    cancellation._print_cancel = dict(session='wm', id='cancel1', file=path.name, state='complete')
    cancellation._clearable_cancel = ('cancel1', 0)

    def reset_event(name):
        events.append(name)
        cancellation.note_sd_reset()

    def dispatch(command):
        assert command == 'SDCARD_RESET_FILE'
        sd.cmd_SDCARD_RESET_FILE(NS(error=ValueError))

    material.printer.send_event = reset_event
    objects['pause_resume'] = NS(get_status=lambda _: {'is_paused': False})
    objects['webhooks'] = NS(get_status=lambda _: {'state': 'ready'})
    objects['gcode'].get_mutex = nullcontext
    objects['gcode'].run_script_from_command = dispatch
    replies = []
    fields = {'session': 'wm', 'id': 'cancel1'}
    request = NS(get_str=lambda key, default=None: fields.get(key, default),
                 error=ValueError, send=replies.append)

    cancellation._handle_clear_cancelled(request)
    assert (stats.state, stats.filename) == ('standby', '')
    assert (sd.file_position, sd.file_size) == (0, 0)
    assert path.is_file()
    assert replies == [dict(state='complete')]
    with pytest.raises(ValueError, match='No cancelled print'):
        cancellation._handle_clear_cancelled(request)
    assert events == ['virtual_sdcard:reset_file']


@pytest.mark.parametrize('name', ['job.gcode', 'models/Part One.gcode', 'models/Grün.gcode'])
def test_recovery_loads_exact_nested_file_and_seeks_without_start(file_machine, name):
    material, sd, objects, events, reactor, make = file_machine
    execution, path = make(name)
    assert material._recovery_select_file(execution, lambda: None) == {
        'file': name, 'file_position': execution['file_position']}
    assert sd.current_file.readline() == 'G1 X1\n'
    assert sd.file_position == execution['file_position']
    assert ('selected', name) in events
    assert sd.work_timer is None
    assert not any(event[0] == 'response' for event in events if isinstance(event, tuple))


def test_recovery_silences_only_internal_selection_announcements(file_machine):
    material, sd, objects, events, reactor, make = file_machine
    execution, path = make()
    loader = sd._load_file
    def with_notice(command, filename, **kwargs):
        loader(command, filename, **kwargs)
        command.respond_raw('Unrelated loader notice')
    sd._load_file = with_notice
    material._recovery_select_file(execution, lambda: None)
    assert ('response', 'Unrelated loader notice') in events
    assert [x for x in events if isinstance(x, tuple) and x[0] == 'response'] == [
        ('response', 'Unrelated loader notice')]
    # Ordinary file selection still emits the stock announcements.
    events.clear()
    sd._reset_file()
    command = objects['gcode'].create_gcode_command('M23', 'M23 job.gcode', {})
    loader(command, execution['file']['path'])
    assert ('response', 'File selected') in events
    assert any(x[0] == 'response' and x[1].startswith('File opened:')
               for x in events if isinstance(x, tuple))


def test_single_checkpoint_handoff_checks_identity_without_rescanning(file_machine):
    material, sd, _, _, reactor, make = file_machine
    execution, _ = make('models/Grün.gcode')
    del execution['file']['sha256']
    reactor.pause = lambda _: pytest.fail('single-checkpoint handoff must not scan the file')
    material._recovery_select_file(execution, lambda: None)
    assert sd.current_file.readline() == 'G1 X1\n'
    assert sd.work_timer is None


def test_checkpoint_retires_after_the_bound_file_dispatches(file_machine):
    material, sd, _, _, _, make = file_machine
    execution, _ = make()
    material._recovery_select_file(execution, lambda: None)
    evidence = material._execution_evidence()
    evidence._execution_stopped = False
    evidence._execution_next_capture_time = 10.
    position = execution['file_position']
    evidence._arm_checkpoint_continuation(sd, dict(execution, clearance_z=3.))
    retired = []
    material._recovery_storage()._retire_power_loss_checkpoint = lambda: retired.append(True)
    foreign = (sd, object(), position, position + 6, '')
    evidence._execution_sd_boundary = lambda: foreign
    evidence._execution_command_completed(foreign)
    assert retired == []

    boundary = (sd, sd.current_file, position, position + 6, '')
    evidence._execution_sd_boundary = lambda: boundary
    evidence._execution_command_completed(boundary)
    evidence._execution_command_completed(boundary)
    assert retired == [True]


@pytest.mark.parametrize('offset', [0, -1, True, 2, 999])
def test_recovery_bad_offset_does_not_reset_or_select(file_machine, offset):
    material, sd, objects, events, reactor, make = file_machine
    execution, path = make()
    execution['file_position'] = offset
    with pytest.raises(ValueError): material._recovery_select_file(execution, lambda: None)
    assert events == [] and sd.current_file is None


def test_recovery_file_hash_detects_same_metadata_changed_content(file_machine):
    material, sd, objects, events, reactor, make = file_machine
    execution, path = make()
    before = path.stat()
    path.write_bytes(path.read_bytes().replace(b'X1', b'X9'))
    os.utime(path, ns=(before.st_atime_ns, before.st_mtime_ns))
    with pytest.raises(ValueError, match='content changed'):
        material._recovery_select_file(execution, lambda: None)
    assert events == []


def test_recovery_file_refuses_another_selected_file(file_machine):
    material, sd, objects, events, reactor, make = file_machine
    execution, path = make()
    _, other = make('other.gcode')
    sd.current_file = other.open()
    with pytest.raises(ValueError, match='Another selected file'):
        material._recovery_select_file(execution, lambda: None)
    assert not sd.current_file.closed and events == []


def test_recovery_loader_wrong_descriptor_is_rejected(file_machine):
    material, sd, objects, events, reactor, make = file_machine
    execution, path = make()
    _, other = make('other.gcode')
    original = sd._load_file
    def load(*args, **kwargs):
        original(*args, **kwargs)
        sd.current_file.close()
        sd.current_file = other.open()
    sd._load_file = load
    with pytest.raises(ValueError, match='active file changed'):
        material._recovery_select_file(execution, lambda: None)
    assert sd.work_timer is None and sd.file_position == 0


def test_recovery_ignored_seek_is_rejected(file_machine):
    material, sd, objects, events, reactor, make = file_machine
    execution, path = make()
    sd.cmd_M26 = lambda command: None
    with pytest.raises(ValueError, match='seek was not confirmed'):
        material._recovery_select_file(execution, lambda: None)
    assert sd.work_timer is None


def test_recovery_owner_change_during_hash_prevents_selection(file_machine):
    material, sd, objects, events, reactor, make = file_machine
    execution, path = make()
    changed = [False]
    reactor.pause = lambda when: changed.__setitem__(0, True)
    def guard():
        if changed[0]: raise ValueError('owner changed')
    with pytest.raises(ValueError, match='owner changed'):
        material._recovery_select_file(execution, guard)
    assert events == [] and sd.current_file is None


@pytest.fixture
def accounting_machine(file_machine):
    material, sd, objects, events, reactor, make = file_machine
    execution, path = make()
    material._recovery_select_file(execution, lambda: None)
    source = SOURCE.with_name('print_stats.py')
    spec = importlib.util.spec_from_file_location('recovery_vendor_print_stats', source)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    stats = module.PrintStats.__new__(module.PrintStats)
    clock = [1000.]
    extrusion = [75.]
    reactor.monotonic = lambda: clock[0]
    stats.reactor = reactor
    stats.gcode_move = NS(get_status=lambda now: {'position': NS(e=extrusion[0]), 'extrude_factor': 1.})
    stats.reset()
    stats.set_current_file(execution['file']['path'])
    sd.print_stats = objects['print_stats'] = stats
    execution.update(total_duration=541.5, print_duration=500., filament_used=123., job_fingerprint='b' * 16)
    return material, sd, stats, execution, clock, extrusion


def test_recovery_accounting_preserves_elapsed_pause_and_extrusion(accounting_machine):
    material, sd, stats, execution, clock, extrusion = accounting_machine
    assert material._recovery_start_accounting(execution, lambda: None)
    assert sd.work_timer is None
    assert stats.get_status(clock[0])['total_duration'] == 541.5
    assert stats.get_status(clock[0])['print_duration'] == 500.
    assert stats.get_status(clock[0])['filament_used'] == 123.
    # Actual SD worker calls note_start again. It must not erase recovered time.
    stats.note_start()
    clock[0] += 10.
    extrusion[0] += 4.
    state = stats.get_status(clock[0])
    assert (state['total_duration'], state['print_duration'], state['filament_used']) == (551.5, 510., 127.)
    stats.note_pause()
    clock[0] += 20.
    assert stats.get_status(clock[0])['print_duration'] == 510.
    stats.note_start()
    clock[0] += 5.
    stats.note_complete()
    state = stats.get_status(clock[0])
    assert (state['total_duration'], state['print_duration'], state['filament_used']) == (576.5, 515., 127.)
    assert state['state'] == 'complete'


@pytest.mark.parametrize('key,value', [('total_duration', -1), ('total_duration', float('nan')),
    ('print_duration', 600), ('print_duration', -1), ('print_duration', True), ('filament_used', float('inf'))])
def test_recovery_accounting_rejects_invalid_checkpoint_before_start(accounting_machine, key, value):
    material, sd, stats, execution, clock, extrusion = accounting_machine
    execution[key] = value
    with pytest.raises(ValueError): material._recovery_start_accounting(execution, lambda: None)
    assert stats.state == 'standby' and stats.print_start_time is None


@pytest.mark.parametrize('change', ['filename', 'position', 'active', 'already_started'])
def test_recovery_accounting_requires_exact_idle_file(accounting_machine, change):
    material, sd, stats, execution, clock, extrusion = accounting_machine
    if change == 'filename': stats.filename = 'other.gcode'
    elif change == 'position': sd.file_position += 1
    elif change == 'active': sd.work_timer = object()
    else: stats.note_start()
    with pytest.raises(ValueError, match='selected idle checkpoint'):
        material._recovery_start_accounting(execution, lambda: None)
    assert stats.total_duration == 0.


def test_recovery_accounting_does_not_retry_an_unacknowledged_start(accounting_machine):
    material, sd, stats, execution, clock, extrusion = accounting_machine
    original = stats.note_start
    def start():
        original()
        raise RuntimeError('lost start acknowledgement')
    stats.note_start = start
    with pytest.raises(RuntimeError): material._recovery_start_accounting(execution, lambda: None)
    with pytest.raises(ValueError): material._recovery_start_accounting(execution, lambda: None)
    assert sd.work_timer is None and stats.state == 'printing'


@pytest.fixture
def worker_machine(accounting_machine, tmp_path, monkeypatch):
    from wm_material import RecoveryAttempt
    from wmp_plr_attempt import RecoveryLifecycle
    actor = object()
    monkeypatch.setattr(RecoveryLifecycle, "_current_actor", staticmethod(lambda: actor))
    material, sd, stats, execution, clock, extrusion = accounting_machine
    material.session_id = 'current'
    material.profile_path = str(tmp_path / 'profile.ini')
    material._restore_recovery_attempt()
    material._recovery_start_accounting(execution, lambda: None)
    reactor = material.printer.get_reactor()
    reactor.NEVER, reactor.NOW = 1e30, 0.
    timers, events = [], []
    def register(callback, when):
        timer = NS(callback=callback, when=when)
        timers.append(timer)
        events.append('registered')
        return timer
    reactor.register_timer = register
    reactor.update_timer = lambda timer, when: (events.append('activated'), setattr(timer, 'when', when))
    reactor.unregister_timer = lambda timer: events.append('unregistered')
    mutex = [True]
    material.printer.lookup_object('gcode').get_mutex = lambda: NS(test=lambda: mutex[0])
    sd.on_error_gcode = NS(render=lambda: 'CANCEL_PRINT')
    def body(now):
        events.append('body')
        sd.work_timer = None
        stats.state = 'complete'
        return reactor.NEVER
    sd.work_handler = body
    request = dict(id='recover', session='current', file=execution['file']['path'])
    review = {'machine': {'session': 'current'}, 'execution': execution}
    checkpoint = {"file_position": execution["file_position"], "clearance_z": 12.,
                  "route": {"owner": "standalone"}, "file": execution["file"], "probe_head": 2}
    # No real lookahead queue here: accept the deposition observer as installed.
    material._execution_evidence()._install_deposition_observer = lambda: True
    material._execution_evidence()._verify_deposition_observer = lambda envelope, record: None
    stages = [('start_file', lambda: material._recovery_queue_worker(execution, lambda: None, checkpoint=checkpoint),
               lambda: sd.work_timer is not None)]
    return material, sd, reactor, timers, events, mutex, request, review, stages


def test_recovery_worker_waits_for_persisted_completion_and_mutex_release(worker_machine):
    material, sd, reactor, timers, events, mutex, request, review, stages = worker_machine
    original = material._recovery_attempt.persist
    def persist(receipt):
        if timers:
            assert timers[0].callback(1.) == reactor.NEVER
        original(receipt)
    material._recovery_attempt.persist = persist
    receipt = material._run_recovery_stages(request, review, stages)
    assert receipt['state'] == 'complete' and events == ['registered', 'activated']
    assert timers[0].callback(1.) == 1.001 and 'body' not in events
    mutex[0] = False
    assert timers[0].callback(2.) == reactor.NEVER
    assert events == ['registered', 'activated', 'body']


@pytest.mark.parametrize('failure', ['persist', 'activate', 'register_lost_reply', 'verify'])
def test_recovery_worker_handoff_failure_never_executes_body(worker_machine, failure):
    material, sd, reactor, timers, events, mutex, request, review, stages = worker_machine
    if failure == 'persist':
        original = material._recovery_attempt.persist
        def persist(receipt):
            if receipt['state'] == 'complete': raise OSError('disk failed')
            original(receipt)
        material._recovery_attempt.persist = persist
    elif failure == 'activate':
        original = reactor.update_timer
        def activate(timer, when):
            original(timer, when)
            raise RuntimeError('lost activation reply')
        reactor.update_timer = activate
    elif failure == 'register_lost_reply':
        original = reactor.register_timer
        def register(callback, when):
            original(callback, when)
            raise RuntimeError('lost registration reply')
        reactor.register_timer = register
    else:
        stages[0] = (stages[0][0], stages[0][1], lambda: False)
    with pytest.raises((ValueError, RuntimeError, OSError)):
        material._run_recovery_stages(request, review, stages)
    assert material._recovery_attempt.record['state'] == 'unknown'
    mutex[0] = False
    for timer in timers:
        assert timer.callback(2.) == reactor.NEVER
    assert 'body' not in events and sd.work_timer is None
    assert material._recovery_pending_worker is None


def test_recovery_worker_stop_after_final_stage_prevents_activation(worker_machine):
    material, sd, reactor, timers, events, mutex, request, review, stages = worker_machine
    checks = iter([False, True])
    with pytest.raises(ValueError, match='stopped before worker activation'):
        material._run_recovery_stages(request, review, stages, lambda: next(checks))
    assert sd.work_timer is None and 'activated' not in events
    assert material._recovery_attempt.record['state'] == 'unknown'


def test_recovery_worker_unregister_failure_still_disarms_callback(worker_machine):
    material, sd, reactor, timers, events, mutex, request, review, stages = worker_machine
    stages[0] = (stages[0][0], stages[0][1], lambda: False)
    def unregister(timer): raise RuntimeError('unregister failed')
    reactor.unregister_timer = unregister
    with pytest.raises(ValueError): material._run_recovery_stages(request, review, stages)
    mutex[0] = False
    assert timers[0].callback(2.) == reactor.NEVER
    assert material._recovery_attempt.record['cleanup']['state'] == 'unknown'
    assert sd.work_timer is None and 'body' not in events


def test_recovery_duplicate_request_does_not_disarm_accepted_worker(worker_machine):
    material, sd, reactor, timers, events, mutex, request, review, stages = worker_machine
    material._run_recovery_stages(request, review, stages)
    with pytest.raises(ValueError, match='already attempted'):
        material._run_recovery_stages(request, review, stages)
    assert sd.work_timer is timers[0]
    mutex[0] = False
    timers[0].callback(2.)
    assert events.count('body') == 1


def test_single_checkpoint_worker_arms_the_selected_file_without_a_fingerprint(worker_machine):
    material, sd, reactor, timers, events, mutex, request, review, _stages = worker_machine
    execution = dict(review["execution"])
    execution.pop("job_fingerprint", None)
    position = execution["file_position"]
    checkpoint = {"file_position": position, "clearance_z": 12., "route": {"owner": "standalone"},
                  "file": execution["file"], "probe_head": 2}
    evidence = material._execution_evidence()
    evidence._install_deposition_observer = lambda: True
    evidence._write_power_loss_checkpoint(checkpoint)
    path = Path(evidence._power_loss_checkpoint_path())
    stages = [("start_file", lambda: material._recovery_queue_worker(
        execution, lambda: None, checkpoint=checkpoint), lambda: sd.work_timer is not None)]
    receipt = material._run_recovery_stages(request, review, stages)
    assert receipt["state"] == "complete" and "checkpoint" not in receipt
    assert material._execution_evidence()._continued_checkpoint == (sd, sd.current_file, position)
    assert events == ["registered", "activated"]
    assert timers[0].callback(1.) == 1.001
    assert evidence._continued_checkpoint is not None and path.exists()
    assert evidence._deposition_envelope.record == {"max_z": 12.}
    evidence._print_recovery_error = "sampling unavailable"
    boundary = (sd, sd.current_file, position, position + 1, material.session_id)
    evidence._execution_sd_boundary = lambda: boundary
    evidence._execution_command_completed(boundary)
    assert evidence._continued_checkpoint is None and not path.exists()
