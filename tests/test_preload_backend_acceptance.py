"""The restarted backend is compared with the screen's contract; differences only warn."""
import json
from types import SimpleNamespace

import pytest
from test_deploy import deploy
from components import preload

CONTRACT = preload.backend_contract()
PROTOCOLS = tuple(CONTRACT['required']['wm_material'])
COMMANDS = tuple(CONTRACT['required']['commands'])


def status():
    recovery = {}
    for path, version in CONTRACT['required']['wmp_recovery'].items():
        target = recovery
        *parents, leaf = path.split('.')
        for key in parents:
            target = target.setdefault(key, {})
        target[leaf] = version
    return {
        'wm_material': {name: version for name, version in CONTRACT['required']['wm_material'].items()},
        'wmp_recovery': recovery,
        'gcode': {'commands': {name: {} for name in COMMANDS}},
    }


def check(value):
    paths=[]
    def api(path):
        paths.append(path)
        return json.dumps({'result':{'status':value}})
    result = preload.backend_mismatch(SimpleNamespace(moonraker=api, DeployError=deploy.DeployError))
    assert paths==['/printer/objects/query?wm_material&wmp_recovery&gcode']
    return result


def test_current_backend_matches():
    assert check(status()) is None


@pytest.mark.parametrize('protocol', PROTOCOLS)
@pytest.mark.parametrize('version', [None, 0, 99, True])
def test_unsupported_or_missing_protocol_is_reported(protocol, version):
    value=status()
    value['wm_material'][protocol]=version
    assert protocol in check(value)


@pytest.mark.parametrize('command', COMMANDS)
def test_each_missing_command_is_reported(command):
    value=status()
    del value['gcode']['commands'][command]
    assert command in check(value)


@pytest.mark.parametrize('obj', ['wm_material', 'wmp_recovery', 'gcode'])
def test_missing_runtime_object_is_reported_not_raised(obj):
    value=status()
    del value[obj]
    assert check(value).startswith('backend status unavailable')


@pytest.mark.parametrize('owner', ['nozzle_scrub', 'calibration_progress', 'nozzle_touch'])
def test_nozzle_protocol_change_is_reported(owner):
    current=status()
    current['wmp_recovery'][owner]['protocol']=0
    assert owner+'.protocol' in check(current)


def test_contract_declares_the_nozzle_scrub_backend():
    contract=preload.backend_contract()
    assert {'_WMP_SCRUB_HEAD','_WMP_SCRUB_HEAT','_WMP_SCRUB_COOL','_WMP_SCRUB_END','_WMP_SCRUB_ATTENTION',
            '_WMP_CALIBRATION_PHASE','_WMP_OFFSETS_RESTORE'} <= set(contract['required']['commands'])
    assert contract['required']['wmp_recovery']['nozzle_scrub.protocol']==1
    assert contract['required']['wmp_recovery']['calibration_progress.protocol']==1
    assert contract['required']['wmp_recovery']['nozzle_touch.protocol']==2


def test_delivered_contract_matches_producer_consumer_sources():
    from pathlib import Path
    root=Path(preload.ROOT)
    contract=preload.backend_contract()
    producers='\n'.join(p.read_text(encoding='utf-8') for p in (root/'klipper_extras').glob('*.py'))
    consumers='\n'.join(p.read_text(encoding='utf-8') for directory in ('client-preload','config/live')
        for p in (root/directory).rglob('*') if p.is_file() and p.suffix in ('.hpp','.cpp','.c','.cfg'))
    for owner in ('wm_material','wmp_recovery'):
        for path in contract['required'][owner]:
            leaf=path.split('.')[-1]
            assert ('"'+leaf+'"') in producers or ("'"+leaf+"'") in producers, path
            assert leaf in consumers, path
    for command in contract['required']['commands']:
        assert ('"'+command+'"') in producers or ("'"+command+"'") in producers, command
        if command not in contract['backend_owned_commands']:
            assert command in consumers, command
    assert 'prefix = "WMP_CHECK_SCRIPT_GENERATION SESSION=' in producers


@pytest.mark.parametrize('value', [None, 0, 2, True, 'unsupported'])
def test_optional_capabilities_never_become_installation_requirements(value):
    current=status()
    for name in preload.backend_contract()['optional']['wm_material']:
        current['wm_material'][name]=value
    assert check(current) is None


@pytest.mark.parametrize('change', ['version','protocol_type','duplicate_command','overlap','unknown_group'])
def test_malformed_delivered_contract_is_rejected(tmp_path,change):
    from pathlib import Path
    value=preload.backend_contract()
    if change=='version':value['version']=True
    elif change=='protocol_type':value['required']['wm_material']['print_start_protocol']=True
    elif change=='duplicate_command':value['required']['commands'].append(value['required']['commands'][0])
    elif change=='overlap':value['optional']['wm_material']['print_start_protocol']=1
    else:value['required']['unexpected']={}
    path=tmp_path/preload.BACKEND_CONTRACT_PATH
    path.parent.mkdir(parents=True)
    path.write_text(json.dumps(value))
    with pytest.raises(ValueError):preload.backend_contract(tmp_path)


def test_malformed_contract_never_breaks_the_installer(tmp_path, monkeypatch):
    """A bad backend_contract.json is reported after restart; uninstall and every other action still load."""
    path=tmp_path/preload.BACKEND_CONTRACT_PATH
    path.parent.mkdir(parents=True)
    path.write_text('{not json')
    monkeypatch.setattr(preload,'ROOT',str(tmp_path))
    result=preload.backend_mismatch(SimpleNamespace(moonraker=lambda path: pytest.fail('queried with no contract'),
                                                    DeployError=deploy.DeployError))
    assert result.startswith('backend status unavailable')


@pytest.mark.parametrize('state',['error','shutdown'])
def test_contract_refactor_keeps_preexisting_backend_error_restart_acceptance(monkeypatch,state):
    before={'state':state,'state_message':'Existing printer configuration issue','process_id':1}
    after=dict(before,process_id=2)
    replies=iter([before,after,after])
    monkeypatch.setattr(preload,'_printer_info',lambda ctx:next(replies))
    monkeypatch.setattr(preload.time,'sleep',lambda delay:None)
    verified=[]
    monkeypatch.setattr(preload,'verify_guard',lambda ctx:verified.append(True))
    monkeypatch.setattr(preload,'run',lambda connection,command,**kwargs:
                        ('active\n' if 'is-active' in command else '', '', 0))
    ctx=SimpleNamespace(DeployError=deploy.DeployError)
    preload._restart(ctx,object())
    assert verified==[True] and ctx.preload_backend_ready is False
