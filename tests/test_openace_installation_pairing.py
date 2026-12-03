"""Optional paired installer checks through the explicitly shared public factory.

Set OPENACE_INSTALLATION_FACTORY to the owner's offline pairing.py and optionally
OPENACE_INSTALLATION_SOURCE to an explicitly published successor. These tests
never use an installed printer.
"""
import hashlib
import importlib.util
import json
import os
from pathlib import Path
import shutil
import pytest
from test_deploy import deploy
import reconcile_screen_config as reconcile

ROOT = Path(__file__).resolve().parents[1]
VENDOR = ROOT/'analysis/fw_1.1.13_payload/root/home/t13dp/klipper/klippy/configfile.py'


@pytest.fixture(scope='module')
def paired_factory(tmp_path_factory):
    location = os.environ.get('OPENACE_INSTALLATION_FACTORY')
    if not location:
        pytest.skip('Explicit public offline openACE installation factory required')
    path = Path(location)
    spec = importlib.util.spec_from_file_location('openace_public_installation_pairing', path)
    factory = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(factory)
    work = tmp_path_factory.mktemp('paired-openace-installer')
    frozen = work/'source'
    source = Path(os.environ.get('OPENACE_INSTALLATION_SOURCE', factory.SOURCE)).resolve()
    shutil.copytree(source, frozen,
        ignore=shutil.ignore_patterns('.git', '__pycache__', '.pytest_cache', '.venv'))
    factory.SOURCE = frozen
    hashes = {str(p.relative_to(frozen)): hashlib.sha256(p.read_bytes()).hexdigest()
              for p in sorted(frozen.rglob('*')) if p.is_file() and not p.is_symlink()}
    (work/'input-hashes.json').write_text(json.dumps(dict(
        factory=hashlib.sha256(path.read_bytes()).hexdigest(), source=str(source), openace=hashes), indent=2))
    return factory, work


def parsed_options(config):
    if not VENDOR.is_file():
        pytest.skip('Exact vendor config parser required')
    spec = importlib.util.spec_from_file_location('paired_vendor_config', VENDOR)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    parser = module.PrinterConfig.__new__(module.PrinterConfig)
    parser.printer = None
    main = config/'printer.cfg'
    parsed = parser._build_config_wrapper(main.read_text(), str(main)).fileconfig
    return {section: dict(parsed.items(section)) for section in parsed.sections()}


@pytest.mark.parametrize('order', ['wm-first', 'openace-first'])
def test_disposable_combined_configuration_preservation(paired_factory, monkeypatch, order):
    factory, work = paired_factory
    paths = factory.create_case(work/order)
    config = Path(paths['config'])
    shutil.copytree(ROOT/'config/stock', config, dirs_exist_ok=True)
    main = config/'printer.cfg'
    tail = reconcile.SAVE_MARKER + b'\n#*# [probe]\n#*# z_offset = 1.234\n'
    main.write_bytes(main.read_bytes() + b'\n' + tail)
    originals = {p.name: p.read_bytes() for p in config.iterdir() if p.is_file()}

    publications = []

    def wm_apply():
        planned = reconcile.plan(ROOT, config)
        # Exercise the production publication journal and rollback, not direct
        # writes of the plan. Only this disposable configuration is touched.
        snapshot = {p.name: p.read_bytes() for p in config.iterdir() if p.is_file()}
        backup = reconcile.publish(config, planned)
        if planned['changes']:
            assert json.loads((backup/'journal.json').read_text())['state'] == 'published'
            published = {p.name: p.read_bytes() for p in config.iterdir() if p.is_file()}
            reconcile.restore(config, planned, backup)
            assert json.loads((backup/'journal.json').read_text())['state'] == 'rolled-back'
            assert {p.name: p.read_bytes() for p in config.iterdir() if p.is_file()} == snapshot
            # The same reviewed bytes can be deliberately republished after a
            # confirmed restoration, without changing the owner's contribution.
            repeated = reconcile.publish(config, planned)
            assert {p.name: p.read_bytes() for p in config.iterdir() if p.is_file()} == published
            publications.append(dict(
                changed=[change['file'] for change in planned['changes']],
                restored_exactly=True,
                journal=json.loads((backup/'journal.json').read_text()),
                republished=json.loads((repeated/'journal.json').read_text())))
        else:
            assert backup is None
        return planned

    if order == 'wm-first':
        wm_apply()
    result = factory.apply(paths['root'])
    (work/(order+'-installer.json')).write_text(json.dumps(result, indent=2))
    assert result['returncode'] == 0, result
    if order == 'openace-first':
        wm_apply()
    before = parsed_options(config)
    wm_apply()
    after = parsed_options(config)
    assert before == after  # Repositioning WM's include must not change behavior.
    assert 'openace' in after and 'wm_material' in after
    assert main.read_bytes().partition(reconcile.SAVE_MARKER)[2] == tail.partition(reconcile.SAVE_MARKER)[2]
    assert main.read_text().index('[include openace.cfg]') < main.read_text().index(reconcile.BLOCK)
    assert wm_apply()['changes'] == []
    for name, data in originals.items():
        if name == 'printer.cfg':
            continue
        actual = (config/name).read_bytes()
        if name == 'moonraker.conf':
            assert actual.startswith(data)
            addition = actual[len(data):].decode()
            assert '[update_manager openace]' in addition
            assert addition.count('[') == 1
        else:
            assert actual == data, name
    for command, alias in (('M109','M99109'), ('M104','M99104'), ('M24','M9924')):
        assert after['gcode_macro '+command]['rename_existing'] == alias
    # Preserve public owner config exactly across further WM reconciliation.
    owner_config = (config/'openace.cfg').read_bytes()
    wm_apply()
    assert (config/'openace.cfg').read_bytes() == owner_config
    (work/(order+'-parsed.json')).write_text(json.dumps(after, indent=2))

    assert publications
    (work/(order+'-publication.json')).write_text(json.dumps(publications, indent=2))
