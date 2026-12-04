# SPDX-License-Identifier: GPL-3.0-or-later
"""Configuration publication: atomic writes, backup journals, restore and recovery."""
import glob
import hashlib
import json
import os
import stat
import tempfile
from pathlib import Path

FILENAME = 'wmp-screen-runtime.cfg'
MESH_FILE = 'wmp-plr-mesh-v1.cfg'
DESTINATIONS = {MESH_FILE, 'printer.cfg', FILENAME, 'wm_material.cfg',
                'macros.cfg', 'change_macros.cfg', 'offset_calibrate.cfg',
                'fz-wipe-nozzle.cfg', 'case_light.cfg', 'change_extruder.cfg',
                'extruder0.cfg', 'extruder1.cfg', 'extruder2.cfg', 'extruder3.cfg',
                'hub.cfg', 'load_cell.cfg', 'test_macro.cfg', 'fluidd.cfg',
                'timelapse.cfg', 'zru-s.cfg'}
DESTINATIONS.update(('crowsnest.conf','moonraker.conf'))

try:
    from kept_copy import keep_copy
except ImportError:  # shipped to the printer as a preloaded module
    keep_copy = None


class RollbackUnconfirmed(RuntimeError):
    pass


def _atomic(path, data):
    metadata = path.stat() if path.exists() else None
    fd, temporary = tempfile.mkstemp(prefix='.wmp-config-', dir=path.parent)
    try:
        with os.fdopen(fd, 'wb') as stream:
            stream.write(data)
            stream.flush()
            os.fsync(stream.fileno())
            os.fchmod(stream.fileno(), stat.S_IMODE(metadata.st_mode) if metadata else 0o644)
            if metadata:
                os.fchown(stream.fileno(), metadata.st_uid, metadata.st_gid)
        os.replace(temporary, path)
        parent = os.open(path.parent, os.O_RDONLY)
        try:
            os.fsync(parent)
        finally:
            os.close(parent)
    finally:
        if os.path.exists(temporary):
            os.unlink(temporary)


def publish(directory, planned, backup=None):
    """Publish only the reviewed two-file plan; no helper installs or restart.

    Retain a backup journal on success and failure. Never roll back over a
    concurrent edit. An ambiguous successful rename is handled by byte readback.
    """
    directory = Path(directory).absolute()
    if planned.get('legacy_conflicts'):
        raise ValueError('Unresolved legacy command dependencies: '+', '.join(planned['legacy_conflicts']))

    def current(path):
        if path.is_symlink() or os.path.commonpath((str(path.resolve()), str(directory.resolve()))) != str(directory.resolve()):
            raise ValueError('Refuse linked configuration destination: ' + str(path))
        return path.read_bytes() if path.exists() else None

    for pattern, matches in planned['include_matches'].items():
        if sorted(glob.glob(pattern)) != matches:
            raise ValueError('Configuration includes changed during installation; run the install again: ' + pattern)

    for name, digest in planned['read_hashes'].items():
        path = directory/name
        if Path(name).is_absolute() or '..' in Path(name).parts:
            raise ValueError('Unsafe configuration dependency path')
        if str(path.resolve()) != planned['read_targets'][name]:
            raise ValueError('Configuration include target changed during installation; run the install again: ' + name)
        data = path.read_bytes() if path.exists() else None
        if data is None or hashlib.sha256(data).hexdigest() != digest:
            raise ValueError('Configuration changed during installation; run the install again: ' + name)
    seen=set()
    for change in planned['changes']:
        if change['file'] not in DESTINATIONS:
            raise ValueError('Unexpected configuration destination')
        if change['file'] in seen:
            raise ValueError('Duplicate configuration destination')
        seen.add(change['file'])
        if current(directory/change['file']) != change['before']:
            raise ValueError('Configuration file changed during installation; run the install again: ' + change['file'])
    if not planned['changes']:
        return None
    # A WM+ file that is not what WM+ wrote is kept next to it before anything
    # is written. Failing to keep it stops here, with nothing changed.
    kept = []
    for change in planned['changes']:
        if change['file'] in planned.get('keep_copies', ()) and change['before'] is not None:
            kept.append(keep_copy(directory/change['file'], change['before']))
    planned['kept_copies'] = kept
    if backup is None:
        backup = Path(tempfile.mkdtemp(prefix='.wmp-config-backup-', dir=directory))
    else:
        backup = Path(backup).absolute()
        if backup.parent != directory or not backup.name.startswith('.wmp-config-backup-'):
            raise ValueError('Unsafe configuration backup destination')
        backup.mkdir(mode=0o700, exist_ok=False)
    journal = {'state': 'prepared', 'files': []}
    for change in planned['changes']:
        if change['before'] is not None:
            _atomic(backup/(change['file']+'.before'), change['before'])
        # Retain the reviewed candidate too: a restarted process must not need
        # to reconstruct an interrupted transaction from newer source files.
        if change['after'] is not None:
            _atomic(backup/(change['file']+'.after'), change['after'])
        journal['files'].append({'file': change['file'], 'before': None if change['before'] is None else hashlib.sha256(change['before']).hexdigest(),
                                 'after': None if change['after'] is None else hashlib.sha256(change['after']).hexdigest()})
    _atomic(backup/'journal.json', json.dumps(journal, indent=2).encode())
    attempted = []
    try:
        for change in planned['changes']:
            path = directory/change['file']
            if current(path) != change['before']:
                raise ValueError('Configuration destination changed during publication: ' + change['file'])
            attempted.append(change)
            if change['after'] is None:
                path.unlink()
                parent=os.open(directory,os.O_RDONLY)
                try:os.fsync(parent)
                finally:os.close(parent)
            else:
                _atomic(path, change['after'])
            if current(path) != change['after']:
                raise ValueError('Configuration publication readback failed: ' + change['file'])
        journal['state'] = 'published'
        _atomic(backup/'journal.json', json.dumps(journal, indent=2).encode())
        return backup
    except Exception as failure:
        errors = []
        for change in reversed(attempted):
            path = directory/change['file']
            try:
                data = current(path)
                if data == change['before']:
                    continue
                if data != change['after']:
                    raise ValueError('Concurrent edit; refusing rollback over ' + change['file'])
                if change['before'] is None:
                    path.unlink()
                else:
                    _atomic(path, change['before'])
            except Exception as error:
                errors.append(str(error))
        journal.update(state='rollback-unconfirmed' if errors else 'rolled-back', error=str(failure), rollback_errors=errors)
        try:
            _atomic(backup/'journal.json', json.dumps(journal, indent=2).encode())
        except Exception as journal_error:
            if errors:
                raise RollbackUnconfirmed('Configuration rollback and journal need inspection: ' + str(backup)) from journal_error
            raise
        if errors:
            raise RollbackUnconfirmed('Configuration rollback needs inspection: ' + str(backup) + ': ' + '; '.join(errors)) from failure
        raise


def recover_interrupted(directory, backup):
    """Restore an interrupted publication from its durable reviewed bytes.

    Explicit caller action only; this does not admit operations or restart the
    printer. Old journals without candidates require their original plan.
    Successful publications must use ordinary reviewed restore, not this route.
    """
    directory = Path(directory).absolute()
    backup = Path(backup).absolute()
    if (backup.parent != directory or backup.is_symlink()
            or not backup.name.startswith('.wmp-config-backup-')):
        raise ValueError('Invalid configuration backup location')
    journal_path = backup/'journal.json'
    if journal_path.is_symlink():
        raise ValueError('Linked configuration journal')
    journal = json.loads(journal_path.read_text(encoding='utf-8'))
    if journal.get('state') not in ('prepared', 'restoring', 'rollback-unconfirmed'):
        raise ValueError('Configuration transaction is not interrupted')
    entries = journal.get('files')
    if not isinstance(entries, list) or not entries or len(entries) > len(DESTINATIONS):
        raise ValueError('Invalid configuration transaction entries')
    changes = []
    names = set()
    for entry in entries:
        if not isinstance(entry, dict) or set(entry) != {'file', 'before', 'after'}:
            raise ValueError('Invalid configuration transaction entry')
        name = entry['file']
        if name not in DESTINATIONS or name in names:
            raise ValueError('Unexpected configuration destination')
        names.add(name)
        change = {'file': name}
        for stage in ('before', 'after'):
            digest = entry[stage]
            if digest is None:
                change[stage] = None
                continue
            saved = backup/(name+'.'+stage)
            if saved.is_symlink():
                raise ValueError('Linked configuration transaction evidence')
            content = saved.read_bytes()
            if hashlib.sha256(content).hexdigest() != digest:
                raise ValueError('Configuration transaction evidence differs: ' + name)
            change[stage] = content
        changes.append(change)
    # restore preflights all current destinations before the first mutation,
    # checks again at each write, and journals uncertain rollback outcomes.
    restore(directory, {'changes': changes}, backup)
    return backup


def restore(directory, planned, backup):
    """Undo a successful publication using its reviewed plan and backup.

    This does not restart services. The caller must coordinate service recovery
    with the other installed components before admitting printer operations.
    """
    directory = Path(directory).absolute()
    if not planned['changes']:
        return
    backup = Path(backup).absolute()
    if (backup.parent != directory or backup.is_symlink()
            or not backup.name.startswith('.wmp-config-backup-')):
        raise ValueError('Invalid configuration backup location')
    journal_path = backup/'journal.json'
    if journal_path.is_symlink():
        raise ValueError('Linked configuration journal')
    journal = json.loads(journal_path.read_text(encoding='utf-8'))
    expected = []
    names = set()
    for change in planned['changes']:
        name = change['file']
        if name not in DESTINATIONS or name in names:
            raise ValueError('Unexpected configuration destination')
        names.add(name)
        expected.append({'file': name,
                         'before': None if change['before'] is None else hashlib.sha256(change['before']).hexdigest(),
                         'after': None if change['after'] is None else hashlib.sha256(change['after']).hexdigest()})
        if change['before'] is not None:
            saved = backup/(name+'.before')
            if saved.is_symlink() or saved.read_bytes() != change['before']:
                raise ValueError('Configuration backup differs from reviewed plan: ' + name)
    if (journal.get('files') != expected or journal.get('state') not in
            ('prepared', 'published', 'restoring', 'rollback-unconfirmed', 'rolled-back')):
        raise ValueError('Configuration journal differs from reviewed publication')

    def current(name):
        path = directory/name
        if path.is_symlink() or path.resolve().parent != directory.resolve():
            raise ValueError('Refuse linked configuration destination: ' + name)
        return path.read_bytes() if path.exists() else None

    # Refuse an already-visible conflict before making even a partial restore.
    for change in planned['changes']:
        if current(change['file']) not in (change['before'], change['after']):
            raise RollbackUnconfirmed('Concurrent edit; refusing rollback over ' + change['file'])
    journal['state'] = 'restoring'
    _atomic(journal_path, json.dumps(journal, indent=2).encode())
    try:
        for change in reversed(planned['changes']):
            name = change['file']
            data = current(name)
            if data == change['before']:
                continue
            if data != change['after']:
                raise ValueError('Concurrent edit; refusing rollback over ' + name)
            if change['before'] is None:
                (directory/name).unlink()
                parent = os.open(directory, os.O_RDONLY)
                try:
                    os.fsync(parent)
                finally:
                    os.close(parent)
            else:
                _atomic(directory/name, change['before'])
            if current(name) != change['before']:
                raise ValueError('Configuration restoration readback failed: ' + name)
        for change in planned['changes']:
            if current(change['file']) != change['before']:
                raise ValueError('Configuration changed during restoration: ' + change['file'])
        journal['state'] = 'rolled-back'
        _atomic(journal_path, json.dumps(journal, indent=2).encode())
    except Exception as failure:
        journal.update(state='rollback-unconfirmed', error=str(failure))
        try:
            _atomic(journal_path, json.dumps(journal, indent=2).encode())
        finally:
            raise RollbackUnconfirmed('Configuration restoration needs inspection: ' + str(backup)) from failure
