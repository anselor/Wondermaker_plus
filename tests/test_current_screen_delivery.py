"""Unified screen package selection and the config parser it shares with reconcile."""
import json
from pathlib import Path
import shutil

import pytest
from test_deploy import deploy  # noqa: F401
import preload_bundle as pb

ROOT = Path(__file__).resolve().parents[1]


@pytest.fixture
def package(tmp_path):
    root = tmp_path / 'repo'
    shutil.copytree(ROOT / pb.CURRENT_BUNDLE, root / pb.CURRENT_BUNDLE)
    return root, root / pb.CURRENT_BUNDLE


def test_current_package_precedes_historical(package):
    root, _ = package
    legacy = root / pb.BUNDLE
    legacy.mkdir(exist_ok=True, parents=True)
    (legacy / 'bundle.json').write_text('invalid historical descriptor')
    assert pb.bundle_relative(root) == pb.CURRENT_BUNDLE
    assert pb.load_bundle(root)['artifact']['file'] == 'screen.so'


@pytest.mark.parametrize('missing', ['bundle.json', 'screen.so'])
def test_incomplete_current_package_cannot_fall_back(package, missing):
    root, directory = package
    (directory / missing).unlink()
    with pytest.raises((ValueError, OSError)):
        pb.load_bundle(root)


def test_changed_artifact_refuses_before_loader(package, monkeypatch):
    root, directory = package
    (directory / 'screen.so').write_bytes(b'changed artifact')
    monkeypatch.setattr(pb, 'exact_profile', lambda *args: True)
    monkeypatch.setattr(pb, 'verify_dependencies', lambda *args: pytest.fail('changed artifact reached loader'))
    with pytest.raises(ValueError, match='do not match bundle.json'):
        pb.select_delivery(root, 'exact-client')


def test_exact_client_runs_loader_check_without_scope_or_sources(package, monkeypatch):
    root, directory = package
    monkeypatch.setattr(pb, 'exact_profile', lambda *args: True)
    checked = []
    monkeypatch.setattr(pb, 'verify_dependencies', lambda bundle, artifact: checked.append(artifact))
    assert pb.select_delivery(root, 'exact-client')
    assert checked == [directory / 'screen.so']


def test_loader_failure_propagates(package, monkeypatch):
    root, _ = package
    monkeypatch.setattr(pb, 'exact_profile', lambda *args: True)
    def incompatible(*args):
        raise ValueError('required symbol missing')
    monkeypatch.setattr(pb, 'verify_dependencies', incompatible)
    with pytest.raises(ValueError, match='required symbol missing'):
        pb.select_delivery(root, 'exact-client')


def test_remote_preflight_ships_only_package_bytes(package):
    root, _ = package
    script = pb.preflight_script(root, '/home/test/TM_T1/bin/client')
    compile(script, '<preflight>', 'exec')
    assert pb.CURRENT_BUNDLE + '/bundle.json' in script
    assert 'source-inputs' not in script.split('import tempfile')[-1]


def test_remote_preflight_refuses_other_client_in_plain_words(package):
    root, _ = package
    script = pb.preflight_script(root, '/nonexistent/client')
    with pytest.raises(ValueError, match='client 1.1.13'):
        exec(script, {'__name__': 'screen_preflight'})


def test_absent_current_package_keeps_legacy_selection(tmp_path):
    assert pb.bundle_relative(tmp_path) == pb.BUNDLE
    assert pb.load_bundle(tmp_path) is None


@pytest.mark.parametrize('exists', [True, False])
def test_linked_current_package_cannot_redirect_or_downgrade(tmp_path, exists):
    directory = tmp_path / pb.CURRENT_BUNDLE
    directory.parent.mkdir(parents=True)
    target = tmp_path / 'elsewhere'
    if exists:
        target.mkdir()
    directory.symlink_to(target, target_is_directory=True)
    assert pb.bundle_relative(tmp_path) == pb.CURRENT_BUNDLE
    with pytest.raises(ValueError, match='symlink'):
        pb.load_bundle(tmp_path)


def test_sensor_contract_ignores_only_empty_lines():
    section='filament_switch_sensor filament2'
    source='\n{% if ready %}\n\nPAUSE\n{% endif %}\n'
    compact='{% if ready %}\nPAUSE\n{% endif %}'
    assert pb.config_contract_value(section,'runout_gcode',source)==compact
    assert pb.config_contract_value('delayed_gcode delayed_pause2','gcode',source)==compact
    for changed in (compact.replace('PAUSE','RESUME'),compact.replace('if ready','if true'),compact+'\nG28'):
        assert pb.config_contract_value(section,'runout_gcode',changed)!=compact
    assert pb.config_contract_value('gcode_macro OTHER','gcode',source)!=compact


def test_include_parser_matches_vendor_klipper_order_and_comments(tmp_path):
    import importlib.util
    source=ROOT/'analysis/fw_1.1.13_payload/root/home/t13dp/klipper/klippy/configfile.py'
    if not source.is_file():
        pytest.skip('vendor configuration parser fixture required')
    spec=importlib.util.spec_from_file_location('vendor_config_parity', source)
    vendor=importlib.util.module_from_spec(spec)
    spec.loader.exec_module(vendor)
    printer=tmp_path/'printer.cfg'
    printer.write_text('[gcode_macro TEST]\nvariable_value: 1\ngcode: OLD\n'
                       '[include parts/*.cfg]\n'
                       '[gcode_macro TEST]\nvariable_value: 4\n'
                       '[include optional-*.cfg]\n')
    (tmp_path/'parts').mkdir()
    (tmp_path/'parts/a.cfg').write_text('[gcode_macro TEST] # header\nvariable_value: 2\ngcode:\n  G1 X1 # comment\n  M400\n')
    (tmp_path/'parts/b.cfg').write_text('[gcode_macro TEST]\nvariable_value: 3 ; trailing\n')
    instance=object.__new__(vendor.PrinterConfig)
    instance.printer=None
    expected=instance._build_config_wrapper(printer.read_text(),str(printer)).fileconfig
    actual=pb.read_active_config(printer)
    assert {s:dict(actual.items(s)) for s in actual.sections()} == {s:dict(expected.items(s)) for s in expected.sections()}
