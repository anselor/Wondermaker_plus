"""After a vendor firmware update the screen service starts the stock client without WM+."""
import json
from pathlib import Path
import re
import subprocess
import sys

import pytest
from conftest import fake_client
from test_deploy import deploy  # noqa: F401  Makes the deployment tools importable.
import preload_bundle as pb


@pytest.fixture
def installed(tmp_path):
    stage = tmp_path / 'stage'
    stage.mkdir()
    lib = tmp_path / 'wmp/lib'
    drop = tmp_path / 'wmp-preload.conf'
    env_file = tmp_path / 'run/wmp-client.env'
    env_file.parent.mkdir()
    outputs = {}
    for name in ('head-config-guard', 'openace-compat'):
        filename = 'libwmp_%s.so' % name
        (stage / filename).write_bytes(name.encode())
        outputs[filename] = {'file': filename, 'sha256': pb.digest(stage / filename)}
    (stage / 'outputs.json').write_text(json.dumps(outputs))
    client = Path(fake_client(tmp_path))
    pb.publish_stage(stage, lib, drop, {'WMP_RELEASE_IDENTITY': 'r5 "test" \\ build'},
                     start_backend=True, require_guard=True, client=client, env_file=env_file)
    return dict(stage=stage, lib=lib, drop=drop, env_file=env_file, client=client)


def run_gate(installed):
    script, config = pb.client_gate_paths(installed['lib'])
    return subprocess.run([sys.executable, '-I', str(script), str(config)], capture_output=True, text=True)


def parse_environment_file(text):
    """systemd EnvironmentFile double-quoted values: backslash escapes the next character."""
    values = {}
    for line in text.splitlines():
        key, quoted = line.split('=', 1)
        assert quoted.startswith('"') and quoted.endswith('"')
        values[key] = re.sub(r'\\(.)', r'\1', quoted[1:-1])
    return values


def test_drop_in_keeps_klipper_dependency_and_moves_environment_to_the_gate(installed):
    text = installed['drop'].read_text()
    assert 'Wants=klipper.service\nAfter=klipper.service' in text
    script, config = pb.client_gate_paths(installed['lib'])
    assert 'ExecStartPre=-+/usr/bin/python3 "%s" "%s"\n' % (script, config) in text
    assert 'EnvironmentFile=-%s\n' % installed['env_file'] in text
    assert 'LD_PRELOAD' not in text and 'WMP_' not in text and 'Environment=' not in text


def test_matching_client_gets_preloads_and_guard_requirement(installed):
    result = run_gate(installed)
    assert result.returncode == 0 and result.stderr == ''
    values = parse_environment_file(installed['env_file'].read_text())
    libs = values['LD_PRELOAD'].split()
    assert [Path(lib).name for lib in libs] == ['libwmp_head-config-guard.so', 'libwmp_openace-compat.so']
    assert values['WMP_REQUIRE_HEAD_CONFIG_GUARD'] == '1'
    assert values['WMP_RELEASE_IDENTITY'] == 'r5 "test" \\ build'
    assert pb.installed_screen_environment(installed['lib'], installed['drop']) == values


def test_changed_client_starts_stock_screen_with_one_plain_line(installed):
    run_gate(installed)
    assert installed['env_file'].read_text()
    installed['client'].write_bytes(b'vendor client 1.1.14')
    result = run_gate(installed)
    assert result.returncode == 0
    assert installed['env_file'].read_text() == ''
    lines = result.stderr.strip().splitlines()
    assert len(lines) == 1 and 'update WM+ for this firmware' in lines[0]


@pytest.mark.parametrize('fault', ['client_missing', 'config_corrupt'])
def test_any_gate_error_leaves_no_preload(installed, fault):
    run_gate(installed)
    _, config = pb.client_gate_paths(installed['lib'])
    if fault == 'client_missing':
        installed['client'].unlink()
    else:
        value = json.loads(config.read_text())
        del value['environment']
        config.write_text(json.dumps(value))
    result = run_gate(installed)
    assert result.returncode == 0
    assert installed['env_file'].read_text() == ''
    assert result.stderr.startswith('WM+ disabled')


def test_client_other_than_the_package_profile_refuses_before_publication(tmp_path):
    stage = tmp_path / 'stage'
    stage.mkdir()
    (stage / 'test.so').write_bytes(b'test')
    (stage / 'outputs.json').write_text(json.dumps({'libwmp_openace-compat.so':
        {'file': 'test.so', 'sha256': pb.digest(stage / 'test.so')}}))
    drop = tmp_path / 'override'
    with pytest.raises(ValueError, match='differs from the one the screen package supports'):
        pb.publish_stage(stage, tmp_path / 'lib', drop, client=fake_client(tmp_path), expected_client='0' * 64)
    assert not drop.exists() and not (stage / 'publication.json').exists()


def test_rollback_and_factory_restore_remove_gate_files(installed):
    script, config = pb.client_gate_paths(installed['lib'])
    assert script.is_file() and config.is_file()
    pb.restore_publication(installed['stage'])
    assert not script.exists() and not config.exists() and not installed['drop'].exists()


def test_uninstall_restores_factory_files_and_removes_environment_file(installed, monkeypatch):
    from types import SimpleNamespace
    from components import preload
    run_gate(installed)
    bodies = []
    monkeypatch.setattr(preload, '_home', lambda ctx: str(installed['lib'].parent))
    monkeypatch.setattr(preload, 'DROPIN', str(installed['drop']))
    monkeypatch.setattr(preload.preload_bundle, 'CLIENT_ENV_FILE', str(installed['env_file']))
    monkeypatch.setattr(preload, '_checked', lambda *args, **kwargs: '')
    monkeypatch.setattr(preload, '_restart', lambda *args, **kwargs: None)

    def helper(ctx, c, body, sudo=False):
        bodies.append(body)
        exec(Path(pb.__file__).read_text() + '\n' + body, {'__name__': 'uninstall_helper'})
        return ''
    monkeypatch.setattr(preload, '_helper', helper)
    ctx = SimpleNamespace(ssh=lambda: None, user='test')
    preload.uninstall(ctx)
    script, config = pb.client_gate_paths(installed['lib'])
    assert not installed['env_file'].exists()
    assert not script.exists() and not config.exists() and not installed['drop'].exists()
    assert not list(installed['lib'].glob('libwmp_*.so'))


def test_restart_policy_reads_guard_from_either_drop_in_format(tmp_path, installed):
    assert 'libwmp_head-config-guard.so' in pb.installed_screen_environment(installed['lib'], installed['drop'])['LD_PRELOAD']
    legacy = tmp_path / 'legacy.conf'
    legacy.write_text('[Service]\nEnvironment="LD_PRELOAD=/home/u/wmp/lib/libwmp_head-config-guard.so"\n')
    assert pb.installed_screen_environment(tmp_path / 'other/lib', legacy) == {
        'LD_PRELOAD': '/home/u/wmp/lib/libwmp_head-config-guard.so'}
    assert pb.installed_screen_environment(tmp_path / 'other/lib', tmp_path / 'absent.conf') == {}
