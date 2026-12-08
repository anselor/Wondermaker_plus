"""Retained backend ACCEPT outcomes; command success/inactive is not acceptance."""
import hashlib
import importlib.util
from pathlib import Path
from types import SimpleNamespace as NS

import pytest

ROOT = Path(__file__).resolve().parents[1]
VENDOR = ROOT / 'analysis/fw_1.1.13_payload/root/home/t13dp/klipper/klippy/extras/manual_probe.py'


@pytest.fixture
def manual():
    if not VENDOR.exists():
        pytest.skip('retained vendor manual_probe required')
    # Pin source, including original line endings, before executing its methods.
    assert hashlib.sha256(VENDOR.read_bytes()).hexdigest() == 'c39c45bee5109437b201f299c4463a129dafa5dfd36a259a9f44950e1ef0383c'
    spec = importlib.util.spec_from_file_location('retained_manual_probe', VENDOR)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    status = module.ManualProbe.__new__(module.ManualProbe)
    status.status = {'is_active': True}
    helper = module.ManualProbeHelper.__new__(module.ManualProbeHelper)
    helper.manual_probe = status
    helper.start_position = [10., 20., 5., 0.]
    position = [10., 20., 4., 0.]
    helper.toolhead = NS(get_position=lambda: list(position))
    helper.get_kinematics_pos = lambda: list(position[:3])
    removed, finalized, messages = [], [], []
    helper.gcode = NS(register_command=lambda name, callback: removed.append((name, callback)))
    helper.finalize_callback = lambda value: finalized.append(value)
    return NS(helper=helper, status=status, position=position, removed=removed,
              finalized=finalized, messages=messages, command=NS(respond_info=messages.append))


@pytest.mark.parametrize('position', [[11.,20.,4.,0.], [10.,21.,4.,0.],
                                      [10.,20.,5.,0.], [10.,20.,6.,0.]])
def test_accept_refusal_returns_normally_and_closes_probe(manual, position):
    manual.position[:] = position
    assert manual.helper.cmd_ACCEPT(manual.command) is None
    assert manual.status.get_status(0)['is_active'] is False
    assert manual.finalized == [None]
    assert manual.messages and 'failed' in manual.messages[0]
    assert manual.removed == [(name, None) for name in ('ACCEPT','NEXT','ABORT','TESTZ')]


def test_accepted_probe_delivers_position_to_finalizer(manual):
    assert manual.helper.cmd_ACCEPT(manual.command) is None
    assert manual.status.get_status(0)['is_active'] is False
    assert manual.finalized == [[10.,20.,4.]]
    assert manual.messages == []


def test_abort_has_same_inactive_status_without_accepted_position(manual):
    manual.helper.cmd_ABORT(manual.command)
    assert manual.status.get_status(0)['is_active'] is False
    assert manual.finalized == [None]


def test_finalizer_error_occurs_after_probe_status_is_cleared(manual):
    def fail(position):
        assert position == [10.,20.,4.]
        assert manual.status.get_status(0)['is_active'] is False
        raise RuntimeError('pending config update failed')
    manual.helper.finalize_callback = fail
    with pytest.raises(RuntimeError, match='pending config update failed'):
        manual.helper.cmd_ACCEPT(manual.command)
    assert manual.status.get_status(0)['is_active'] is False
    assert manual.removed == [(name, None) for name in ('ACCEPT','NEXT','ABORT','TESTZ')]


@pytest.fixture
def receipt(manual):
    path = ROOT / 'klipper_extras/wmp_recovery.py'
    spec = importlib.util.spec_from_file_location('receipt_recovery', path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    binding = ['session-a', manual.helper]
    value = module.ProbeEditorReceipt('session-a', manual.helper, lambda: tuple(binding))
    return value, binding


def test_receipt_requires_successful_vendor_finalize_before_one_save(manual, receipt):
    value, _ = receipt
    calls = []
    with pytest.raises(ValueError, match='editing'):
        value.save(value.session, value.token, lambda: None, lambda: calls.append('write'))
    manual.helper.cmd_ACCEPT(manual.command)
    assert value.state == 'accepted' and value.position == (10.,20.,4.)
    value.save(value.session, value.token, lambda: calls.append('admit'), lambda: calls.append('write'))
    assert calls == ['admit', 'write'] and value.state == 'saved'
    with pytest.raises(ValueError, match='saved'):
        value.save(value.session, value.token, lambda: None, lambda: calls.append('duplicate'))
    assert calls == ['admit', 'write']


@pytest.mark.parametrize('action', ['refuse', 'abort'])
def test_receipt_cannot_save_vendor_nonacceptance(manual, receipt, action):
    value, _ = receipt
    if action == 'refuse':
        manual.position[2] = 5.
        manual.helper.cmd_ACCEPT(manual.command)
    else:
        manual.helper.cmd_ABORT(manual.command)
    assert value.state == 'aborted'
    with pytest.raises(ValueError, match='aborted'):
        value.save(value.session, value.token, lambda: None, lambda: pytest.fail('must not save'))


@pytest.mark.parametrize('change', ['session', 'helper', 'callback'])
def test_receipt_binding_change_blocks_original_finalizer(manual, receipt, change):
    value, binding = receipt
    if change == 'session': binding[0] = 'session-b'
    elif change == 'helper': binding[1] = object()
    else: manual.helper.finalize_callback = lambda _: None
    with pytest.raises(ValueError, match='session changed'):
        value.callback([10.,20.,4.])
    assert not manual.finalized and value.state == 'invalidated'


def test_unknown_save_is_not_replayed(manual, receipt):
    value, _ = receipt
    manual.helper.cmd_ACCEPT(manual.command)
    calls = []
    def persist():
        calls.append('write')
        raise OSError('lost completion')
    with pytest.raises(OSError):
        value.save(value.session, value.token, lambda: None, persist)
    assert value.state == 'unknown'
    with pytest.raises(ValueError, match='unknown'):
        value.save(value.session, value.token, lambda: None, persist)
    assert calls == ['write']


def test_changed_binding_during_admission_blocks_write(manual, receipt):
    value, binding = receipt
    manual.helper.cmd_ACCEPT(manual.command)
    with pytest.raises(ValueError, match='session changed'):
        value.save(value.session, value.token, lambda: binding.__setitem__(0, 'new'),
                   lambda: pytest.fail('must not save'))


def test_finalizer_exception_never_creates_accepted_receipt(manual):
    path = ROOT / 'klipper_extras/wmp_recovery.py'
    spec = importlib.util.spec_from_file_location('receipt_failure', path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    def fail(_): raise RuntimeError('config set failed')
    manual.helper.finalize_callback = fail
    value = module.ProbeEditorReceipt('s', manual.helper, lambda: ('s', manual.helper))
    with pytest.raises(RuntimeError, match='config set failed'):
        manual.helper.cmd_ACCEPT(manual.command)
    assert value.state == 'failed' and value.position is None


@pytest.mark.parametrize('position', [[1.,2.,float('nan')], [1.,2.], [1.,2.,True]])
def test_malformed_position_cannot_reach_calibration_finalizer(manual, receipt, position):
    value, _ = receipt
    with pytest.raises(ValueError, match='Invalid accepted'):
        value.callback(position)
    assert value.state == 'failed' and not manual.finalized


@pytest.fixture
def preparation(manual):
    path = ROOT / 'klipper_extras/wmp_recovery.py'
    spec = importlib.util.spec_from_file_location('receipt_preparation', path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    handlers = {}
    def register(name, callback, **kwargs):
        if callback is None:
            return handlers.pop(name, None)
        if name in handlers:
            raise ValueError('already registered')
        # Match vendor wrapping: the published handler has no __self__.
        handlers[name] = lambda command: callback(command)
    gcode = NS(register_command=register, ready_gcode_handlers=handlers)
    manual.helper.gcode = gcode
    def probe_calibrate_finalize(position):
        manual.finalized.append(position)
    probe_calibrate_finalize.__self__ = NS(name='probe', probe_calibrate_z=0.)
    manual.helper.finalize_callback = probe_calibrate_finalize
    def prepare():
        gcode.register_command('ACCEPT', 'dummy')
        gcode.register_command('ACCEPT', None)
        gcode.register_command('ACCEPT', manual.helper.cmd_ACCEPT)
    return module.ProbeEditorReceipt, gcode, prepare, register


def test_preparation_captures_helper_before_vendor_lambda_and_tracks_replacement(manual, preparation):
    cls, gcode, prepare, register = preparation
    value = cls.prepare('s', gcode, lambda: 's', lambda: None, prepare)
    assert gcode.register_command is register
    assert getattr(gcode.ready_gcode_handlers['ACCEPT'], '__self__', None) is None
    gcode.ready_gcode_handlers['ACCEPT'](manual.command)
    assert value.state == 'accepted' and manual.finalized == [[10.,20.,4.]]
    gcode.register_command('ACCEPT', lambda cmd: None)
    with pytest.raises(ValueError, match='session changed'):
        value.save('s', value.token, lambda: None, lambda: pytest.fail('stale save'))


@pytest.mark.parametrize('fault', ['admission', 'missing', 'exception', 'preexisting'])
def test_preparation_failure_restores_registration_without_receipt(manual, preparation, fault):
    cls, gcode, prepare, register = preparation
    calls = []
    if fault == 'preexisting': gcode.register_command('ACCEPT', lambda cmd: None)
    def admit():
        if fault == 'admission': raise ValueError('busy')
    def run():
        calls.append('prepare')
        if fault == 'missing': return
        prepare()
        raise ValueError('preparation failed')
    with pytest.raises(ValueError):
        cls.prepare('s', gcode, lambda: 's', admit, run)
    assert gcode.register_command is register
    if fault in ('admission', 'preexisting'): assert calls == []


def test_completed_later_probe_invalidates_old_accepted_receipt(manual, receipt):
    value, _ = receipt
    manual.helper.cmd_ACCEPT(manual.command)
    assert value.state == 'accepted'
    # A later helper resets the shared status on completion, even if ACCEPT
    # has already been unregistered again before this old editor saves.
    manual.status.reset_status()
    with pytest.raises(ValueError, match='session changed'):
        value.save(value.session, value.token, lambda: None, lambda: pytest.fail('stale write'))


@pytest.fixture
def editor(manual, preparation, tmp_path, monkeypatch):
    _, gcode, prepare, _ = preparation
    spec = importlib.util.spec_from_file_location('editor_owner', ROOT / 'klipper_extras/wmp_recovery.py')
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    sent, admitted = [], []
    material = NS(_restart_requested=lambda _, **kw: admitted.append(kw['probe_editor']))
    import configparser
    config = NS(autosave=NS(fileconfig=configparser.RawConfigParser()),
                status_save_pending={}, save_config_pending=False)
    manual.status.status = {'is_active': False}
    original_finalize = manual.helper.finalize_callback
    def probe_calibrate_finalize(position):
        original_finalize(position)
        if position is not None:
            config.autosave.fileconfig.add_section('probe')
            config.autosave.fileconfig.set('probe', 'z_offset', '-0.145')
            config.status_save_pending = {'probe': {'z_offset':'-0.145'}}
            config.save_config_pending = True
    probe_calibrate_finalize.__self__ = NS(name='probe', probe_calibrate_z=0.)
    manual.helper.finalize_callback = probe_calibrate_finalize
    endpoints = {}
    webhooks = NS(register_endpoint=lambda name, callback: endpoints.setdefault(name, callback), endpoints=endpoints)
    objects = {'wm_material': material, 'configfile': config, 'webhooks': webhooks,
               'toolhead': NS(wait_moves=lambda: sent.append('drain')), 'manual_probe': manual.status}
    path = tmp_path / 'printer.cfg'
    path.write_text('[printer]\nkinematics = cartesian\n')
    printer = NS(lookup_object=lambda name, default=None: objects.get(name, default),
                 get_start_args=lambda: {'config_file': str(path)})
    calibration = NS(printer=printer, gcode=gcode, session='c'*32, active=False,
                     failure='', _saving=False, _check=lambda command, fresh_action=False: None)
    def run(command):
        sent.append(command)
        if command == '_WMP_PROBE_CALIBRATE':
            manual.helper.finalize_callback = probe_calibrate_finalize
            manual.status.status = {'is_active': True}
            prepare()
        elif command == 'ACCEPT': manual.helper.cmd_ACCEPT(manual.command)
        elif command == 'ABORT': manual.helper.cmd_ABORT(manual.command)
        elif command.startswith('TESTZ Z='): manual.position[2] += float(command.split('=')[1])
        elif command == 'SAVE_CONFIG':
            assert calibration.active and calibration._saving
            gcode.request_restart('firmware_restart')
        else: pytest.fail('unexpected command ' + command)
    gcode.request_restart = lambda result: None
    gcode.run_script_from_command = run
    actor = object()
    monkeypatch.setattr(module.ProbeEditorCommands, '_current_actor', staticmethod(lambda: actor))
    value = module.ProbeEditorCommands(calibration)
    calibration.probe_editor = value
    def command(action, sequence, **overrides):
        fields = dict(SESSION='c'*32, REQUEST='a'*32, ACTION=action, SEQ=sequence,
                      TOKEN=value.receipt.token if value.receipt and action != 'BEGIN' else '')
        fields.update(overrides)
        return NS(get=lambda key, default: fields.get(key, default),
                  get_int=lambda key, **kwargs: int(fields[key]), error=ValueError)
    return value, command, sent, material


def test_editor_refused_accept_cannot_save(manual, editor):
    value, command, sent, _ = editor
    value.cmd_run(command('BEGIN', 0))
    manual.position[2] = 5.
    value.cmd_run(command('ACCEPT', 1))
    assert value.state == 'aborted'
    with pytest.raises(ValueError): value.cmd_run(command('SAVE', 2))
    assert sent == ['_WMP_PROBE_CALIBRATE', 'ACCEPT']


def test_editor_discards_accepted_offset_without_restart_or_unrelated_loss(editor):
    value, command, sent, _ = editor
    value.cmd_run(command('BEGIN', 0)); value.cmd_run(command('ACCEPT', 1))
    config = value.printer.lookup_object('configfile')
    config.status_save_pending['extruder'] = {'pid_kp':'25'}
    # SAVE_CONFIG would save every pending change (D7); here the person discards.
    discard = command('DISCARD', 3)
    value.cmd_run(discard); value.cmd_run(discard)
    assert value.state == 'discarded' and not value.busy()
    assert config.status_save_pending == {'extruder':{'pid_kp':'25'}}
    assert not config.autosave.fileconfig.has_section('probe')
    assert sent == ['_WMP_PROBE_CALIBRATE', 'ACCEPT']


def test_editor_status_reports_position_and_stale_binding_without_commands(editor, manual):
    value, command, sent, _ = editor
    value.cmd_run(command('BEGIN', 0))
    manual.status.status.update(z_position=4.0)
    assert value.get_status()['z_position'] == 4.0
    assert value.get_status()['binding_valid'] is True
    value.gcode.ready_gcode_handlers['ACCEPT'] = lambda cmd: None
    assert value.get_status()['binding_valid'] is False
    assert value.get_status()['z_position'] is None
    assert value.state == 'editing'  # read-only observation
    assert sent == ['_WMP_PROBE_CALIBRATE']


def test_editor_status_shows_inflight_action(editor):
    value, command, sent, _ = editor
    value.cmd_run(command('BEGIN', 0))
    original = value.gcode.run_script_from_command
    states=[]
    def run(text):
        states.append(value.get_status()['state'])
        original(text)
    value.gcode.run_script_from_command = run
    value.cmd_run(command('JOG', 1, Z='-0.1'))
    value.cmd_run(command('ACCEPT', 2))
    value.cmd_run(command('SAVE', 3))
    assert states == ['jogging','accepting','saving']


def test_new_preparation_does_not_publish_previous_receipt(editor, manual):
    value, command, sent, _ = editor
    value.cmd_run(command('BEGIN', 0))
    value.cmd_run(command('ABORT', 1))
    import copy
    manual.helper = copy.copy(manual.helper)
    manual.helper.finalize_callback = value.receipt.finalizer
    original = value.gcode.run_script_from_command
    observed=[]
    def run(text):
        observed.append(value.get_status())
        original(text)
    value.gcode.run_script_from_command = run
    value.cmd_run(command('BEGIN', 0, REQUEST='b'*32))
    assert observed[0]['request'] == 'b'*32
    assert observed[0]['state'] == 'preparing' and 'token' not in observed[0]


def stop_request(value, **overrides):
    fields = {'session': value.calibration.session, 'request': value.request}
    fields.update(overrides)
    replies = []
    return NS(get_str=lambda key, default=None: fields.get(key, default), error=ValueError, send=replies.append), replies


def test_preparation_stop_with_nothing_preparing_is_a_noop(editor):
    value, _, sent, _ = editor
    value.state = 'idle'
    request, replies = stop_request(value, session='wrong', request='wrong')
    value.handle_stop(request)
    assert not value.stop_requested and sent == []
    assert replies[0]['state'] == 'noop'


def test_preparation_stop_drain_failure_stays_unknown(editor):
    value, command, sent, _ = editor
    def drain():
        assert value.state == 'stopping'
        sent.append('drain')
        raise ValueError('drain failed')
    value.printer.lookup_object('toolhead').wait_moves = drain
    def run(script):
        sent.append(script)
        request, _ = stop_request(value)
        value.handle_stop(request)
        value.cmd_prepare_check(command('BEGIN', 0))
    value.gcode.run_script_from_command = run
    with pytest.raises(ValueError, match='drain failed'):
        value.cmd_run(command('BEGIN', 0))
    assert value.state == 'unknown' and not value.busy()
    assert sent == ['_WMP_PROBE_CALIBRATE', 'drain']


def test_stop_does_not_mask_unrelated_preparation_failure(editor):
    value, command, sent, _ = editor
    def run(script):
        request, _ = stop_request(value)
        value.handle_stop(request)
        raise ValueError('homing failed')
    value.gcode.run_script_from_command = run
    with pytest.raises(ValueError, match='homing failed'):
        value.cmd_run(command('BEGIN', 0))
    assert value.state == 'failed' and not value.busy()
    assert sent == []


def test_prepare_checkpoint_does_not_change_legacy_calibration(editor):
    value, command, sent, _ = editor
    value.stop_requested = True
    value.cmd_prepare_check(command('BEGIN', 0))
    assert value.state == 'idle' and not value.stop_checkpoint_hit and sent == []


@pytest.mark.parametrize("nested", [False, True])
def test_stop_checkpoint_unwinds_retained_dispatcher_before_next_command(editor, nested):
    value, _, _, _ = editor
    path = ROOT / 'analysis/fw_1.1.13_payload/root/home/t13dp/klipper/klippy/gcode.py'
    spec = importlib.util.spec_from_file_location('probe_stop_vendor_gcode', path)
    vendor = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(vendor)
    dispatcher = vendor.GCodeDispatch.__new__(vendor.GCodeDispatch)
    events, errors, commands = [], [], []
    dispatcher.printer = NS(quick_stop_flag=False, send_event=events.append,
                            invoke_shutdown=lambda msg: pytest.fail('unexpected shutdown: ' + msg))
    dispatcher.respond_info = dispatcher.respond_raw = lambda message: None
    dispatcher._respond_error = errors.append
    dispatcher.error = vendor.CommandError
    dispatcher.cmd_default = lambda command: pytest.fail('unknown command')
    dispatcher.gcode_handlers = {'_WMP_PROBE_PREPARE_CHECK': value.cmd_prepare_check,
                                'G28': lambda command: commands.append('G28')}
    value.state, value.stop_requested = 'preparing', True
    value._preparation_scope = value._capture_preparation_scope(NS(error=ValueError))
    dispatcher.gcode_handlers['NESTED'] = lambda command: dispatcher.run_script_from_command('_WMP_PROBE_PREPARE_CHECK\nG28')
    script = 'NESTED\nG28' if nested else '_WMP_PROBE_PREPARE_CHECK\nG28'
    levels = 2 if nested else 1
    with pytest.raises(vendor.CommandError, match='stop requested'):
        dispatcher.run_script_from_command(script)
    assert commands == [] and events == ['gcode:command_error'] * levels
    assert errors == ['Probe preparation stop requested'] * levels
    errors.clear();events.clear()
    value.gcode = dispatcher
    original = dispatcher._respond_error
    with pytest.raises(vendor.CommandError, match='stop requested'):
        value._prepare_with_stop_reporting(lambda: dispatcher.run_script_from_command(script))
    assert commands == [] and errors == []
    assert events == ['gcode:command_error'] * levels  # real cleanup handlers still run
    assert dispatcher._respond_error is original


def test_stop_checkpoint_preserves_machine_fault_instead_of_acknowledging_stop(editor):
    value, command, _, _ = editor
    value.state, value.stop_requested = 'preparing', True
    value._preparation_scope = value._capture_preparation_scope(NS(error=ValueError))
    def fault(_): raise ValueError('tool attachment uncertain')
    value.calibration._check = fault
    with pytest.raises(ValueError, match='attachment uncertain'):
        value.cmd_prepare_check(command('BEGIN', 0))
    assert not value.stop_checkpoint_hit


def test_probe_stop_endpoint_is_registered_on_the_reactor_service(editor):
    value, _, _, _ = editor
    assert value.printer.lookup_object('webhooks').endpoints['wmp/probe_editor/stop'] == value.handle_stop


def fail_after_helper(value, command):
    original = value.gcode.run_script_from_command
    def run(script):
        original(script)
        if script == '_WMP_PROBE_CALIBRATE': raise ValueError('preparation failed after registration')
    value.gcode.run_script_from_command = run
    with pytest.raises(ValueError, match='after registration'):
        value.cmd_run(command('BEGIN', 0))
    return original


def test_failed_preparation_retains_only_explicit_bound_abort(editor, manual):
    value, command, sent, _ = editor
    fail_after_helper(value, command)
    assert value.state == 'failed' and value.busy()
    status = value.get_status()
    assert status['receipt_state'] == 'preparation_failed' and status['cleanup_available']
    for action, extra in [('ACCEPT', {}), ('SAVE', {}), ('JOG', {'Z':'0.1'})]:
        with pytest.raises(ValueError): value.cmd_run(command(action, 1, **extra))
    assert manual.finalized == [] and sent == ['_WMP_PROBE_CALIBRATE']
    abort = command('ABORT', 1)
    value.cmd_run(abort)
    assert value.state == 'aborted' and not value.busy()
    assert manual.finalized == [None] and sent == ['_WMP_PROBE_CALIBRATE', 'drain']
    assert 'after registration' in value.error  # cleanup does not erase the fault evidence
    value.cmd_run(abort)
    assert manual.finalized == [None] and sent.count('drain') == 1
    assert value.printer.lookup_object('configfile').status_save_pending == {}


@pytest.mark.parametrize('changed', ['session', 'accept', 'other_handler', 'callback'])
def test_failed_preparation_cleanup_refuses_changed_binding(editor, manual, changed):
    value, command, sent, _ = editor
    fail_after_helper(value, command)
    if changed == 'session': value.calibration.session = 'replacement'
    if changed == 'accept': value.gcode.ready_gcode_handlers['ACCEPT'] = lambda _: None
    if changed == 'other_handler': value.gcode.ready_gcode_handlers['TESTZ'] = lambda _: None
    if changed == 'callback': manual.helper.finalize_callback = lambda _: None
    assert not value.get_status()['cleanup_available']
    with pytest.raises(ValueError): value.cmd_run(command('ABORT', 1))
    assert manual.finalized == [] and sent == ['_WMP_PROBE_CALIBRATE']
    assert value.busy()


def test_legacy_accept_cannot_save_failed_preparation(editor, manual):
    value, command, _, _ = editor
    fail_after_helper(value, command)
    with pytest.raises(ValueError, match='preparation_failed'):
        manual.helper.cmd_ACCEPT(manual.command)
    assert manual.finalized == []
    assert value.printer.lookup_object('configfile').status_save_pending == {}
    assert value.state == 'failed' and not value.busy()


@pytest.mark.parametrize('name', ['NEXT', 'ABORT', 'TESTZ'])
def test_preparation_refuses_other_existing_probe_handlers(preparation, name):
    cls, gcode, prepare, register = preparation
    handler = lambda _: None
    gcode.register_command(name, handler)
    before = dict(gcode.ready_gcode_handlers)
    with pytest.raises(ValueError, match='already active'):
        cls.prepare('s', gcode, lambda: 's', lambda: None, prepare)
    assert gcode.ready_gcode_handlers == before and gcode.register_command is register


def test_failed_helper_binding_rechecked_after_drain(editor, manual):
    value, command, _, _ = editor
    fail_after_helper(value, command)
    replacement = lambda _: None
    value.printer.lookup_object('toolhead').wait_moves = lambda: value.gcode.ready_gcode_handlers.update(TESTZ=replacement)
    with pytest.raises(ValueError, match='cleanup is unavailable'):
        value.cmd_run(command('ABORT', 1))
    assert manual.finalized == [] and value.state == 'unknown'
    assert value.gcode.ready_gcode_handlers['TESTZ'] is replacement


def fail_without_helper(value, command):
    value.printer.lookup_object('manual_probe').reset_status()
    def fail(script): raise ValueError('preparation unavailable')
    value.gcode.run_script_from_command = fail
    with pytest.raises(ValueError, match='preparation unavailable'):
        value.cmd_run(command('BEGIN', 0))
    return command('DISCARD', 1, TOKEN=value.get_status()['token'])


def test_no_helper_failure_discard_preserves_config_and_error(editor):
    value, command, sent, _ = editor
    config = value.printer.lookup_object('configfile')
    config.status_save_pending = {'other': {'value':'keep'}}
    config.save_config_pending = True
    discard = fail_without_helper(value, command)
    before = value._pending_config()
    assert value.get_status()['failure_discard_available']
    value.cmd_run(discard)
    assert value.state == 'discarded' and not value.busy()
    assert value.error == 'preparation unavailable' and value._pending_config() == before
    value.cmd_run(discard)
    assert sent == []


@pytest.mark.parametrize('change', ['handler', 'active_probe', 'pending_config', 'autosave', 'fault'])
def test_no_helper_dismissal_only_conflicts_with_actual_helper(editor, change):
    value, command, sent, _ = editor
    discard = fail_without_helper(value, command)
    if change == 'handler': value.gcode.ready_gcode_handlers['ABORT'] = lambda _: None
    elif change == 'active_probe': value.printer.lookup_object('manual_probe').status['is_active'] = True
    elif change == 'pending_config': value.printer.lookup_object('configfile').status_save_pending = {'probe': {'z_offset':'9'}}
    elif change == 'autosave': value.printer.lookup_object('configfile').autosave.fileconfig.add_section('new-section')
    else: value.calibration.failure = 'old machine fault'
    before = value._pending_config()
    if change in ('handler', 'active_probe'):
        with pytest.raises(ValueError, match='still active'): value.cmd_run(discard)
        assert value.state == 'failed' and value.busy()
    else:
        value.cmd_run(discard)
        assert value.state == 'discarded' and not value.busy()
    assert value._pending_config() == before and sent == []


def test_discard_history_does_not_require_physical_readmission(editor):
    value, command, sent, _ = editor
    discard = fail_without_helper(value, command)
    value.calibration.failure = 'old failure'
    value.printer.lookup_object('toolhead').wait_moves = lambda: pytest.fail('UI dismissal must not drain motion')
    value.cmd_run(discard)
    assert value.state == 'discarded' and value.error == 'preparation unavailable'
    assert sent == []


def test_rejected_begin_records_no_motion_and_does_not_hold_idle_owner(editor):
    value, command, sent, material = editor
    original = material._restart_requested
    def refuse(*_, **kw): raise ValueError('printer busy')
    material._restart_requested = refuse
    begin = command('BEGIN', 0)
    with pytest.raises(ValueError, match='printer busy'): value.cmd_run(begin)
    assert value.state == 'rejected' and not value.busy()
    assert value.sequence == 0 and value.action_refused and sent == []
    material._restart_requested = original
    value.cmd_run(command('BEGIN', 0, REQUEST='b'*32))
    assert value.state == 'editing' and not value.action_refused
    assert sent == ['_WMP_PROBE_CALIBRATE']


def test_later_fault_after_stop_checkpoint_is_not_masked(editor):
    value, command, sent, _ = editor
    def run(script):
        value.stop_requested = True
        try:
            value.cmd_prepare_check(command('BEGIN', 0))
        except ValueError:
            raise ValueError('cleanup failed after stop checkpoint')
    value.gcode.run_script_from_command = run
    with pytest.raises(ValueError, match='cleanup failed'):
        value.cmd_run(command('BEGIN', 0))
    assert value.state == 'failed' and not value.busy()
    assert 'cleanup failed' in value.error and 'drain' not in sent


@pytest.mark.parametrize('fault', ['stop', 'same_text', 'other', 'session', 'owner'])
def test_expected_stop_reporting_is_identity_bound_and_restored(editor, fault):
    value, command, _, _ = editor
    reports = []
    original = reports.append
    value.gcode._respond_error = original
    value.state, value.stop_requested = 'preparing', True
    value._preparation_scope = value._capture_preparation_scope(NS(error=ValueError))
    def prepare():
        try:
            value.cmd_prepare_check(command('BEGIN', 0))
        except ValueError as stop:
            if fault == 'session': value.calibration.session = 'new'
            if fault == 'owner': value.printer.lookup_object('wm_material')._command_generation = 1
            if fault in ('other', 'same_text'):
                try:
                    raise ValueError(str(stop) if fault == 'same_text' else 'real hardware fault')
                except ValueError as error:
                    value.gcode._respond_error(str(error))
                    raise
            value.gcode._respond_error(str(stop))
            raise
    with pytest.raises(ValueError): value._prepare_with_stop_reporting(prepare)
    assert value.gcode._respond_error is original
    assert bool(reports) == (fault != 'stop')


@pytest.mark.parametrize('historical', ['save_review', 'unknown', 'failed'])
def test_new_begin_retires_history_without_erasing_pending_settings(editor, historical):
    value, command, sent, _ = editor
    value.request, value.state = 'b'*32, historical
    value.save_review_required = True
    value.calibration.failure = 'old failed calibration'
    config = value.printer.lookup_object('configfile')
    config.status_save_pending = {'other': {'setting': 'keep'}}
    config.save_config_pending = True
    before = value._pending_config()
    value.cmd_run(command('BEGIN', 0))
    assert value.state == 'editing' and value.busy()
    assert value._pending_config() == before and not value.calibration.failure
    assert not value.save_review_required
    value.cmd_run(command('ABORT', 1))
    assert sent.count('_WMP_PROBE_CALIBRATE') == 1


@pytest.mark.parametrize('after_helper', [False, True])
def test_shared_boundary_observes_preparation_stop_and_preserves_helper_cleanup(editor, manual, after_helper):
    from wmp_stop_points import check_operation_boundary
    value, command, sent, _ = editor
    original_run = value.gcode.run_script_from_command
    original_lookup = value.printer.lookup_object
    recovery = NS(calibration=value.calibration)
    value.calibration.check_cancel = lambda label: None
    value.printer.lookup_object = lambda name, default=None: recovery if name == 'wmp_recovery' else original_lookup(name, default)
    def run(script):
        if after_helper: original_run(script)
        request, _ = stop_request(value)
        value.handle_stop(request)
        check_operation_boundary(value.printer, 'after Y homing')
        pytest.fail('X homing would run after a pending preparation Stop')
    value.gcode.run_script_from_command = run
    value.cmd_run(command('BEGIN', 0))
    assert value.state == 'aborted' and not value.busy()
    assert sent[-1] == 'drain'
    assert manual.finalized == ([None] if after_helper else [])
    assert 'ACCEPT' not in value.gcode.ready_gcode_handlers


def shared_probe_boundary(value):
    from wmp_stop_points import check_operation_boundary
    original = value.printer.lookup_object
    recovery = NS(calibration=value.calibration)
    value.calibration.check_cancel = lambda label: None
    value.printer.lookup_object = lambda name, default=None: recovery if name == 'wmp_recovery' else original(name, default)
    return lambda: check_operation_boundary(value.printer, 'after Y homing')


def test_preparation_stop_is_not_consumed_by_foreign_greenlet(editor, monkeypatch):
    value, command, sent, _ = editor
    boundary = shared_probe_boundary(value)
    actor = [object()]
    monkeypatch.setattr(value, '_current_actor', lambda: actor[0])
    def run(script):
        owner = actor[0]
        actor[0] = object()  # Out-of-band request is allowed on the reactor.
        value.handle_stop(stop_request(value)[0])
        boundary()  # An unrelated callback cannot unwind this preparation.
        assert not value.stop_checkpoint_hit and sent == []
        actor[0] = owner
        boundary()
        pytest.fail('owned preparation did not observe Stop')
    value.gcode.run_script_from_command = run
    value.cmd_run(command('BEGIN', 0))
    assert value.state == 'aborted' and sent == ['drain']


@pytest.mark.parametrize('change', ['generation', 'material_session', 'session', 'request', 'material', 'scope', 'receipt', 'manager'])
def test_preparation_handoff_cannot_drain_abort_or_rewrite_replacement(editor, manual, change):
    value, command, sent, material = editor
    boundary = shared_probe_boundary(value)
    original_run = value.gcode.run_script_from_command
    original_lookup = value.printer.lookup_object
    def run(script):
        original_run(script)
        value.handle_stop(stop_request(value)[0])
        if change == 'generation': material._command_generation = 1
        elif change == 'material_session': material.session_id = 'new'
        elif change == 'session': value.calibration.session = 'new'
        elif change == 'request': value.request = 'b'*32
        elif change in ('material', 'manager'):
            name = 'wm_material' if change == 'material' else 'openace'
            replacement = object()
            value.printer.lookup_object = lambda key, default=None: replacement if key == name else original_lookup(key, default)
        elif change == 'scope': value._preparation_scope = {'replacement': True}
        else: value.receipt = object()
        value.state, value.error = 'replacement', 'replacement result'
        boundary()
        if change != 'scope': pytest.fail('lost preparation owner continued past the boundary')
    value.gcode.run_script_from_command = run
    with pytest.raises(ValueError, match='request or owner changed'):
        value.cmd_run(command('BEGIN', 0))
    assert sent == ['_WMP_PROBE_CALIBRATE']
    assert manual.finalized == []
    assert (value.state, value.error) == ('replacement', 'replacement result')


@pytest.mark.parametrize('change', ['session', 'request', 'receipt', 'scope', 'manager'])
def test_preparation_cleanup_revalidates_after_drain_before_helper_abort(editor, manual, change):
    value, command, sent, _ = editor
    original_run = value.gcode.run_script_from_command
    original_lookup = value.printer.lookup_object
    def run(script):
        original_run(script)
        value.handle_stop(stop_request(value)[0])
    def drain():
        sent.append('drain')
        if change == 'session': value.calibration.session = 'new'
        elif change == 'request': value.request = 'b'*32
        elif change == 'receipt': value.receipt = object()
        elif change == 'scope': value._preparation_scope = {'replacement': True}
        else:
            replacement = object()
            value.printer.lookup_object = lambda key, default=None: replacement if key == 'AFC' else original_lookup(key, default)
        value.state, value.error = 'replacement', 'new result'
    value.gcode.run_script_from_command = run
    value.printer.lookup_object('toolhead').wait_moves = drain
    with pytest.raises(ValueError, match='request or owner changed'):
        value.cmd_run(command('BEGIN', 0))
    assert sent == ['_WMP_PROBE_CALIBRATE', 'drain'] and not manual.finalized
    assert value.state == 'replacement' and value.error == 'new result'


@pytest.mark.parametrize('stop_axis', [1, 0])
def test_probe_preparation_between_axes_uses_retained_native_homing_without_motor_off(editor, stop_axis):
    from wmp_xy_homing import XYHoming
    path = ROOT/'analysis/fw_1.1.13_payload/root/home/t13dp/klipper/klippy/extras/homing.py'
    spec = importlib.util.spec_from_file_location('probe_stop_native_homing', path)
    stock = importlib.util.module_from_spec(spec);spec.loader.exec_module(stock)
    value, command, sent, _ = editor
    shared_probe_boundary(value)
    calls = []
    rails = [NS(get_name=lambda: 'stepper_x', get_homing_info=lambda: NS(positive_dir=True)),
             NS(get_name=lambda: 'stepper_y', get_homing_info=lambda: NS(positive_dir=False))]
    def home(state):
        calls.append(('axis', state.get_axes()))
        if state.get_axes() == [stop_axis]: value.handle_stop(stop_request(value)[0])
    kin = NS(rails=rails, limits=[(0,300), (0,300)], home=home)
    objects = {'toolhead': NS(get_kinematics=lambda: kin, wait_moves=lambda: calls.append(('wait',))),
               'stepper_enable': NS(motor_off=lambda: pytest.fail('normal Stop disabled motors')),
               'gcode': value.gcode}
    native = stock.PrinterHoming.__new__(stock.PrinterHoming);native.printer = value.printer
    objects['homing'] = native
    original_lookup = value.printer.lookup_object
    value.printer.lookup_object = lambda key, default=None: objects[key] if key in objects else original_lookup(key, default)
    value.printer.is_shutdown = lambda: False
    value.printer.command_error = ValueError
    value.gcode.create_gcode_command = lambda name, text, params: NS(get=lambda key, default=None: params.get(key, default))
    xy = XYHoming(value.printer)
    xy_command = command('BEGIN', 0)
    xy_command.respond_info = lambda message: None
    value.gcode.run_script_from_command = lambda script: xy._home(xy_command, stock.Homing, stock.HomingMove)
    value.cmd_run(command('BEGIN', 0))
    expected = [('axis', [1]), ('wait',)]
    if stop_axis == 0: expected += [('axis', [0]), ('wait',)]
    assert calls == expected + [('wait',)]
    assert kin.limits[1] == (1., -1.) and value.state == 'aborted'
    assert sent == []


def test_preparation_stop_clears_owned_toolchange_transient(editor):
    value, command, sent, _ = editor
    variables = {'changing_tool': 0, 'fail_flag': 0, 'thr_number': 4}
    extra = {'save_variables': NS(get_status=lambda now: {'variables': variables}),
             'custom_hall': NS(get_status=lambda now: {'Raw': 5000}),
             'filament_switch_sensor sensor_b': NS(get_status=lambda now: {'filament_detected': False}),
             **{'filament_switch_sensor docked%d' % n: NS(get_status=lambda now: {'filament_detected': True}) for n in range(4)},
             'gcode': value.gcode}
    lookup = value.printer.lookup_object
    value.printer.lookup_object = lambda name, default=None: extra[name] if name in extra else lookup(name, default)
    value.printer.get_reactor = lambda: NS(monotonic=lambda: 0)
    value.printer.is_shutdown = lambda: False
    def run(script):
        sent.append(script)
        if script == '_WMP_PROBE_CALIBRATE':
            variables['changing_tool'] = 1
            value.handle_stop(stop_request(value)[0])
            value.cmd_prepare_check(command('BEGIN', 0))
        else:
            assert script == 'SAVE_VARIABLE VARIABLE=changing_tool VALUE=0'
            variables['changing_tool'] = 0
    value.gcode.run_script_from_command = run
    value.cmd_run(command('BEGIN', 0))
    assert value.state == 'aborted' and variables['changing_tool'] == 0
    assert sent[-2:] == ['drain', 'SAVE_VARIABLE VARIABLE=changing_tool VALUE=0']


# R5-PAPER-Z-OFFSET: the paper step opens at the saved gap; Re-probe returns
# to the probe-triggered start; a jog never goes past measured contact.

def test_paper_step_starts_at_the_saved_gap(editor, manual):
    value, command, sent, _ = editor
    owner = manual.helper.finalize_callback.__self__
    owner.probe_calibrate_z, owner.probe = 0., NS(get_offsets=lambda: (0., 0., -0.145))
    value.cmd_run(command('BEGIN', 0))
    # Clearance 4.000 above contact 0: one move down to contact + 0.145.
    assert sent[:2] == ['_WMP_PROBE_CALIBRATE', 'TESTZ Z=-3.855']
    assert abs(manual.position[2] - 0.145) < 1e-9
    manual.status.status.update(z_position=0.145)
    assert value.get_status()['contact_gap'] == 0.145


@pytest.mark.parametrize('offset', [0.2, 0.0, -5.0, float('nan')])
def test_paper_step_stays_at_the_probe_start_without_a_usable_saved_gap(editor, manual, offset):
    value, command, sent, _ = editor
    owner = manual.helper.finalize_callback.__self__
    owner.probe_calibrate_z, owner.probe = 0., NS(get_offsets=lambda: (0., 0., offset))
    value.cmd_run(command('BEGIN', 0))
    assert not any(s.startswith('TESTZ') for s in sent) and manual.position[2] == 4.


def test_jog_past_measured_contact_is_refused(editor, manual):
    value, command, sent, _ = editor
    owner = manual.helper.finalize_callback.__self__
    owner.probe_calibrate_z = 3.5
    value.cmd_run(command('BEGIN', 0))
    with pytest.raises(ValueError, match='past measured contact'):
        value.cmd_run(command('JOG', 1, Z='-1'))
    assert manual.position[2] == 4.


def test_reprobe_returns_to_the_probe_triggered_start(editor, manual):
    value, command, sent, _ = editor
    owner = manual.helper.finalize_callback.__self__
    owner.probe_calibrate_z, owner.probe = 0., NS(get_offsets=lambda: (0., 0., -0.145))
    value.cmd_run(command('BEGIN', 0))
    old = value.receipt
    manual.position[2] = 4.  # a fresh probe starts at the stock clearance again
    owner.probe = NS(get_offsets=lambda: (0., 0., 0.))  # no saved gap this time
    value.cmd_run(command('REPROBE', 1))
    assert old.state == 'invalidated'
    assert sent.count('_WMP_PROBE_CALIBRATE') == 2 and 'ABORT' in sent
    assert value.state == 'editing' and manual.position[2] == 4.
    assert value.get_status()['reprobe_protocol'] == 1
