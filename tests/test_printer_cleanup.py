"""Installs leave one stock baseline per component; uninstall leaves no WM+ record."""
import json
from pathlib import Path

import pytest
from test_deploy import deploy  # noqa: F401  Makes the deployment tools importable.
import printer_cleanup as cleanup

HEX = 'a' * 32
COMPONENTS = ('config', 'material', 'moonraker', 'preload', 'touchscreen', 'shaper')


def write(path, text='x'):
    path = Path(path)
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(text)
    return path


def journal(path, state):
    return write(path, json.dumps({'version': 1, 'state': state}))


@pytest.fixture
def printer(tmp_path):
    """A printer after several WM+ installs, an update and an interrupted attempt."""
    home = tmp_path / 'home/test'
    config = home / 'printer_data/config'
    extras = home / 'klipper/klippy/extras'
    wmp = home / 'wmp'
    opt = tmp_path / 'opt'
    tx = opt / 'wondermaker_plus-transactions'
    uploads = tmp_path / 'tmp'
    p = dict(home=home, config=config, extras=extras, wmp=wmp, tx=tx, opt=opt, uploads=uploads)
    # User files and the payload.
    p['user'] = [write(config / 'printer.cfg', '[include wmp-screen-runtime.cfg]\n'),
                 write(config / 'printer.cfg.bak'), write(config / 'wmp_filaments.json'),
                 write(config / 'printer.cfg.wmp-backup-20250101T000000Z'),
                 write(config / 'tmt1.ini'), write(extras / 'gcode_macro.py')]
    write(config / 'wmp-screen-runtime.cfg', '# WM+ managed\n# WM+ generated option hashes: {}\n')
    write(extras / 'wm_material.py')
    write(wmp / 'lib/libwmp_openace-compat.so')
    # Stock baselines.
    p['baselines'] = [write(extras / '.wmp-helper-ownership.json',
                            json.dumps({'version': 1, 'files': {'wm_material.py': {'owners': ['config', 'material']}}})),
                      write(wmp / '.wmp-preload-ownership.json'),
                      write(wmp / 'backups/moonraker-directory-managed/original.py'),
                      write(wmp / 'backups/moonraker-directory-managed/receipt.json'),
                      write(tx / 'factory-baseline'), write(tx / 'lock'),
                      write(home / 'wmp-shaper-backport/manifest.json')]
    # Finished attempt state and older leftovers.
    p['finished'] = [journal(config / '.wmp-config-backup-old1/journal.json', 'published').parent,
                     journal(config / '.wmp-config-backup-old2/journal.json', 'rolled-back').parent,
                     journal(config / '.wmp-defaults-1.json', 'complete'),
                     write(extras / 'wmp_recovery.py.wmp-backup-20250101T000000Z'),
                     write(extras / 'wm_material.py.wmp-upload-123'),
                     write(wmp / 'preload-stage-abc123/publication.json').parent,
                     write(wmp / 'preload-legacy-originals-x1/0').parent,
                     write(wmp / 'preload-factory-restore-x2/publication.json').parent,
                     write(wmp / '.wmp-preload-prior-dyol5dy7/libwmp_wifi-fix.so').parent,
                     write(wmp / '.wmp-preload-prior-k2m9x0'),  # the printer's copy is a file
                     write(config / 'printer.cfg.wmp-resume-feb09f9b0bb941b081dfd691a725ea66.bak'),
                     write(config / 'wmp_filament_operation.json.stale-20261128'),
                     write(wmp / 'backups/moonraker-directory-managed/retired-r1/original.py').parent,
                     journal(tx / (HEX + '.json'), 'applied'),
                     write(tx / ('b' * 32 + '.reconcile')),
                     write(uploads / ('wondermaker_plus-' + 'c' * 32) / 'device/wmp_screen.py').parent.parent]
    # Interrupted attempts stay for recover.
    p['interrupted'] = [journal(config / '.wmp-config-backup-live/journal.json', 'prepared').parent,
                        journal(config / '.wmp-defaults-2.json', 'prepared'),
                        journal(tx / ('d' * 32 + '.json'), 'prepared')]
    return p


def after(printer, action, component):
    function = cleanup.after_install if action == 'install' else cleanup.after_uninstall
    kwargs = dict(transactions=str(printer['tx']), uploads=str(printer['uploads'] / 'wondermaker_plus-*'))
    if action == 'uninstall':
        kwargs['env_file'] = str(printer['home'] / 'run/wmp-client.env')
    return function(component, printer['home'], **kwargs)


def test_install_removes_finished_state_and_keeps_baselines_users_and_interrupted(printer):
    removed = []
    for component in COMPONENTS:
        removed += after(printer, 'install', component)
    assert sorted(removed) == sorted(str(p) for p in printer['finished'])
    for path in printer['baselines'] + printer['user'] + printer['interrupted']:
        assert path.exists(), path
    assert (printer['wmp'] / 'lib/libwmp_openace-compat.so').exists()
    # A second install has nothing left to remove.
    assert not any(after(printer, 'install', component) for component in COMPONENTS)


def test_uninstall_removes_baselines_and_every_wm_record(printer):
    write(printer['home'] / 'run/wmp-client.env', '')
    # Uninstall first restores stock: every inventory row has lost its owners
    # (file_ownership.removal keeps the rows) and the payload is gone.
    write(printer['extras'] / '.wmp-helper-ownership.json', json.dumps({'version': 1, 'files': {
        'wm_material.py': {'owners': []}, 'wmp_recovery.py': {'owners': []}}}))
    for payload in (printer['extras'] / 'wm_material.py', printer['wmp'] / 'lib/libwmp_openace-compat.so',
                    printer['config'] / 'wmp-screen-runtime.cfg'):
        payload.unlink()
    for path in printer['interrupted']:
        # A successful uninstall runs only after preflight found nothing interrupted.
        (path / 'journal.json' if path.is_dir() else path).write_text(json.dumps({'version': 1, 'state': 'rolled-back'}))
    for component in COMPONENTS:
        after(printer, 'uninstall', component)
    assert not printer['wmp'].exists()
    assert not printer['tx'].exists()
    assert not (printer['home'] / 'wmp-shaper-backport').exists()
    assert not (printer['home'] / 'run/wmp-client.env').exists()
    assert not list(printer['config'].glob('.wmp-*'))
    assert not list(printer['extras'].glob('.wmp-*')) and not list(printer['extras'].glob('*.wmp-*'))
    assert not list(printer['uploads'].glob('wondermaker_plus-*'))
    for path in printer['user']:
        assert path.exists(), path


def test_helper_inventory_stays_while_another_component_owns_helpers(printer):
    after(printer, 'uninstall', 'material')
    assert (printer['extras'] / '.wmp-helper-ownership.json').exists()


def test_symlinks_are_never_followed(printer, tmp_path):
    outside = write(tmp_path / 'outside/keep.txt')
    (printer['wmp'] / 'preload-stage-link').symlink_to(outside.parent, target_is_directory=True)
    after(printer, 'install', 'preload')
    assert outside.exists()


ORPHANS = ['wmp_print_cancel.json', 'wmp_filament_operation.json', 'wmp_openace_filament_service.json',
           'wmp_toolhead_operation.json', 'wmp_extruder_service.json', 'wmp_recovery_attempt.json',
           'wmp_recovery_retirement.json', 'wmp_calibration_save.json', 'wmp_probe_save.json',
           'wmp_calibration_save.json.' + 'a' * 64 + '.ack', 'wmp_probe_save.json.' + 'b' * 64 + '.record',
           'wmp_recovery_attempt_original_' + 'c' * 64 + '.json',
           'wmp_recovery_retirement_archive_' + 'd' * 64 + '.json',
           'wmp_recovery_archive_' + 'e' * 64 + '.json',
           '.wmp-head-migration-' + 'f' * 32 + '.json', '.wmp-identification-' + '0' * 32 + '.json',
           'wmp_recovery_job.json', 'wmp_recovery_execution.json', 'wmp_recovery_envelope.json']
LIVE_STATE = ['wmp_recovery_checkpoint.json', 'wmp_recovery_job.json.tmp', 'wmp_filaments.json', 'wmp_filament_loaded.json',
              'wmp_filament_catalogue.json', 'wmp_hotend_materials.json', 'wmp_tool_maps.json',
              '.wmp-platform-stall.json', 'wmp_extruder_service.json.tmp', 'wmp_recovery_archive_short.json',
              'my_print_cancel.json']


@pytest.mark.parametrize('directory', ['printer_data/config', 'TM_T1/bin'])
def test_material_install_removes_state_files_nothing_reads(tmp_path, directory):
    home = tmp_path / 'home'
    orphans = [write(home / directory / name) for name in ORPHANS]
    live = [write(home / directory / name) for name in LIVE_STATE]
    removed = cleanup.after_install('material', home)
    assert sorted(removed) == sorted(str(path) for path in orphans)
    assert all(path.exists() for path in live)


def test_orphan_state_symlinks_are_left_alone(tmp_path):
    home = tmp_path / 'home'
    target = write(tmp_path / 'elsewhere.json')
    (home / 'printer_data/config').mkdir(parents=True)
    (home / 'printer_data/config/wmp_print_cancel.json').symlink_to(target)
    assert cleanup.after_install('material', home) == []
    assert target.exists()


def retired_helper(home, content=b'old helper', row=None, importer=None):
    """An extras directory where an earlier release installed wmp_calibration_records.py."""
    import hashlib
    extras = home / 'klipper/klippy/extras'
    extras.mkdir(parents=True, exist_ok=True)
    helper = extras / 'wmp_calibration_records.py'
    helper.write_bytes(content)
    row = row or {'original': None, 'installed': hashlib.sha256(content).hexdigest(), 'previous': None}
    (extras / '.wmp-helper-ownership.json').write_text(json.dumps(
        {'version': 1, 'files': {'wmp_calibration_records.py': row}}))
    write(extras / 'wmp_recovery.py', importer or 'from . import wmp_probe_state\n')
    return helper


def test_material_install_removes_retired_helper(tmp_path):
    home = tmp_path / 'home'
    helper = retired_helper(home)
    assert cleanup.after_install('material', home) == [str(helper)]
    assert not helper.exists()
    assert (helper.parent / '.wmp-helper-ownership.json').exists()


@pytest.mark.parametrize('case', ['edited', 'had_original', 'still_imported', 'not_owned'])
def test_retired_helper_stays_when_not_safely_ours(tmp_path, case):
    home = tmp_path / 'home'
    kwargs = {}
    if case == 'had_original':
        kwargs['row'] = {'original': '00', 'installed': 'x', 'previous': None}
    if case == 'still_imported':
        kwargs['importer'] = 'from .wmp_calibration_records import ProbeSaveRecord\n'
    helper = retired_helper(home, **kwargs)
    if case == 'edited':
        helper.write_bytes(b'operator edit')
    if case == 'not_owned':
        (helper.parent / '.wmp-helper-ownership.json').write_text(json.dumps({'version': 1, 'files': {}}))
    assert cleanup.after_install('material', home) == []
    assert helper.exists()


def test_retired_helper_is_still_accepted_in_ownership_inventory():
    from components import material
    assert 'wmp_calibration_records.py' in material.RETIRED_HELPERS
    assert 'wmp_calibration_records.py' not in material.HELPERS
    assert set(cleanup.RETIRED_HELPERS) <= material.RETIRED_HELPERS


OLD_BUILD = ['klipper/klippy/extras/wmp_filament_service.py.wmp-v1-0123abcd.backup',
             'klipper/klippy/extras/wmp_filament_service.py.wmp-v1-' + 'f' * 32 + '.backup',
             'wmp-status-reuse-backup-20261101T101010', 'wmp-status-reuse-backup-x/status.py',
             'wmp-status-trim-backup-1', 'wmp-status-trim-backup-2/a/b.json',
             'wmp-metadata-fix.abc123/metadata.py', 'wmp-metadata-fix.2/']
NOT_OURS = ['teal-backup-1/x', 'green-capture.json', 'hub-firmware.bin', 'capture-20261101.log',
            'openace-backup/x', 'wmp-status-reuse-backup-openace/x', 'wmp-metadata-fix.openace/x',
            'wmp-metadata-fix.json', 'wmp-status-backup-1',
            'klipper/klippy/extras/wmp_filament_service.py.wmp-v1-XYZ.backup',
            'klipper/klippy/extras/wmp_filament_service.py.wmp-v2-0123.backup',
            'klipper/klippy/extras/openace.py.wmp-v1-0123.backup',
            'klipper/klippy/extras/wmp_filament_service.py']


def top(home, relative):
    """The path a cleanup reports: the first component under home, or the extras file."""
    parts = Path(relative).parts
    return str(home / relative.rstrip('/')) if parts[0] == 'klipper' else str(home / parts[0])


@pytest.mark.parametrize('component', COMPONENTS)
def test_install_removes_old_build_backups_only(tmp_path, component):
    home = tmp_path / 'home'
    for relative in OLD_BUILD + NOT_OURS:
        (home / relative).mkdir(parents=True, exist_ok=True) if relative.endswith('/') else write(home / relative)
    removed = cleanup.after_install(component, home)
    expected = sorted({top(home, relative) for relative in OLD_BUILD})
    assert sorted(path for path in removed if path in expected) == expected
    for relative in OLD_BUILD:
        assert not Path(top(home, relative)).exists(), relative
    for relative in NOT_OURS:
        assert (home / relative).exists(), relative


def test_old_build_backup_symlinks_are_left_alone(tmp_path):
    home = tmp_path / 'home'
    target = write(tmp_path / 'elsewhere/keep.txt')
    home.mkdir()
    (home / 'wmp-status-trim-backup-link').symlink_to(target)
    (home / 'wmp-metadata-fix.link').symlink_to(target.parent, target_is_directory=True)
    assert cleanup.after_install('material', home) == []
    assert target.exists()


def test_shaper_install_keeps_only_the_manifest_and_its_stock_copies(tmp_path):
    home = tmp_path / 'home'
    state = home / 'wmp-shaper-backport'
    manifest = write(state / 'manifest.json', json.dumps({'files': {
        'mathutil.py': {'backup': 'mathutil.py.1111', 'sha256': 'a'},
        'chelper/kin_shaper.c': {'backup': 'chelper__kin_shaper.c.2222', 'sha256': 'b'}}}))
    keep = [manifest, write(state / 'mathutil.py.1111'), write(state / 'chelper__kin_shaper.c.2222')]
    gone = [write(state / 'mathutil.py.0000'),  # stock copy from before a firmware update
            write(state / 'build.sh'), write(state / 'kin_shaper.c.backport'),
            write(state / 'build/chelper/c_helper.so').parent.parent]
    removed = cleanup.after_install('shaper', home)
    assert sorted(removed) == sorted(str(path) for path in gone)
    assert all(path.exists() for path in keep)


@pytest.mark.parametrize('manifest', [None, 'not json', '{"files": []}', '{"files": {"a": {"backup": "../x"}}}'])
def test_shaper_cleanup_needs_a_readable_manifest(tmp_path, manifest):
    home = tmp_path / 'home'
    state = home / 'wmp-shaper-backport'
    if manifest is not None:
        write(state / 'manifest.json', manifest)
    build = write(state / 'build.sh')
    assert cleanup.after_install('shaper', home) == []
    assert build.exists()


def test_uninstall_removes_wmp_runtime_records_but_keeps_filament_data(tmp_path):
    home = tmp_path / 'home'
    config, runtime = home / 'printer_data/config', home / 'TM_T1/bin'
    records = [write(config / 'wmp_recovery_checkpoint.json'), write(runtime / 'wmp_recovery_checkpoint.json'),
               write(config / '.wmp-platform-stall.json')]
    markers = [write(runtime / 'plr_dataA.ini.wmp-coordinates'), write(runtime / 'plr_dataB.ini.wmp-coordinates')]
    data = [write(config / name) for name in ('wmp_filaments.json', 'wmp_filament_catalogue.json',
                                              'wmp_filament_loaded.json', 'wmp_hotend_materials.json',
                                              'wmp_tool_maps.json')]
    stock = [write(runtime / 'plr_dataA.ini'), write(runtime / 'plr_dataB.ini')]
    removed = cleanup.after_uninstall('material', home, env_file=str(tmp_path / 'env'))
    assert set(map(str, records)) <= set(removed)
    removed = cleanup.after_uninstall('preload', home, env_file=str(tmp_path / 'env'))
    assert set(map(str, markers)) <= set(removed)
    assert not any(path.exists() for path in records + markers)
    assert all(path.exists() for path in data + stock)


@pytest.mark.parametrize('name', ['wmp_openace_unit_removal_service.py', 'wmp_openace_feed_position.py'])
def test_material_install_removes_retired_openace_era_helpers_by_exact_name(tmp_path, name):
    import hashlib
    home = tmp_path / 'home'
    extras = home / 'klipper/klippy/extras'
    helper = write(extras / name, 'old WM+ helper')
    neighbour = write(extras / (name[:-3] + '_extra.py'), 'not a retired helper')
    (extras / '.wmp-helper-ownership.json').write_text(json.dumps({'version': 1, 'files': {
        name: {'original': None, 'installed': hashlib.sha256(b'old WM+ helper').hexdigest(), 'previous': None},
        neighbour.name: {'original': None, 'installed': hashlib.sha256(b'not a retired helper').hexdigest(),
                         'previous': None}}}))
    assert cleanup.after_install('material', home) == [str(helper)]
    assert neighbour.exists()


def test_retired_helper_recorded_as_preexisting_wmp_copy_is_removed_with_its_row(tmp_path):
    """The DC-9 printer: an earlier hand deploy put the helper there before the
    inventory existed, so the inventory recorded those WM+ bytes as the original."""
    import hashlib
    home = tmp_path / 'home'
    content = b'old helper'
    digest = hashlib.sha256(content).hexdigest()
    row = {'original': content.hex(), 'original_hash': digest, 'installed': digest, 'previous': digest,
           'metadata': {'gid': 111, 'mode': 420, 'uid': 1001}, 'owners': ['config', 'material'],
           'provenance': 'preexisting'}
    helper = retired_helper(home, content, row=row)
    inventory = helper.parent / '.wmp-helper-ownership.json'
    value = json.loads(inventory.read_text())
    value['files']['wm_material.py'] = {'original': None, 'installed': 'a' * 64, 'owners': ['material']}
    inventory.write_text(json.dumps(value))
    assert cleanup.after_install('material', home) == [str(helper)]
    assert not helper.exists()
    assert set(json.loads(inventory.read_text())['files']) == {'wm_material.py'}


def test_retired_helper_with_a_different_original_stays(tmp_path):
    import hashlib
    home = tmp_path / 'home'
    digest = hashlib.sha256(b'old helper').hexdigest()
    row = {'original': b'vendor bytes'.hex(), 'original_hash': hashlib.sha256(b'vendor bytes').hexdigest(),
           'installed': digest, 'previous': None}
    helper = retired_helper(home, row=row)
    assert cleanup.after_install('material', home) == []
    assert helper.exists()


def test_kept_copies_survive_cleanup_and_are_listed_after_uninstall(tmp_path):
    """Copies an install kept beside replaced WM+ files are the user's."""
    import printer_cleanup as cleanup
    home = tmp_path / 'home'
    config = home / 'printer_data/config'
    extras = home / 'klipper/klippy/extras'
    for directory in (config, extras):
        directory.mkdir(parents=True)
    copies = [config / 'wmp-screen-runtime.cfg.bak-20261205T010203Z',
              extras / 'wmp_xy_homing.py.bak-20261205T010203Z',
              extras / 'wmp_xy_homing.py.bak-20261205T010203Z-1']
    for path in copies:
        path.write_text('user copy')
    for component in ('config', 'material'):
        cleanup.after_install(component, home, transactions=tmp_path / 'tx', uploads=str(tmp_path / 'up-*'))
        cleanup.after_uninstall(component, home, transactions=tmp_path / 'tx', uploads=str(tmp_path / 'up-*'))
    assert all(path.read_text() == 'user copy' for path in copies)
    assert cleanup.kept_copies('config', home) == sorted(map(str, copies[:1])) + sorted(map(str, copies[1:]))
    assert cleanup.kept_copies('material', home) == sorted(map(str, copies[1:]))
    assert not cleanup.KEPT_COPY.fullmatch('wmp_xy_homing.py.wmp-backup-123')
