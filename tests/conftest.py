"""Make installed-style Klipper helper imports available to isolated unit tests."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'klipper_extras'))


import json
import shutil
import pytest


@pytest.fixture(scope='session')
def native_candidate(tmp_path_factory):
    """Use this worktree's sealed artifact, never another branch's dev build."""
    package = Path(__file__).resolve().parents[1]/'client-preload/unified-screen1113'
    candidate = tmp_path_factory.mktemp('sealed-native-candidate')
    descriptor = json.loads((package/'bundle.json').read_text())
    manifest = json.loads((package/'candidate-manifest.json').read_text())
    shutil.copyfile(package/'candidate-manifest.json', candidate/'manifest.json')
    shutil.copyfile(package/descriptor['artifact']['file'], candidate/manifest['artifact']['path'])
    return candidate


def fake_client(directory):
    """A stand-in touchscreen client file for preload publication tests."""
    path = Path(directory) / 'fake-client'
    if not path.exists():
        path.write_bytes(b'vendor client 1.1.13')
    return str(path)


def published_environment(libdir):
    """Environment the screen gate writes for an unchanged client."""
    import json as _json
    return _json.loads((Path(libdir).parent / 'client-gate.json').read_text())['environment']


@pytest.fixture(autouse=True)
def _no_printer_home_preparation(monkeypatch):
    """deploy.prepare_home talks to the printer; tests that need it restore it."""
    deploy = getattr(sys.modules.get('test_deploy'), 'deploy', None)
    if deploy is not None and hasattr(deploy, 'prepare_home'):
        monkeypatch.setattr(deploy, 'prepare_home', lambda ctx: None)
