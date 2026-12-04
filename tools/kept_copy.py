"""Keep the printer's copy of a WM+-owned file that differs from what WM+ installed.

Owner rule (2026-12-05): an install always writes WM+'s own files. When the
printer's copy is not what WM+ last installed there, it is first saved next to
the file as <name>.bak-<UTC timestamp>, and the install names that path. A
copy that cannot be saved stops the install before anything is written.
These copies are the user's: no cleanup or uninstall removes them.
"""
import os
import stat
import time
from pathlib import Path

SUFFIX = '.bak-'


def copy_path(path, now=None, directory=None):
    name = Path(path).name if directory is not None else str(path)
    prefix = str(Path(directory) / name) if directory is not None else name
    return prefix + SUFFIX + time.strftime('%Y%m%dT%H%M%SZ', time.gmtime(now))


def keep_copy(path, data, now=None, directory=None):
    """Write data as a new file next to path (or in directory); never replace one."""
    path = Path(path)
    if directory is not None:
        Path(directory).mkdir(mode=0o755, parents=True, exist_ok=True)
    base = copy_path(path, now, directory)
    for index in range(100):
        candidate = Path(base if index == 0 else '%s-%d' % (base, index))
        try:
            fd = os.open(str(candidate), os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600)
        except FileExistsError:
            continue
        break
    else:
        raise ValueError('Could not save a copy of %s: too many copies with the same time' % path)
    try:
        with os.fdopen(fd, 'wb') as stream:
            stream.write(data)
            stream.flush()
            os.fsync(stream.fileno())
        if path.exists():
            info = path.stat()
            os.chmod(str(candidate), stat.S_IMODE(info.st_mode))
            if hasattr(os, 'chown'):
                try:
                    os.chown(str(candidate), info.st_uid, info.st_gid)
                except PermissionError:
                    pass
        if candidate.read_bytes() != data:
            raise ValueError('Could not save a copy of %s: the copy reads back differently' % path)
    except Exception:
        if candidate.exists():
            candidate.unlink()
        raise
    return str(candidate)


def keep_copy_sftp(sftp, path, data, now=None):
    """The same over SFTP, for files the installer writes without a remote helper."""
    base = copy_path(path, now)
    for index in range(100):
        candidate = base if index == 0 else '%s-%d' % (base, index)
        try:
            sftp.stat(candidate)
            continue
        except IOError:
            break
    else:
        raise ValueError('Could not save a copy of %s: too many copies with the same time' % path)
    with sftp.open(candidate, 'wb') as stream:
        stream.write(data)
    try:
        info = sftp.stat(path)
        sftp.chmod(candidate, info.st_mode & 0o777)
    except (IOError, AttributeError):
        pass
    with sftp.open(candidate, 'rb') as stream:
        if stream.read() != data:
            raise ValueError('Could not save a copy of %s: the copy reads back differently' % path)
    return candidate


def message(name, copy):
    return 'Replaced %s; your previous copy is at %s if you want to compare.' % (name, copy)


def removal_message(name, copy):
    return 'Removed WM+ from %s; your previous copy is at %s if you want to compare.' % (name, copy)
