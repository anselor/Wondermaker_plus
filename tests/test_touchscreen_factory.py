"""Explicit removal restores the first baseline across multiple UI updates."""
import copy
import json
import pytest
from test_touchscreen_transaction import fixture, Services
import touchscreen_transaction as tx
import touchscreen_runtime as runtime


@pytest.mark.parametrize('existing',[False,True])
def test_two_updates_restore_original_files_camera_and_services(tmp_path, existing):
    first, api, services, directory, original, camera, states = fixture(tmp_path,existing)
    first.receipt['factory_before']=None
    first.save();first.install()
    runtime.commit_factory(tmp_path,first)
    baseline=json.loads((tmp_path/'factory-baseline').read_text())
    second=tx.Transaction(tmp_path/'second.json',services,api)
    second.prepare([(directory/'screen.py',b'screen version two',0o755)])
    second.receipt['factory_before']=copy.deepcopy(baseline)
    second.save();second.install()
    runtime.commit_factory(tmp_path,second)
    removal=tx.Transaction(tmp_path/'factory-baseline',services,api)
    removal.restore()
    assert {p.name:tx.snapshot(p) for p in directory.iterdir()}==original
    assert (api.cameras,api.selected)==camera
    assert services.states==states
    removal.restore()  # Idempotent explicit removal.


def test_rollback_of_update_restores_previous_factory_inventory(tmp_path):
    first, api, services, directory, _, _, _=fixture(tmp_path,False)
    first.receipt['factory_before']=None
    first.save();first.install();runtime.commit_factory(tmp_path,first)
    before=json.loads((tmp_path/'factory-baseline').read_text())
    second=tx.Transaction(tmp_path/'second.json',services,api)
    second.prepare([(directory/'screen.py',b'screen two',0o644)])
    second.receipt['factory_before']=before
    second.save();second.install();runtime.commit_factory(tmp_path,second)
    second.restore();runtime.rewind_factory(tmp_path,second)
    assert json.loads((tmp_path/'factory-baseline').read_text())==before
    tx.Transaction(tmp_path/'factory-baseline',services,api).restore()


def test_interrupted_inventory_commit_is_completed_from_applied_receipt(tmp_path):
    first, api, services, _, _, _, _=fixture(tmp_path,False)
    first.receipt['factory_before']=None;first.save();first.install()
    (tmp_path/'factory-pending').write_text(json.dumps({'journal':first.path.name}))
    ports=type('Ports',(),{'services':services,'request':api})
    runtime.settle_factory(tmp_path,ports)
    assert not (tmp_path/'factory-pending').exists()
    assert json.loads((tmp_path/'factory-baseline').read_text())['generation']==first.path.name


def test_unknown_edit_is_copied_and_factory_restore_completes(tmp_path, capsys):
    first, _, _, directory, _, _, _=fixture(tmp_path,False)
    first.receipt['factory_before']=None;first.save();first.install()
    runtime.commit_factory(tmp_path,first)
    (directory/'screen.py').write_bytes(b'operator edit')
    restored=tx.Transaction(tmp_path/'factory-baseline',first.services,first.request)
    restored.restore()
    assert not (directory/'screen.py').exists()  # WM+ created it
    assert (directory/'nginx').read_bytes()!=b'candidate nginx'
    [copy]=list(directory.glob('screen.py.bak-*'))
    assert copy.read_bytes()==b'operator edit'
    assert ('Removed WM+ from screen.py; your previous copy is at %s if you want to compare.' % copy) in capsys.readouterr().out
    restored.restore()  # repeating keeps the one copy
    assert len(list(directory.glob('screen.py.bak-*')))==1


def test_served_web_file_copies_go_outside_the_served_directory():
    assert str(tx.copy_directory('/opt/wondermaker_plus/www/js/app.js')) == '/opt/wondermaker_plus/backups/www/js'
    assert tx.copy_directory('/opt/wondermaker_plus/wmp_screen.py') is None
    assert tx.copy_directory('/etc/systemd/system/wmp-screen.service') is None


def legacy_fixture(tmp_path):
    from test_touchscreen_settings import API
    root=tmp_path/'printer'
    prefix=root/'opt/wondermaker_plus'
    (prefix/'backup').mkdir(parents=True)
    original=b'server {\n}\n'
    (prefix/'backup/fluidd.orig').write_bytes(original)
    (prefix/'wmp_screen.py').write_bytes(b'legacy screen')
    site=root/'etc/nginx/sites-available/fluidd';site.parent.mkdir(parents=True)
    site.write_bytes(b'server {\n    include /opt/wondermaker_plus/nginx-screen.conf; # wondermaker_plus\n}\n')
    units=root/'etc/systemd/system';units.mkdir(parents=True)
    for unit in (tx.SCREEN,tx.FIXER):
        (units/unit).write_bytes(b'[Service]\nExecStart=/opt/wondermaker_plus/wmp_screen.py\n')
    services=Services(True)
    api=API(False)
    import touchscreen_settings as settings
    receipt=settings.prepare(api);settings.apply(api,receipt,lambda _:None)
    ports=type('Ports',(),{'services':services,'request':api})
    directory=tmp_path/'transactions';directory.mkdir()
    return directory,ports,root,site,original




def test_edited_touchscreen_file_is_kept_then_replaced(tmp_path):
    """Owner rule (2026-12-05): an update over a WM+ touchscreen file that is
    not what WM+ installed keeps a copy beside it and replaces it; the factory
    original stays the one recorded at the first install."""
    import kept_copy
    first, api, services, directory, original, _, _ = fixture(tmp_path, True)
    first.receipt['factory_before'] = None
    first.save(); first.install(); runtime.commit_factory(tmp_path, first)
    baseline = json.loads((tmp_path/'factory-baseline').read_text())
    (directory/'screen.py').write_bytes(b'operator edit')
    second = tx.Transaction(tmp_path/'second.json', services, api)
    second.prepare([(directory/'screen.py', b'screen version two', 0o755),
                    (directory/'nginx', b'candidate nginx', 0o644)])
    second.receipt['factory_before'] = copy.deepcopy(baseline)
    runtime.factory_candidate(baseline, second.receipt, 'second.json')  # no refusal
    differing = runtime.differing_files(baseline, second.receipt)
    assert [row['path'] for row in differing] == [str((directory/'screen.py').absolute())]
    kept = [kept_copy.keep_copy(row['path'], bytes.fromhex(row['before']['data'])) for row in differing]
    second.save(); second.install(); runtime.commit_factory(tmp_path, second)
    assert (directory/'screen.py').read_bytes() == b'screen version two'
    assert [open(path, 'rb').read() for path in kept] == [b'operator edit']
    # Explicit removal still restores the first install's originals.
    tx.Transaction(tmp_path/'factory-baseline', services, api).restore()
    assert {p.name: tx.snapshot(p) for p in directory.iterdir() if '.bak-' not in p.name} == original


def test_unchanged_touchscreen_update_keeps_nothing(tmp_path):
    first, api, services, directory, _, _, _ = fixture(tmp_path, True)
    first.receipt['factory_before'] = None
    first.save(); first.install(); runtime.commit_factory(tmp_path, first)
    baseline = json.loads((tmp_path/'factory-baseline').read_text())
    second = tx.Transaction(tmp_path/'second.json', services, api)
    second.prepare([(directory/'screen.py', b'screen version two', 0o755)])
    assert runtime.differing_files(baseline, second.receipt) == []


def test_touchscreen_install_prints_each_kept_copy(monkeypatch, capsys):
    from types import SimpleNamespace
    from components import touchscreen
    import preflight
    monkeypatch.setattr(touchscreen, 'upload', lambda client: '/tmp/stage')
    journal = []
    def code(action, source, path):
        journal.append(path); return action
    monkeypatch.setattr(touchscreen, 'transaction_code', code)
    copy_path = '/opt/wondermaker_plus/wmp_screen.py.bak-20261205T010203Z'
    monkeypatch.setattr(preflight, 'remote', lambda ctx, code, **kw: touchscreen.RESULT_MARKER + json.dumps(
        {'state': 'applied', 'journal': journal[-1], 'kept': [['wmp_screen.py', copy_path]]}))
    touchscreen.install(SimpleNamespace(ssh=lambda: None, DeployError=RuntimeError))
    assert ('Replaced wmp_screen.py; your previous copy is at %s if you want to compare.' % copy_path) in capsys.readouterr().out
