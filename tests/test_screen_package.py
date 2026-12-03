"""The committed screen package is internally consistent; source freshness only warns."""
import json
import shutil
from pathlib import Path

from test_deploy import deploy  # noqa: F401  Makes the deployment tools importable.
import preload_bundle as bundle
import package_screen

ROOT = Path(__file__).resolve().parents[1]
PACKAGE = ROOT / bundle.CURRENT_BUNDLE


def test_committed_package_is_selected_and_loads():
    assert bundle.bundle_relative(ROOT) == bundle.CURRENT_BUNDLE
    descriptor = bundle.load_bundle(ROOT)
    assert descriptor['profile']['firmware'] == '1.1.13'
    assert not (PACKAGE / 'source-inputs.json').exists()
    assert not (PACKAGE / 'source.tar.gz').exists()


def test_library_needs_no_glibc_symbol_version_above_2_17():
    # The vendor client needs at most GLIBC_2.25; the library stays at the AArch64 base version.
    import re
    descriptor = json.loads((PACKAGE / 'bundle.json').read_text())
    library = (PACKAGE / descriptor['artifact']['file']).read_bytes()
    versions = {match.decode() for match in re.findall(rb'(?<![A-Z_])GLIBC_(\d+(?:\.\d+)+)\0', library)}
    assert versions == {'2.17'}
    assert set(descriptor['artifact']['needed']) <= {
        'libc.so.6', 'libdl.so.2', 'libgcc_s.so.1', 'libm.so.6', 'libpthread.so.0', 'libstdc++.so.6'}


def test_stale_screen_build_warns_and_never_refuses(tmp_path):
    root = tmp_path / 'tree'
    shutil.copytree(PACKAGE, root / bundle.CURRENT_BUNDLE)
    native = root / 'client-preload/unified-ui/native'
    native.mkdir(parents=True)
    shutil.copyfile(ROOT / 'client-preload/unified-ui/native/build_id.py', native / 'build_id.py')
    (root / 'client-preload/openace-compat').mkdir(parents=True)
    (root / 'client-preload/openace-compat/wmp_openace_compat.c').write_text('int x;\n')
    (native / 'bootstrap.cpp').write_text('// changed UI source\n')
    warning = bundle.stale_build_warning(root)
    assert warning and 'Rebuild' in warning
    assert bundle.load_bundle(root)['artifact']['file'] == 'screen.so'


def test_package_screen_copies_build_output_and_keeps_profile(tmp_path, monkeypatch):
    package = tmp_path / 'package'
    shutil.copytree(PACKAGE, package)
    candidate = tmp_path / 'candidate'
    candidate.mkdir()
    manifest = json.loads((PACKAGE / 'candidate-manifest.json').read_text())
    manifest['artifact']['path'] = 'libwmp_unified_screen_candidate.so'
    (candidate / 'manifest.json').write_text(json.dumps(manifest))
    shutil.copyfile(PACKAGE / 'screen.so', candidate / 'libwmp_unified_screen_candidate.so')
    monkeypatch.setattr(package_screen, 'PACKAGE', package)
    monkeypatch.setattr(package_screen.preload_bundle, 'load_bundle', lambda root: None)
    before = json.loads((PACKAGE / 'bundle.json').read_text())
    descriptor = package_screen.package(candidate)
    assert descriptor['profile'] == before['profile']
    assert descriptor['artifact'] == before['artifact']
    assert json.loads((package / 'candidate-manifest.json').read_text())['ui_build_id'] == manifest['ui_build_id']
