"""Exercise deploy routing without contacting a printer."""
import importlib.util
import sys
from pathlib import Path

import pytest


spec = importlib.util.spec_from_file_location(
    'tested_deploy', Path(__file__).resolve().parents[1] / 'tools/deploy.py')
deploy = importlib.util.module_from_spec(spec)
spec.loader.exec_module(deploy)
config = deploy.REGISTRY['config']


@pytest.fixture(autouse=True)
def stub_config_preflight(monkeypatch):
    # These routing tests isolate preflight; prerequisite checks have their own tests.
    monkeypatch.setattr(config, 'preflight', lambda ctx: None)


def historical_package(monkeypatch):
    """Exercise the installer path used when no current screen package exists."""
    import preload_bundle
    monkeypatch.setattr(preload_bundle, 'bundle_relative', lambda root: preload_bundle.BUNDLE)


def test_sudo_password_uses_stdin_without_shell_interpolation(monkeypatch):
    import io
    from types import SimpleNamespace as NS
    from components import touchscreen
    password = "test '$dollar; characters"
    monkeypatch.setattr(touchscreen, 'PASS', password)
    stdin, stdout = io.StringIO(), io.StringIO('done\n')
    stdin.channel = NS(shutdown_write=lambda: None)
    stdout.channel = NS(recv_exit_status=lambda: 0, exit_status_ready=lambda: True,
                        recv_ready=lambda: stdout.tell() < len(stdout.getvalue()),
                        recv=lambda size: stdout.read(size).encode(),
                        recv_stderr_ready=lambda: False)
    commands = []
    def execute(command, **kwargs):
        commands.append(command)
        return stdin, stdout, io.BytesIO()
    assert touchscreen.run(NS(exec_command=execute), 'true', sudo=True, stream=False) == ('done\n', '', 0)
    assert password not in commands[0]
    assert stdin.getvalue() == password + '\n'


def components_for_test(monkeypatch, events, fail_preflight=None, fail_install=None):
    from types import SimpleNamespace
    def component(name):
        def preflight(ctx):
            events.append(('check', name))
            if name == fail_preflight:
                raise deploy.DeployError('unsupported client')
        def install(ctx):
            events.append(('install', name))
            if name == fail_install:
                raise deploy.DeployError('upload failed')
        return SimpleNamespace(NAME=name, preflight=preflight, install=install, RESTART_AFTER=None,
                               verify_guard=lambda ctx: None)
    names = ['config', 'touchscreen', 'moonraker', 'preload']
    monkeypatch.setattr(deploy, 'ORDER', names)
    monkeypatch.setattr(deploy, 'REGISTRY', {n: component(n) for n in names})
    monkeypatch.setattr(deploy.Context, 'printing_now', lambda ctx: False)
    monkeypatch.setattr(deploy, 'prepare_home', lambda ctx: None)
    monkeypatch.setattr(sys, 'argv', ['deploy.py', 'install', 'all'])


REAL_PREPARE_HOME = deploy.prepare_home


def test_late_preflight_failure_prevents_every_install(monkeypatch):
    events = []
    components_for_test(monkeypatch, events, fail_preflight='preload')
    assert deploy.main() == 1
    assert events == [('check', n) for n in deploy.ORDER]


def test_all_checks_finish_before_first_mutation(monkeypatch):
    events = []
    components_for_test(monkeypatch, events)
    assert deploy.main() == 0
    assert events == [('check', n) for n in deploy.ORDER] + [('install', n) for n in deploy.ORDER]


def test_preflight_only_never_installs(monkeypatch):
    events = []
    components_for_test(monkeypatch, events)
    sys.argv.append('--preflight-only')
    assert deploy.main() == 0
    assert events == [('check', n) for n in deploy.ORDER]


def test_apply_failure_stops_later_components(monkeypatch):
    events = []
    components_for_test(monkeypatch, events, fail_install='touchscreen')
    assert deploy.main() == 1
    assert ('install', 'preload') not in events


@pytest.mark.parametrize('state,blocked', [('paused', True), ('printing', True), ('standby', False)])
def test_print_state_parsed_independent_of_json_whitespace(monkeypatch, state, blocked):
    import json
    ctx = deploy.Context(type('Args', (), {})())
    monkeypatch.setattr(ctx, 'moonraker', lambda path: json.dumps({'result': {'status': {'print_stats': {'state': state}}}}, separators=(',', ':')))
    assert ctx.printing_now() == blocked


def test_unreachable_printer_does_not_count_as_idle(monkeypatch):
    ctx = deploy.Context(type('Args', (), {})())
    monkeypatch.setattr(ctx, 'backend_service_status', lambda: {'ActiveState': 'active', 'MainPID': '11'})
    def fail(path):
        raise OSError('offline')
    monkeypatch.setattr(ctx, 'moonraker', fail)
    with pytest.raises(deploy.DeployError, match='cannot establish'):
        ctx.printing_now()


def test_print_started_during_preflight_prevents_install(monkeypatch):
    events = []
    components_for_test(monkeypatch, events)
    states = iter([False, True])
    monkeypatch.setattr(deploy.Context, 'printing_now', lambda ctx: next(states))
    assert deploy.main() == 1
    assert events == [('check', n) for n in deploy.ORDER]


def test_backend_rollback_reverse_order_and_repeatable():
    from types import SimpleNamespace
    events = []
    ctx = SimpleNamespace(printing_now=lambda: False)
    rollback = deploy.BackendRollback(ctx)
    for name in ('config', 'material'):
        component = SimpleNamespace(NAME=name, rollback=lambda ctx, receipt: events.append(receipt))
        rollback.record(component, name)
    rollback()
    rollback()
    assert events == ['material', 'config']


def test_backend_rollback_stops_at_unconfirmed_dependency():
    from types import SimpleNamespace
    events = []
    ctx = SimpleNamespace(printing_now=lambda: False)
    rollback = deploy.BackendRollback(ctx)
    rollback.record(SimpleNamespace(NAME='config', rollback=lambda *a: events.append('unsafe')), 'config')
    def fail(*args):
        raise OSError('concurrent edit')
    rollback.record(SimpleNamespace(NAME='material', rollback=fail), 'material')
    with pytest.raises(OSError, match='concurrent edit'):
        rollback()
    assert not events and len(rollback.pending) == 2


@pytest.mark.parametrize('blocked,active,stopped', [(True, False, True), (False, True, False)])
def test_backend_rollback_refuses_unconfirmed_or_active_printer(blocked, active, stopped):
    from types import SimpleNamespace
    ctx = SimpleNamespace(printing_now=lambda: active)
    rollback = deploy.BackendRollback(ctx)
    rollback.blocked = blocked
    rollback.record(SimpleNamespace(NAME='material', rollback=lambda *a: pytest.fail('unsafe rollback')), [])
    with pytest.raises(deploy.DeployError):
        rollback(service_stopped=stopped)


def test_install_failure_calls_backend_rollback(monkeypatch):
    events = []
    components_for_test(monkeypatch, events, fail_install='preload')
    component = deploy.REGISTRY['config']
    component.install = lambda ctx: 'configuration receipt'
    component.rollback = lambda ctx, receipt: events.append(('restored', receipt))
    assert deploy.main() == 1
    assert events[-1] == ('restored', 'configuration receipt')


def test_successful_preload_does_not_restart_backend_twice(monkeypatch):
    events = []
    components_for_test(monkeypatch, events)
    deploy.REGISTRY['config'].RESTART_AFTER = 'klipper'
    deploy.REGISTRY['preload'].RESTARTS_BACKEND = True
    monkeypatch.setattr(deploy.Context, 'restart_klipper', lambda ctx: pytest.fail('redundant restart'))
    assert deploy.main() == 0


@pytest.mark.parametrize('rollback_fails', [False, True])
@pytest.mark.parametrize('recovery_ready', [False, True])
def test_final_restart_failure_restores_backend_before_one_recovery_attempt(monkeypatch, rollback_fails, recovery_ready):
    events = []
    components_for_test(monkeypatch, events)
    monkeypatch.setattr(sys, 'argv', ['deploy.py', 'install', 'config'])
    component = deploy.REGISTRY['config']
    component.install = lambda ctx: 'receipt'
    component.RESTART_AFTER = 'klipper'
    component.status = lambda ctx: None
    def rollback(ctx, receipt):
        events.append('restore')
        if rollback_fails:
            raise OSError('concurrent edit')
    component.rollback = rollback
    def restart(ctx):
        events.append('restart')
        return recovery_ready and events.count('restart') == 2
    monkeypatch.setattr(deploy.Context, 'restart_klipper', restart)
    assert deploy.main() == 1
    assert [e for e in events if isinstance(e, str)] == ['restart', 'restore'] + ([] if rollback_fails else ['restart'])


@pytest.mark.parametrize('fails',[False,True])
def test_explicit_touchscreen_recovery_uses_receipt_without_install(monkeypatch,fails):
    journal='/opt/wondermaker_plus-transactions/'+'a'*32+'.json'
    monkeypatch.setattr(sys,'argv',['deploy.py','recover','touchscreen','--journal',journal])
    monkeypatch.setattr(deploy.Context,'printing_now',lambda ctx:False)
    events=[]
    def rollback(ctx,receipt):
        events.append(receipt)
        if fails:raise OSError('concurrent edit')
    component=deploy.REGISTRY['touchscreen']
    monkeypatch.setattr(component,'rollback',rollback)
    monkeypatch.setattr(component,'cleanup',lambda ctx,action:events.append(action))
    monkeypatch.setattr(component,'install',lambda ctx:pytest.fail('recovery installed a candidate'))
    monkeypatch.setattr(component,'preflight',lambda ctx:pytest.fail('recovery used installation preflight'))
    monkeypatch.setattr(deploy.Context,'restart_klipper',lambda ctx:pytest.fail('recovery restarted Klipper'))
    assert deploy.main()==int(fails)
    assert events==[{'kind':'touchscreen-transaction','journal':journal}]+([] if fails else ['install'])


@pytest.mark.parametrize('args',[
    ['recover','all'], ['recover','config'], ['recover','touchscreen'], ['recover','moonraker','--journal','x'],
    ['recover','touchscreen','--journal','/tmp/arbitrary.json'],
    ['status','touchscreen','--journal','unused'],
    ['recover','touchscreen','--journal','/opt/wondermaker_plus-transactions/'+'a'*32+'.json','--no-restart'],
])
def test_recovery_rejects_bad_arguments_before_contact(monkeypatch,args):
    monkeypatch.setattr(sys,'argv',['deploy.py',*args])
    monkeypatch.setattr(deploy.Context,'printing_now',lambda ctx:pytest.fail('invalid command contacted printer'))
    with pytest.raises(SystemExit) as error:deploy.main()
    assert error.value.code==2


def test_recovery_refuses_active_print(monkeypatch):
    monkeypatch.setattr(sys,'argv',['deploy.py','recover','touchscreen','--journal',
        '/opt/wondermaker_plus-transactions/'+'a'*32+'.json'])
    monkeypatch.setattr(deploy.Context,'printing_now',lambda ctx:True)
    monkeypatch.setattr(deploy.REGISTRY['touchscreen'],'rollback',lambda *a:pytest.fail('active print recovery'))
    with pytest.raises(SystemExit,match='print is in progress'):deploy.main()


def test_backend_rollback_rechecks_printer_between_components():
    from types import SimpleNamespace
    states=iter([False,True]);events=[]
    ctx=SimpleNamespace(printing_now=lambda:next(states))
    rollback=deploy.BackendRollback(ctx)
    for name in ('config','material'):
        component=SimpleNamespace(NAME=name,rollback=lambda ctx,receipt:events.append(receipt))
        rollback.record(component,name)
    with pytest.raises(deploy.DeployError,match='became active'):
        rollback()
    assert events==['material']
    assert [component.NAME for component,_ in rollback.pending]==['config']
    ctx.printing_now=lambda:False
    rollback()
    assert events==['material','config']
    assert not rollback.pending


def test_preload_install_adds_moonraker_and_screen_bridge(monkeypatch):
    events = []
    components_for_test(monkeypatch, events)
    monkeypatch.setattr(sys, 'argv', ['deploy.py', 'install', 'preload'])
    assert deploy.main() == 0
    # components_for_test orders config, touchscreen, moonraker, preload.
    order = ['config', 'touchscreen', 'moonraker', 'preload']
    assert events == [('check', n) for n in order] + [('install', n) for n in order]


def test_recover_moonraker_runs_without_http_precheck(monkeypatch):
    monkeypatch.setattr(sys, 'argv', ['deploy.py', 'recover', 'moonraker'])
    def unavailable(ctx):
        pytest.fail('Outer HTTP gate would prevent recovery of stopped Moonraker')
    monkeypatch.setattr(deploy.Context, 'printing_now', unavailable)
    called = []
    monkeypatch.setattr(deploy.REGISTRY['moonraker'], 'recover', lambda ctx, path: called.append(path))
    monkeypatch.setattr(deploy.REGISTRY['moonraker'], 'cleanup', lambda ctx, action: called.append(action))
    assert deploy.main() == 0
    assert called == [None, 'install']


@pytest.mark.parametrize('component,path', [
    ('config', '/home/u/printer_data/config/.wmp-config-backup-' + 'a' * 32),
    ('preload', '/home/u/wmp/preload-stage-abc123')])
def test_recover_component_uses_printer_side_path(monkeypatch, component, path):
    monkeypatch.setattr(sys, 'argv', ['deploy.py', 'recover', component, '--journal', path])
    monkeypatch.setattr(deploy.Context, 'printing_now', lambda ctx: False)
    called = []
    monkeypatch.setattr(deploy.REGISTRY[component], 'recover', lambda ctx, value: called.append(value))
    monkeypatch.setattr(deploy.REGISTRY[component], 'cleanup', lambda ctx, action: called.append(action))
    assert deploy.main() == 0
    assert called == [path, 'install']


def test_observation_reconnect_discards_both_old_handles(monkeypatch):
    from types import SimpleNamespace as NS
    ctx = deploy.Context(NS())
    closed = []
    ctx._ssh = NS(close=lambda: closed.append('ssh'))
    ctx._sftp = NS(close=lambda: closed.append('sftp'))
    replacement = object()
    def connect():
        assert ctx._ssh is None and ctx._sftp is None
        ctx._ssh = replacement
        return replacement
    monkeypatch.setattr(ctx, 'ssh', connect)
    assert ctx.reconnect_ssh() is replacement
    assert closed == ['sftp', 'ssh']

@pytest.mark.parametrize('state', ['ready', 'error', 'shutdown'])
def test_screen_startup_wait_preserves_repair_in_error_states(monkeypatch, state):
    import json
    ctx = deploy.Context(type('Args', (), {})())
    responses = iter(['startup', state])
    monkeypatch.setattr(ctx, 'moonraker', lambda path: json.dumps({'result': {'state': next(responses)}}))
    monkeypatch.setattr(deploy.time, 'sleep', lambda delay: None)
    monkeypatch.setattr(ctx, 'restart_klipper', lambda: pytest.fail('startup wait restarted controllers'))
    ctx.wait_for_backend()


def test_screen_startup_wait_stops_on_timeout_without_restart(monkeypatch):
    import json
    ctx = deploy.Context(type('Args', (), {})())
    monkeypatch.setattr(ctx, 'moonraker', lambda path: json.dumps({'result': {'state': 'startup'}}))
    with pytest.raises(deploy.DeployError, match='No additional controller restart'):
        ctx.wait_for_backend(timeout=0)


@pytest.mark.parametrize('state', ['error', 'shutdown'])
def test_repairs_do_not_require_a_preliminary_firmware_restart(monkeypatch, state):
    import json
    ctx = deploy.Context(type('Args', (), {})())
    def reply(path):
        if path.startswith('/printer/objects/query'):
            raise OSError('Klipper is not ready')
        return json.dumps({'result': {'state': state}})
    monkeypatch.setattr(ctx, 'moonraker', reply)
    assert ctx.printing_now() is False


@pytest.mark.parametrize('lose_guard', [False, True])
def test_final_controller_restart_requires_fresh_guard_verification(monkeypatch, lose_guard):
    from types import SimpleNamespace as NS
    from components import ORDER
    events = []
    def component(name):
        def install(ctx):
            events.append(name)
            if name == 'preload':
                events.append('activation guard check')
        def verify(ctx):
            events.append('final guard check')
            if lose_guard:
                raise deploy.DeployError('screen restarted without guard')
        return NS(NAME=name, RESTART_AFTER='klipper' if name in ('config', 'material') else None,
                  preflight=lambda ctx: None, install=install, status=lambda ctx: None,
                  verify_guard=verify)
    monkeypatch.setattr(deploy, 'REGISTRY', {name: component(name) for name in ORDER})
    monkeypatch.setattr(deploy, 'ORDER', ORDER)
    monkeypatch.setattr(sys, 'argv', ['deploy.py', 'install', 'all'])
    monkeypatch.setattr(deploy.Context, 'printing_now', lambda ctx: False)
    monkeypatch.setattr(deploy.Context, 'restart_klipper', lambda ctx: events.append('controller restart') or True)
    assert deploy.main() == int(lose_guard)
    assert events[:7] == ['config', 'material', 'moonraker', 'preload', 'activation guard check', 'touchscreen', 'shaper']
    if lose_guard:
        assert events[-1] == 'final guard check' and 'controller restart' not in events
    else:
        assert events[-2:] == ['final guard check', 'controller restart']


@pytest.mark.parametrize('active,pid,loaded,allowed', [
    ('inactive', '0', 'loaded', True), ('failed', '0', 'loaded', True),
    ('active', '10', 'loaded', False), ('inactive', '10', 'loaded', False),
    ('inactive', '0', 'not-found', False)])
def test_repair_http_offline_requires_stopped_service(monkeypatch, active, pid, loaded, allowed):
    ctx = deploy.Context(type('Args', (), {})())
    def offline(path): raise OSError('HTTP offline')
    monkeypatch.setattr(ctx, 'moonraker', offline)
    monkeypatch.setattr(ctx, 'backend_service_status', lambda: {
        'LoadState': loaded, 'ActiveState': active, 'MainPID': pid})
    if allowed: assert ctx.printing_now() is False
    else:
        with pytest.raises(deploy.DeployError, match='cannot establish'): ctx.printing_now()


def test_completed_preload_is_undone_before_earlier_helpers():
    from types import SimpleNamespace
    events = []
    ctx = SimpleNamespace(printing_now=lambda: False)
    rollback = deploy.BackendRollback(ctx)
    for name in ('config', 'material', 'preload'):
        component = SimpleNamespace(NAME=name,
            rollback=lambda ctx, receipt: events.append(receipt['name']),
            finish_recovery=lambda ctx: events.append('restart restored'))
        rollback.record(component, {'name': name})
    rollback()
    rollback()
    assert events == ['preload', 'material', 'config', 'restart restored']
    assert not rollback.pending


def test_rollback_checks_all_handlers_before_first_undo():
    from types import SimpleNamespace
    events = []
    rollback = deploy.BackendRollback(SimpleNamespace(printing_now=lambda: False))
    rollback.record(SimpleNamespace(NAME='config'), {})
    rollback.record(SimpleNamespace(NAME='material', rollback=lambda *a: events.append('undo')), {})
    with pytest.raises(deploy.DeployError, match='component: config'): rollback()
    assert not events


@pytest.mark.parametrize('field,value', [('pause_resume', {'is_paused': True}),
                                        ('virtual_sdcard', {'is_active': True})])
def test_error_label_does_not_hide_current_print_activity(monkeypatch, field, value):
    import json
    ctx = deploy.Context(type('Args', (), {})())
    status = {'print_stats': {'state': 'error'}, field: value}
    monkeypatch.setattr(ctx, 'moonraker', lambda path: json.dumps({'result': {'status': status}}))
    assert ctx.printing_now()


def test_uninstall_orders_consumers_before_configuration_and_helpers(monkeypatch):
    from types import SimpleNamespace
    events = []
    names = ['config', 'material', 'moonraker', 'preload', 'touchscreen', 'shaper']
    registry = {name: SimpleNamespace(NAME=name, RESTART_AFTER=None,
        uninstall=lambda ctx, name=name: events.append(name)) for name in names}
    monkeypatch.setattr(deploy, 'ORDER', names)
    monkeypatch.setattr(deploy, 'REGISTRY', registry)
    monkeypatch.setattr(deploy.Context, 'printing_now', lambda ctx: False)
    monkeypatch.setattr(sys, 'argv', ['deploy.py', 'uninstall', 'all'])
    assert deploy.main() == 0
    assert events == ['touchscreen', 'shaper', 'config', 'material', 'preload', 'moonraker']


def test_uninstall_failure_retains_later_dependencies(monkeypatch):
    from types import SimpleNamespace
    events = []
    def failed(ctx):
        events.append('config')
        raise deploy.DeployError('configuration publication unconfirmed')
    registry = {
        'config': SimpleNamespace(NAME='config', RESTART_AFTER=None, uninstall=failed),
        'material': SimpleNamespace(NAME='material', RESTART_AFTER=None,
                                    uninstall=lambda ctx: events.append('removed helpers'))}
    monkeypatch.setattr(deploy, 'ORDER', ['config', 'material'])
    monkeypatch.setattr(deploy, 'REGISTRY', registry)
    monkeypatch.setattr(deploy.Context, 'printing_now', lambda ctx: False)
    monkeypatch.setattr(sys, 'argv', ['deploy.py', 'uninstall', 'all'])
    assert deploy.main() == 1
    assert events == ['config']


@pytest.mark.parametrize('outcome', ['success', 'rolled_back', 'unconfirmed'])
def test_printer_cleanup_runs_after_success_or_confirmed_rollback_only(monkeypatch, outcome):
    from types import SimpleNamespace
    import preload_bundle
    receipt = {'kind': 'preload-stage', 'phase': 'publication', 'stage': '/home/user/wmp/preload-stage-completed'}
    events = []

    def later(ctx):
        if outcome != 'success':
            raise deploy.DeployError('later component failed')

    def rollback(ctx, value):
        events.append('rollback')
        if outcome == 'unconfirmed':
            raise OSError('restore unconfirmed')

    def component(name, **kwargs):
        defaults = dict(NAME=name, RESTART_AFTER=None, preflight=lambda ctx: None, install=lambda ctx: None,
                        cleanup=lambda ctx, action: events.append(('cleanup', name, action)))
        defaults.update(kwargs)
        return SimpleNamespace(**defaults)

    components = {
        'moonraker': component('moonraker'),
        'preload': component('preload', install=lambda ctx: receipt, rollback=rollback,
                             finish_recovery=lambda ctx: events.append('restart')),
        'touchscreen': component('touchscreen', install=later),
    }
    monkeypatch.setattr(deploy, 'ORDER', ['moonraker', 'preload', 'touchscreen'])
    monkeypatch.setattr(deploy, 'REGISTRY', components)
    monkeypatch.setattr(deploy.Context, 'printing_now', lambda ctx: False)
    monkeypatch.setattr(preload_bundle, 'bundle_relative', lambda root: preload_bundle.BUNDLE)
    monkeypatch.setattr(sys, 'argv', ['deploy.py', 'install', 'preload', 'touchscreen'])
    assert deploy.main() == int(outcome != 'success')
    cleaned = [('cleanup', name, 'install') for name in ('moonraker', 'preload', 'touchscreen')]
    assert events == {'success': cleaned,
                      'rolled_back': ['rollback', 'restart'] + cleaned,
                      'unconfirmed': ['rollback']}[outcome]


def test_uninstall_cleans_each_component_after_it_is_back_to_stock(monkeypatch):
    from types import SimpleNamespace
    events = []

    def component(name, fail=False):
        def uninstall(ctx):
            events.append(('uninstall', name))
            if fail:
                raise deploy.DeployError('removal failed')
        return SimpleNamespace(NAME=name, RESTART_AFTER=None, uninstall=uninstall,
                               cleanup=lambda ctx, action: events.append(('cleanup', name, action)))
    monkeypatch.setattr(deploy, 'ORDER', ['config', 'preload', 'moonraker'])
    monkeypatch.setattr(deploy, 'REGISTRY', {'config': component('config'), 'preload': component('preload', fail=True),
                                            'moonraker': component('moonraker')})
    monkeypatch.setattr(deploy.Context, 'printing_now', lambda ctx: False)
    monkeypatch.setattr(sys, 'argv', ['deploy.py', 'uninstall', 'all'])
    assert deploy.main() == 1
    assert events == [('uninstall', 'config'), ('cleanup', 'config', 'uninstall'), ('uninstall', 'preload')]


def restartable_components(monkeypatch, events):
    from types import SimpleNamespace
    def component(name, restart):
        return SimpleNamespace(NAME=name, RESTART_AFTER=restart, preflight=lambda ctx: None,
                               install=lambda ctx: events.append(name), status=lambda ctx: None,
                               verify_guard=lambda ctx: events.append('guard'))
    names = ['config', 'material', 'moonraker', 'preload']
    monkeypatch.setattr(deploy, 'ORDER', names)
    monkeypatch.setattr(deploy, 'REGISTRY', {'config': component('config', 'klipper'),
                                            'material': component('material', 'klipper'),
                                            'moonraker': component('moonraker', None),
                                            'preload': component('preload', None)})


def test_config_and_material_activate_together_after_uploads(monkeypatch):
    events = []
    restartable_components(monkeypatch, events)
    monkeypatch.setattr(sys, 'argv', ['deploy.py', 'install', 'config', 'material'])
    monkeypatch.setattr(deploy.Context, 'printing_now', lambda ctx: False)
    monkeypatch.setattr(deploy.Context, 'restart_klipper', lambda ctx: events.append('restart') or True)
    assert deploy.main() == 0
    assert events == ['config', 'material', 'moonraker', 'preload', 'guard', 'restart']


def test_print_started_after_upload_defers_restart(monkeypatch):
    events = []
    restartable_components(monkeypatch, events)
    monkeypatch.setattr(sys, 'argv', ['deploy.py', 'install', 'config'])
    states = iter([False] * 5 + [True])
    monkeypatch.setattr(deploy.Context, 'printing_now', lambda ctx: next(states))
    monkeypatch.setattr(deploy.Context, 'restart_klipper', lambda ctx: pytest.fail('restarted during print'))
    assert deploy.main() == 1
    assert events == ['config', 'material', 'moonraker', 'preload', 'guard']


@pytest.mark.parametrize('action', ['install', 'uninstall'])
def test_interrupted_operations_are_recovered_before_any_check(monkeypatch, action):
    events = []
    components_for_test(monkeypatch, events)
    for name, journals in (('touchscreen', ['/opt/wondermaker_plus-transactions/' + 'a' * 32 + '.json']),
                           ('moonraker', [None]), ('config', [])):
        component = deploy.REGISTRY[name]
        component.interrupted = lambda ctx, journals=journals: journals
        component.recover = lambda ctx, journal, name=name: events.append(('recover', name, journal))
    for component in deploy.REGISTRY.values():
        component.preflight_uninstall = lambda ctx, name=component.NAME: events.append(('check', name))
        component.uninstall = lambda ctx, name=component.NAME: events.append(('uninstall', name))
    sys.argv[1] = action
    assert deploy.main() == 0
    recoveries = [event for event in events if event[0] == 'recover']
    assert recoveries == [('recover', 'touchscreen', '/opt/wondermaker_plus-transactions/' + 'a' * 32 + '.json'),
                          ('recover', 'moonraker', None)]
    assert events.index(recoveries[-1]) < events.index(next(e for e in events if e[0] == 'check'))


def test_failed_automatic_recovery_stops_before_changes(monkeypatch):
    events = []
    components_for_test(monkeypatch, events)
    def fail(ctx, journal):
        raise deploy.DeployError('journal unreadable')
    deploy.REGISTRY['moonraker'].interrupted = lambda ctx: [None]
    deploy.REGISTRY['moonraker'].recover = fail
    assert deploy.main() == 1
    assert not any(event[0] in ('check', 'install') for event in events)


@pytest.mark.parametrize('selected,expected', [('material', {'material', 'config', 'preload'}),
                                               ('config', {'config', 'preload'}),
                                               ('touchscreen', {'touchscreen'})])
def test_uninstall_includes_components_that_depend_on_the_selection(monkeypatch, selected, expected):
    events = []
    components_for_test(monkeypatch, events)
    from types import SimpleNamespace
    deploy.REGISTRY['material'] = SimpleNamespace(NAME='material', RESTART_AFTER=None)
    deploy.ORDER.append('material')
    for component in deploy.REGISTRY.values():
        component.preflight_uninstall = lambda ctx, name=component.NAME: events.append(('check', name))
        component.uninstall = lambda ctx, name=component.NAME: events.append(('uninstall', name))
    sys.argv[1:] = ['uninstall', selected]
    assert deploy.main() == 0
    assert {event[1] for event in events if event[0] == 'uninstall'} == expected


def test_install_creates_user_owned_wmp_before_any_component(monkeypatch, tmp_path):
    """A stock printer has no ~/wmp. The printer user creates it before any
    root-run step can; sudo only corrects an existing root-owned one."""
    import subprocess
    import preflight
    events = []
    components_for_test(monkeypatch, events)
    home = tmp_path / 'home' / 'printer'
    home.mkdir(parents=True)
    def remote(ctx, code, sudo=False, **kwargs):
        events.append(('remote', sudo))
        code = code.replace('/home/printer', str(home))
        result = subprocess.run([sys.executable, '-I', '-'], input=code, text=True, capture_output=True)
        assert result.returncode == 0, result.stderr
        return result.stdout
    monkeypatch.setattr(preflight, 'remote', remote)
    monkeypatch.setattr(deploy, 'prepare_home', REAL_PREPARE_HOME)
    monkeypatch.setattr(deploy.Context, 'ssh', lambda ctx: None, raising=False)
    original = deploy.Context.__init__
    def init(self, args):
        original(self, args)
        self.user = 'printer'
    monkeypatch.setattr(deploy.Context, '__init__', init)
    assert deploy.main() == 0
    assert events[0] == ('remote', False)  # the user-level mkdir comes first
    first_check = events.index(('check', 'config'))
    assert all(event[0] == 'remote' for event in events[:first_check])
    wmp = home / 'wmp'
    assert wmp.is_dir() and wmp.stat().st_uid == home.stat().st_uid
