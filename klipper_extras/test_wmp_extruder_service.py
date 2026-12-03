"""No-printer checks for the bounded E provider and WM+-owned dispatch journal."""
import json
from types import SimpleNamespace
import pytest
from wmp_extruder_service import ExtruderService


class Gcode:
    def __init__(self):
        self.commands = []
        self.fail = ''
    def register_command(self, *args, **kw): pass
    def run_script_from_command(self, script):
        self.commands.append(script)
        if script.startswith(self.fail) and self.fail:
            raise RuntimeError('native safety failure')


class Printer:
    def __init__(self):
        self.gcode = Gcode()
        self.move = SimpleNamespace(saved_states={}, get_status=lambda now: {
            'extrude_factor': .5, 'speed_factor': 2.0})
        self.objects = {'gcode': self.gcode, 'gcode_move': self.move,
                        'toolhead': SimpleNamespace(get_status=lambda now: {'extruder': 'extruder2'}),
                        'print_stats': SimpleNamespace(get_status=lambda now: {'state': 'standby'}),
                        'extruder2': SimpleNamespace(get_status=lambda now: {'can_extrude': True})}
        self.ready = []
    def lookup_object(self, key, default=None): return self.objects.get(key, default)
    def register_event_handler(self, key, callback): self.ready.append(callback)
    def get_reactor(self): return SimpleNamespace(monotonic=lambda: 1, register_callback=lambda cb: cb(1))


def service(tmp_path):
    printer = Printer()
    owner = SimpleNamespace(printer=printer, profile_path=str(tmp_path/'filaments.json'),
                            session_id='session', _filament_checks={'h2': True},
                            filament_operation={}, toolhead_operation={},
                            _attachment=lambda now: {'state': 'attached', 'head': 'h2'})
    return ExtruderService(owner)


def test_physical_recipe_compensates_overrides_and_restores_without_replay(tmp_path):
    svc = service(tmp_path)
    result = svc.move('h2', -20, 300, 'run')
    commands = svc.printer.gcode.commands
    assert result['dispatch'] == 'completed'
    assert result['settled_mm'] == -20
    assert result['barrier'] == 'settled' and result['parser'] == 'restored'
    assert commands[1:4] == ['M83', 'G1 E-40 F150', 'M400']
    assert commands[-1].endswith(' MOVE=0')
    assert not any('M221' in cmd or 'G92' in cmd for cmd in commands)


def test_native_move_failure_keeps_unknown_partial_receipt_and_propagates(tmp_path):
    svc = service(tmp_path)
    svc.printer.gcode.fail = 'G1'
    with pytest.raises(RuntimeError) as caught:
        svc.move('h2', 20, 300, 'run')
    receipt = caught.value.bounded_e_result
    assert receipt['execution_id'] == 'run'
    assert receipt['dispatch'] == 'submitted' and receipt['settled_mm'] is None
    assert receipt['parser'] == 'restored'
    assert svc.printer.gcode.commands[-1].endswith(' MOVE=0')


def test_unavailable_configured_backend_does_not_fall_back(tmp_path):
    svc = service(tmp_path)
    svc.printer.objects['openace'] = object()
    with pytest.raises(ValueError, match='not ready'): svc.submit('session', 'r', 'h2', 20)
    assert not svc.printer.gcode.commands


@pytest.mark.parametrize('distance', [0, 51, -51, float('nan'), float('inf')])
def test_invalid_move_never_dispatches(tmp_path, distance):
    svc = service(tmp_path)
    with pytest.raises(ValueError): svc.move('h2', distance, 300, 'run')
    assert not svc.printer.gcode.commands


def test_move_error_remains_primary_when_restoration_also_fails(tmp_path):
    svc = service(tmp_path)
    original = svc.printer.gcode.run_script_from_command
    def run(command):
        if command.startswith('G1'):
            raise RuntimeError('original native failure')
        if command.startswith('RESTORE'):
            raise ValueError('restore failed')
        original(command)
    svc.printer.gcode.run_script_from_command = run
    with pytest.raises(RuntimeError, match='original native failure') as error:
        svc.move('h2', 10, 300, 'run')
    assert error.value.bounded_e_result['parser'] == 'failed'
    assert error.value.bounded_e_result['barrier'] == 'settled'
    assert error.value.bounded_e_result['settled_mm'] is None


def test_restoration_failure_keeps_completed_distance(tmp_path):
    svc = service(tmp_path)
    svc.printer.gcode.fail = 'RESTORE'
    with pytest.raises(RuntimeError):
        svc.submit('session', 'request', 'h2', 10)
    assert svc.result['state'] == 'unknown'
    assert svc.result['settled_mm'] == 10


@pytest.mark.parametrize('payload', ['[]', '{"version":1,"records":{"bad":[]}}', '{'])
def test_invalid_journal_allows_fresh_reviewed_movement(tmp_path, payload):
    (tmp_path/'wmp_extruder_service.json').write_text(payload)
    svc = service(tmp_path)
    assert svc.status()['extruder_service_ready']
    assert svc.submit('session', 'r', 'h2', 10)['state'] == 'complete'
    assert not svc.journal_error


def test_stop_during_standalone_move_settles_and_never_replays(tmp_path):
    svc = service(tmp_path)
    original = svc.printer.gcode.run_script_from_command
    def run(command):
        original(command)
        if command.startswith('G1'):
            assert svc.cancel('session', 'request', 'h2')['state'] == 'accepted'
    svc.printer.gcode.run_script_from_command = run
    result = svc.submit('session', 'request', 'h2', 10)
    assert result['state'] == 'interrupted'
    assert result['settled_mm'] == 10 and result['motion_settled']
    assert result['bounded_e']['parser'] == 'restored'
    assert svc.cancel('session', 'request', 'h2')['state'] == 'noop'
    assert sum(c.startswith('G1') for c in svc.printer.gcode.commands) == 1


def test_cancel_webhook_returns_the_terminal_result(tmp_path):
    svc = service(tmp_path)
    svc.submit('session', 'request', 'h2', 10)
    class Request:
        def get_str(self, key, default=None):
            return {'session': 'session', 'id': 'request', 'head': 'h2'}.get(key, default)
        def send(self, result):
            self.result = result
    request = Request()
    svc._handle_cancel(request)
    assert request.result == dict(state='noop')  # request fields are not echoed


def test_recipe_preserves_primary_failure_and_drains_before_restoring(tmp_path):
    from wmp_printer_motion import run_extrusion_recipe
    svc = service(tmp_path)
    svc.printer.move.get_status = lambda now: {'gcode_position': [0, 0, 0, 123.]}
    original = svc.printer.gcode.run_script_from_command
    def run(command):
        original(command)
        if command.startswith('G1'):
            raise RuntimeError('recipe native failure')
        if command.startswith('RESTORE'):
            raise ValueError('recipe restoration failure')
    svc.printer.gcode.run_script_from_command = run
    with pytest.raises(RuntimeError, match='recipe native failure') as error:
        run_extrusion_recipe(svc.printer, 'G1 E105 F400')
    receipt = error.value.motion_result
    assert receipt['dispatch'] == 'submitted' and receipt['settled_mm'] is None
    assert receipt['barrier'] == 'settled' and receipt['parser'] == 'failed'
    assert svc.printer.gcode.commands[-2] == 'M400'
    assert svc.printer.gcode.commands[-1].startswith('RESTORE_GCODE_STATE')
    assert sum(c.startswith('G1') for c in svc.printer.gcode.commands) == 1


def test_recipe_coordinate_failure_retains_completed_motion_without_replay(tmp_path):
    from wmp_printer_motion import run_extrusion_recipe
    svc = service(tmp_path)
    svc.printer.move.get_status = lambda now: {'gcode_position': [0, 0, 0, 123.]}
    svc.printer.gcode.fail = 'G92'
    with pytest.raises(RuntimeError) as error:
        run_extrusion_recipe(svc.printer, 'G1 E105 F400')
    receipt = error.value.motion_result
    assert receipt['dispatch'] == 'completed' and receipt['barrier'] == 'settled'
    assert receipt['parser'] == 'failed'
    assert svc.printer.gcode.commands[-1] == 'G92 E123'
    assert not svc.printer.move.saved_states
    assert sum(c.startswith('G1') for c in svc.printer.gcode.commands) == 1


@pytest.mark.parametrize('condition', ['cold', 'printing', 'attachment', 'unavailable_manager'])
def test_admission_refusal_is_correlated_and_not_retried(tmp_path, condition):
    svc = service(tmp_path)
    if condition == 'cold':
        svc.printer.objects['extruder2'].get_status = lambda now: {'can_extrude': False}
    elif condition == 'printing':
        svc.printer.objects['print_stats'].get_status = lambda now: {'state': 'printing'}
    elif condition == 'attachment':
        svc.motion.attachment = lambda now: {'state': 'empty', 'head': None}
    else:
        svc.printer.objects['openace'] = object()
    with pytest.raises(ValueError): svc.submit('session', 'refused', 'h2', 10)
    result = svc.status()['extruder_service']
    assert result['id'] == 'refused' and result['session'] == 'session'
    assert result['state'] == 'refused' and result['settled_mm'] == 0
    assert result['reason'] and result['motion_settled']
    assert not svc.printer.gcode.commands


def test_stop_during_admission_never_dispatches(tmp_path, monkeypatch):
    svc = service(tmp_path)
    admit = svc._admit
    def stopping(*args):
        admit(*args)
        assert svc.cancel('session', 'request', 'h2')['state'] == 'accepted'
    monkeypatch.setattr(svc, '_admit', stopping)
    with pytest.raises(ValueError, match='stopped before dispatch'):
        svc.submit('session', 'request', 'h2', 10)
    assert svc.result['state'] == 'refused'
    assert not svc.printer.gcode.commands


def test_standalone_stop_does_not_switch_to_newly_present_backend(tmp_path):
    svc = service(tmp_path)
    original = svc.printer.gcode.run_script_from_command
    def run(command):
        original(command)
        if command.startswith('G1'):
            svc.printer.objects['openace'] = object()
            assert svc.cancel('session', 'request', 'h2')['state'] == 'accepted'
    svc.printer.gcode.run_script_from_command = run
    result = svc.submit('session', 'request', 'h2', 10)
    assert result['coordinated'] is False and result['state'] == 'interrupted'
    assert result['motion_settled'] and result['bounded_e']['parser'] == 'restored'
    assert sum(command.startswith('G1') for command in svc.printer.gcode.commands) == 1


def test_coordinated_stop_never_falls_back_when_backend_disappears(tmp_path):
    svc = service(tmp_path)
    record = dict(session='session', id='request', head='h2', requested_mm=10,
                  coordinated=True, state='running')
    svc.records['session:request'] = record
    with pytest.raises(ValueError, match='unavailable'):
        svc.cancel('session', 'request', 'h2')
    assert record['cancel_requested'] and record['state'] == 'running'
    assert not svc.printer.gcode.commands


def test_settled_native_failure_is_interrupted_without_inventing_distance(tmp_path):
    svc = service(tmp_path)
    svc.printer.gcode.fail = 'G1'
    with pytest.raises(RuntimeError, match='native safety failure'):
        svc.submit('session', 'failed-step', 'h2', 20)
    result = svc.result
    assert result['state'] == 'interrupted' and result['settled_mm'] is None
    assert result['motion_settled'] and result['assist_cleanup'] == 'not_needed'
    assert result['bounded_e']['parser'] == 'restored'


@pytest.mark.parametrize('field,value', [('execution_id', 'other'), ('head', 'h1'), ('requested_mm', 21),
    ('barrier', 'failed'), ('parser', 'failed')])
def test_settlement_needs_correlated_receipt_and_successful_cleanup(tmp_path, field, value):
    svc = service(tmp_path)
    def failed(*args):
        error = RuntimeError('Physical failure')
        receipt = dict(execution_id='step', head='h2', requested_mm=20, settled_mm=None,
                       dispatch='submitted', barrier='settled', parser='restored')
        receipt[field] = value
        error.motion_result = receipt
        raise error
    svc.move = failed
    with pytest.raises(RuntimeError): svc.submit('session', 'step', 'h2', 20)
    assert svc.result['state'] == 'unknown'
    svc.printer.objects['print_stats'].get_status = lambda now: {'state': 'printing'}
    with pytest.raises(ValueError, match='idle or paused'): svc.submit('session', 'next', 'h2', 5)


def unresolved_standalone(tmp_path):
    svc = service(tmp_path)
    original = svc.printer.gcode.run_script_from_command
    def failed(command):
        if command.startswith('G1') or command == 'M400':
            raise RuntimeError('Unsettled native attempt')
        original(command)
    svc.printer.gcode.run_script_from_command = failed
    with pytest.raises(RuntimeError): svc.submit('session', 'step', 'h2', 20)
    svc.printer.gcode.run_script_from_command = original
    svc.printer.is_shutdown = lambda: False
    svc.printer.objects['virtual_sdcard'] = SimpleNamespace(is_active=lambda: False, is_cmd_from_sd=lambda: False)
    class Mutex:
        busy = False
        def test(self): return self.busy
        def __enter__(self):
            assert not self.busy
            self.busy = True
        def __exit__(self, *args): self.busy = False
    mutex = Mutex()
    svc.printer.gcode.get_mutex = lambda: mutex
    svc.printer.gcode.commands.clear()
    return svc


def withdrawal_report(phase='done'):
    return dict(version=1, invocation='this-run', recipe='pla',
                sequence=2 if phase == 'done' else 1, phase=phase,
                completed_forward_mm=70, completed_reverse_mm=180 if phase == 'done' else 40,
                completed_e_mm=-110 if phase == 'done' else 30,
                prefix_barrier_ok=True, pending_suffix=phase != 'done')


@pytest.mark.parametrize('phase,expected', [('done', 'complete'), ('before_final_pull', 'partial')])
@pytest.mark.parametrize('cleanup', ['settled', 'failed', 'unknown'])
def test_withdrawal_evidence_preserves_completed_phase_across_cleanup_failure(phase, expected, cleanup):
    from wmp_printer_motion import withdrawal_evidence
    motion = dict(dispatch='submitted', barrier=cleanup, parser='failed')
    assert withdrawal_evidence(motion, withdrawal_report(phase), 'this-run', 'pla') == expected


@pytest.mark.parametrize('field,value', [
    ('version', True), ('version', 2), ('invocation', 'previous-run'), ('recipe', 'abs'),
    ('prefix_barrier_ok', False), ('prefix_barrier_ok', 1), ('sequence', True), ('sequence', 1),
    ('phase', 'starting'), ('pending_suffix', True), ('pending_suffix', 0),
    ('completed_forward_mm', float('nan')), ('completed_reverse_mm', -1),
    ('completed_e_mm', True), ('completed_e_mm', -100), ('completed_reverse_mm', '180')])
def test_withdrawal_evidence_requires_correlated_consistent_barrier_report(field, value):
    from wmp_printer_motion import withdrawal_evidence
    report = withdrawal_report()
    report[field] = value
    assert withdrawal_evidence(dict(dispatch='completed', barrier='settled', parser='restored'),
                               report, 'this-run', 'pla') == 'unknown'


def test_withdrawal_evidence_never_promotes_command_return_or_old_report():
    from wmp_printer_motion import withdrawal_evidence
    assert withdrawal_evidence(dict(dispatch='completed'), None, 'this-run', 'pla') == 'unknown'
    assert withdrawal_evidence(dict(dispatch='not_submitted'), withdrawal_report(), 'this-run', 'pla') == 'not_started'
    report = withdrawal_report('before_final_pull')
    report.update(completed_forward_mm=0, completed_reverse_mm=0, completed_e_mm=0)
    assert withdrawal_evidence(dict(dispatch='submitted'), report, 'this-run', 'pla') == 'unknown'


@pytest.mark.parametrize('job', ['standby', 'paused'])
@pytest.mark.parametrize('history', ['unknown', 'failed', 'pending', 'running'])
def test_standalone_manual_step_distinguishes_history_from_live_work(tmp_path, job, history):
    svc = service(tmp_path)
    svc.owner.filament_operation = dict(state=history)
    svc.printer.objects['print_stats'] = SimpleNamespace(get_status=lambda now: dict(state=job))
    if history in ('pending', 'running'):
        with pytest.raises(ValueError, match='Wait for Load or Unload'):
            svc._admit('h2', 20, 300)
    else:
        svc._admit('h2', 20, 300)
    assert svc.printer.gcode.commands == []


@pytest.mark.parametrize('feed,expected', [('unit', 'openace'), ('direct', 'local'),
                                           ('ace', None), (None, None)])
def test_rebuild_jog_requires_current_feed_vocabulary(tmp_path, feed, expected):
    svc = service(tmp_path)
    owner = SimpleNamespace(operation=None, job_active=False,
                            get_status=lambda now: {'operation': None, 'loaded': {},
                                                    'heads': [{'id': 'h2', 'feed': feed}]})
    svc.printer.objects['openace'] = owner
    svc.printer.gcode.ready_gcode_handlers = {'OPENACE_JOG': object()}
    svc.printer.objects['pause_resume'] = SimpleNamespace(get_status=lambda now: {'is_paused': False})
    svc.printer.objects['virtual_sdcard'] = SimpleNamespace(is_active=lambda: False,
                                                            is_cmd_from_sd=lambda: False)
    route, reason = svc._rebuild_step_route(owner, 'h2', mm=5)
    assert route == expected
    assert bool(reason) == (expected is None)
    assert not svc.printer.gcode.commands
