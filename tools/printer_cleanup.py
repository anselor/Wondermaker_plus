"""Remove WM+ backups, journals and staging directories from the printer.

Runs on the printer (sent over SSH by the components); stdlib only.

WM+ keeps exactly one durable stock baseline per component, captured on the
first install and never replaced by an update:

    ~/klipper/klippy/extras/.wmp-helper-ownership.json   helper originals
    ~/wmp/.wmp-preload-ownership.json                     screen service originals
    ~/wmp/backups/moonraker-<patch>-managed/              Moonraker original.py and receipt
    /opt/wondermaker_plus-transactions/factory-baseline   screen bridge originals
    ~/wmp-shaper-backport/manifest.json + stock copies    stock input shaper files

Everything else an install writes besides the WM+ payload exists only for the
current attempt. after_install() deletes it (including the shaper build files),
plus leftovers that earlier WM+ releases left behind. after_uninstall() deletes
the baseline of each removed component once that component is back to stock,
and WM+ runtime records that mean nothing without it. Neither touches user
files, filament data kept for a reinstall, or backups of user files made by
older releases (printer_data/config/*.wmp-backup-*).
"""
import hashlib
import json
from pathlib import Path
import re
import shutil

HEX32 = re.compile(r'[0-9a-f]{32}')
CONFIG_BACKUPS = '.wmp-config-backup-*'
DEFAULTS_JOURNALS = '.wmp-defaults-*.json'
PRELOAD_DIRS = ('preload-stage-*', 'preload-legacy-originals-*', 'preload-factory-restore-*')
PRELOAD_PRIOR = '.wmp-preload-prior-*'  # a file or a directory
# Copies made by hand during earlier development deploys, not by any installer.
HAND_COPIES = {'config': re.compile(r'.+\.wmp-resume-[0-9a-f]{32}\.bak'),
               'material': re.compile(r'wmp_[a-z_]+\.json\.stale-[0-9]{8}')}
MOONRAKER_DIRS = 'backups/moonraker-*-managed'
HELPER_LEFTOVERS = ('*.wmp-backup-*', '*.wmp-upload-*')
TRANSACTIONS = '/opt/wondermaker_plus-transactions'
BRIDGE_UPLOADS = '/tmp/wondermaker_plus-*'

def _write_json(path, value):
    """Replace a JSON file atomically, keeping its mode and owner."""
    import os
    import tempfile
    path = Path(path)
    info = path.stat()
    fd, temporary = tempfile.mkstemp(prefix='.wmp-cleanup-', dir=str(path.parent))
    try:
        with os.fdopen(fd, 'w', encoding='utf-8') as stream:
            stream.write(json.dumps(value, sort_keys=True, indent=2) + '\n')  # file_ownership.encode
            stream.flush()
            os.fsync(stream.fileno())
        os.chmod(temporary, info.st_mode & 0o7777)
        try:
            os.chown(temporary, info.st_uid, info.st_gid)
        except PermissionError:
            pass
        os.replace(temporary, path)
    finally:
        if os.path.exists(temporary):
            os.unlink(temporary)


def _remove(path, removed):
    path = Path(path)
    if path.is_symlink() or path.is_file():
        path.unlink()
    elif path.is_dir():
        shutil.rmtree(path)
    else:
        return
    removed.append(str(path))


def _state(path):
    try:
        value = json.loads(Path(path).read_text(encoding='utf-8'))
        return value.get('state') if isinstance(value, dict) else None
    except (OSError, ValueError):
        return None


def _directories(base, pattern):
    return sorted(p for p in Path(base).glob(pattern) if p.is_dir() and not p.is_symlink())


def _config_backups(home, removed, everything):
    directory = Path(home) / 'printer_data/config'
    for backup in _directories(directory, CONFIG_BACKUPS):
        if everything or _state(backup / 'journal.json') in (None, 'published', 'rolled-back'):
            _remove(backup, removed)


def _defaults_journals(home, removed):
    for journal in sorted((Path(home) / 'printer_data/config').glob(DEFAULTS_JOURNALS)):
        if not journal.is_symlink() and _state(journal) in ('complete', 'rolled-back'):
            _remove(journal, removed)


# State files that klipper_extras no longer reads or writes (Klipper gate
# removal, r5/rebuild 67485d6; job, execution and envelope records, r5/p6). Removed from the config directory and the
# power-loss runtime directory by the material install.
ORPHAN_STATE = re.compile(
    r'wmp_(?:print_cancel|filament_operation|openace_filament_service|toolhead_operation'
    r'|extruder_service|recovery_attempt|recovery_retirement)\.json'
    r'|wmp_recovery_(?:job|execution|envelope)\.json'
    r'|wmp_(?:calibration|probe)_save\.json(?:\.[0-9a-f]{64}\.(?:ack|record))?'
    r'|wmp_recovery_(?:attempt_original|retirement_archive|archive)_[0-9a-f]{64}\.json'
    r'|\.wmp-(?:head-migration|identification)-[0-9a-f]{32}\.json')
ORPHAN_STATE_DIRECTORIES = ('printer_data/config', 'TM_T1/bin')


def _orphan_state(home, removed):
    for relative in ORPHAN_STATE_DIRECTORIES:
        directory = Path(home) / relative
        if directory.is_symlink() or not directory.is_dir():
            continue
        for path in sorted(directory.iterdir()):
            if ORPHAN_STATE.fullmatch(path.name) and path.is_file() and not path.is_symlink():
                _remove(path, removed)


# Helper modules that earlier releases installed and the current payload does
# not. Each is deleted only while it still holds the bytes WM+ installed, had no
# original before WM+ (or the recorded original is those same WM+ bytes), and no
# other module in extras names it (a rolled-back backend may still import it).
# Exact file names only (these are WM+ files, proven by the inventory).
RETIRED_HELPERS = ('wmp_calibration_records.py', 'wmp_openace_unit_removal_service.py',
                   'wmp_openace_feed_position.py')


def _retired_helpers(home, removed):
    extras = Path(home) / 'klipper/klippy/extras'
    try:
        owned = json.loads((extras / '.wmp-helper-ownership.json').read_text(encoding='utf-8'))['files']
    except (OSError, ValueError, KeyError, TypeError):
        return
    if not isinstance(owned, dict):
        return
    dropped = []
    for name in RETIRED_HELPERS:
        path, row = extras / name, owned.get(name)
        if not isinstance(row, dict) or path.is_symlink() or not path.is_file():
            continue
        current = hashlib.sha256(path.read_bytes()).hexdigest()
        if current not in (row.get('installed'), row.get('previous')):
            continue
        # A recorded original is accepted only when it is these same bytes: a
        # WM+ copy placed before the inventory existed ("preexisting").
        if row.get('original') is not None and row.get('original_hash') != current:
            continue
        stem = name[:-len('.py')]
        if any(stem in other.read_text(encoding='utf-8', errors='replace')
               for other in sorted(extras.glob('*.py')) if other.name != name and other.is_file()):
            continue
        _remove(path, removed)
        if row.get('original') is not None:
            dropped.append(name)  # otherwise uninstall would restore the file
    if dropped:
        value = json.loads((extras / '.wmp-helper-ownership.json').read_text(encoding='utf-8'))
        for name in dropped:
            value['files'].pop(name, None)
        _write_json(extras / '.wmp-helper-ownership.json', value)


# Backups that earlier WM+ builds left in the home directory and in extras.
# Names containing "openace" belong to openACE and are never matched.
OLD_BUILD_HOME = ('wmp-status-reuse-backup-*', 'wmp-status-trim-backup-*')  # file or directory
OLD_BUILD_HOME_DIRS = 'wmp-metadata-fix.*'
OLD_BUILD_EXTRAS = re.compile(r'wmp_filament_service\.py\.wmp-v1-[0-9a-f]+\.backup')


def _old_build_leftovers(home, removed):
    home = Path(home)
    for pattern in OLD_BUILD_HOME:
        for path in sorted(home.glob(pattern)):
            if not path.is_symlink() and 'openace' not in path.name:
                _remove(path, removed)
    for path in _directories(home, OLD_BUILD_HOME_DIRS):
        if 'openace' not in path.name:
            _remove(path, removed)
    extras = home / 'klipper/klippy/extras'
    if extras.is_dir() and not extras.is_symlink():
        for path in sorted(extras.iterdir()):
            if OLD_BUILD_EXTRAS.fullmatch(path.name) and path.is_file() and not path.is_symlink():
                _remove(path, removed)


SHAPER_STATE = 'wmp-shaper-backport'


def _shaper_staging(home, removed):
    """Keep only manifest.json and the stock copies it names (build files and
    stock copies from before a firmware update go)."""
    state = Path(home) / SHAPER_STATE
    if state.is_symlink() or not state.is_dir():
        return
    try:
        files = json.loads((state / 'manifest.json').read_text(encoding='utf-8'))['files']
        keep = {'manifest.json'} | {row['backup'] for row in files.values()}
    except (OSError, ValueError, KeyError, TypeError, AttributeError):
        return
    if any(not isinstance(name, str) or '/' in name or name.startswith('.') for name in keep):
        return
    for path in sorted(state.iterdir()):
        if path.name not in keep and not path.is_symlink():
            _remove(path, removed)


# WM+ records that mean nothing once its component is gone. Filament data
# (wmp_filaments.json and the like) is kept for a reinstall.
UNINSTALL_RECORDS = {
    'material': ('printer_data/config/wmp_recovery_checkpoint.json', 'TM_T1/bin/wmp_recovery_checkpoint.json',
                 'printer_data/config/.wmp-platform-stall.json'),
    'preload': ('TM_T1/bin/plr_dataA.ini.wmp-coordinates', 'TM_T1/bin/plr_dataB.ini.wmp-coordinates'),
}


def _hand_copies(home, component, removed):
    for path in sorted((Path(home) / 'printer_data/config').iterdir()):
        if HAND_COPIES[component].fullmatch(path.name) and path.is_file() and not path.is_symlink():
            _remove(path, removed)


def _helper_leftovers(home, removed):
    extras = Path(home) / 'klipper/klippy/extras'
    for pattern in HELPER_LEFTOVERS:
        for path in sorted(extras.glob(pattern)):
            if path.name.startswith(('wm_material', 'wmp_')) and not path.is_symlink() and path.is_file():
                _remove(path, removed)


def _transactions(directory, removed):
    directory = Path(directory)
    if directory.is_symlink() or not directory.is_dir():
        return
    for path in sorted(directory.iterdir()):
        stem, _, suffix = path.name.partition('.')
        if not HEX32.fullmatch(stem) or path.is_symlink() or not path.is_file():
            continue
        if suffix == 'json' and _state(path) in ('applied', 'restored'):
            _remove(path, removed)
        elif suffix in ('reconcile', 'retired'):
            _remove(path, removed)


def _bridge_uploads(pattern, removed):
    base = Path(pattern).parent
    for path in _directories(base, Path(pattern).name):
        if HEX32.fullmatch(path.name.rpartition('-')[2]):
            _remove(path, removed)


def after_install(component, home, *, transactions=TRANSACTIONS, uploads=BRIDGE_UPLOADS):
    """Delete this component's finished attempt state and older WM+ leftovers."""
    home = Path(home)
    removed = []
    _old_build_leftovers(home, removed)
    if component in HAND_COPIES and (home / 'printer_data/config').is_dir():
        _hand_copies(home, component, removed)
    if component == 'config':
        _config_backups(home, removed, everything=False)
    elif component == 'material':
        _helper_leftovers(home, removed)
        _retired_helpers(home, removed)
        _orphan_state(home, removed)
    elif component == 'preload':
        for pattern in PRELOAD_DIRS:
            for path in _directories(home / 'wmp', pattern):
                _remove(path, removed)
        for path in sorted((home / 'wmp').glob(PRELOAD_PRIOR)):
            if not path.is_symlink():
                _remove(path, removed)
        _defaults_journals(home, removed)
    elif component == 'moonraker':
        for managed in _directories(home / 'wmp', MOONRAKER_DIRS):
            for path in _directories(managed, 'retired-*'):
                _remove(path, removed)
    elif component == 'touchscreen':
        _transactions(transactions, removed)
        _bridge_uploads(uploads, removed)
    elif component == 'shaper':
        _shaper_staging(home, removed)
    return removed


def _remove_if_empty(path, removed):
    """Remove a directory tree that holds only empty directories."""
    path = Path(path)
    if not path.is_dir() or path.is_symlink():
        return
    for child in list(path.iterdir()):
        _remove_if_empty(child, removed)
    if not any(path.iterdir()):
        path.rmdir()
        removed.append(str(path))


def _helper_inventory(home, removed):
    inventory = Path(home) / 'klipper/klippy/extras/.wmp-helper-ownership.json'
    try:
        value = json.loads(inventory.read_text(encoding='utf-8'))
    except (OSError, ValueError):
        return
    # Removal keeps each row and only empties its owners; a row nobody owns
    # any more has been restored to its original.
    files = value.get('files') if isinstance(value, dict) else None
    if isinstance(files, dict) and all(isinstance(row, dict) and not row.get('owners')
                                       for row in files.values()):
        _remove(inventory, removed)


def after_uninstall(component, home, *, transactions=TRANSACTIONS, uploads=BRIDGE_UPLOADS,
                    env_file='/run/wmp-client.env'):
    """Delete the component's stock baseline and every remaining WM+ record."""
    home = Path(home)
    removed = after_install(component, home, transactions=transactions, uploads=uploads)
    for relative in UNINSTALL_RECORDS.get(component, ()):
        path = home / relative
        if path.is_file() and not path.is_symlink():
            _remove(path, removed)
    if component in ('config', 'material'):
        _helper_inventory(home, removed)
    if component == 'material':
        # Material removal publishes a config change with its own attempt backup.
        _config_backups(home, removed, everything=False)
    if component == 'config':
        _config_backups(home, removed, everything=True)
    elif component == 'preload':
        _remove(home / 'wmp/.wmp-preload-ownership.json', removed)
        _remove(env_file, removed)
        config = home / 'printer_data/config'
        if not any(_state(j) == 'prepared' for j in config.glob(DEFAULTS_JOURNALS)):
            _remove(config / '.wmp-defaults.lock', removed)
        _remove_if_empty(home / 'wmp/lib', removed)
    elif component == 'moonraker':
        for managed in _directories(home / 'wmp', MOONRAKER_DIRS):
            _remove(managed, removed)
        _remove_if_empty(home / 'wmp/backups', removed)
    elif component == 'touchscreen':
        _remove(transactions, removed)
        _remove_if_empty(Path(transactions).parent / 'wondermaker_plus', removed)
    elif component == 'shaper':
        _remove(home / 'wmp-shaper-backport', removed)
    _remove_if_empty(home / 'wmp', removed)
    return removed


# Copies an install kept beside a WM+ file it replaced (tools/kept_copy.py).
# They are the user's: never removed, only listed after an uninstall.
KEPT_COPY = re.compile(r'.+\.bak-[0-9]{8}T[0-9]{6}Z(-[0-9]+)?$')
KEPT_COPY_DIRECTORIES = {
    'config': ('printer_data/config', 'klipper/klippy/extras'),
    'material': ('klipper/klippy/extras',),
    'preload': ('wmp', 'wmp/lib', '.', '/etc/systemd/system/makerbase-client.service.d',
                '/etc/systemd/system/klipper.service.d'),
    'touchscreen': ('/opt/wondermaker_plus', '/opt/wondermaker_plus/www', '/etc/systemd/system'),
}


def kept_copies(component, home):
    found = []
    for relative in KEPT_COPY_DIRECTORIES.get(component, ()):
        directory = Path(relative) if relative.startswith('/') else Path(home) / relative
        if directory.is_dir() and not directory.is_symlink():
            found.extend(str(path) for path in sorted(directory.iterdir())
                         if path.is_file() and KEPT_COPY.fullmatch(path.name))
    return found


def run(ctx, component, action):
    """Installer side: run after_install/after_uninstall for one component on the printer."""
    import preflight
    if action not in ('install', 'uninstall'):
        raise ValueError('Unknown cleanup action')
    if not ctx.user:
        ctx.ssh()
    code = Path(__file__).read_text(encoding='utf-8') + (
        '\nprint(json.dumps([after_%s(%r, %r), kept_copies(%r, %r) if %r == "uninstall" else []]))\n'
        % (action, component, '/home/' + ctx.user, component, '/home/' + ctx.user, action))
    removed, kept = json.loads(preflight.remote(ctx, code, sudo=True, quiet=True))
    for path in removed:
        print('Removed ' + path)
    if kept:
        print('Kept your earlier copies of replaced WM+ files: ' + ', '.join(kept))
    return removed
