# SPDX-License-Identifier: GPL-3.0-or-later
"""Reactor-owned metadata invalidation, outside subscription reads.

Watch containing directories so atomic replacement and timestamp-preserving
writes invalidate the same configured files. Overflow invalidates everything.
The stat fallback is for hosts without inotify/reactor descriptors; command
admission always reads storage independently of either observation mechanism.
"""
import ctypes
import errno
import os
import struct


class ScreenFiles:
    MASK = 0x00000002 | 0x00000004 | 0x00000008 | 0x00000080 | 0x00000100 | 0x00000200

    def __init__(self, reactor, paths, changed):
        self.reactor, self.changed = reactor, changed
        self.paths = {os.path.abspath(path): frozenset(sections) for path, sections in paths.items()}
        self.fd, self.handle, self.watches = -1, None, {}
        self._stats = self._signatures()
        try:
            libc = ctypes.CDLL(None, use_errno=True)
            init, watch = libc.inotify_init1, libc.inotify_add_watch
            init.argtypes, init.restype = [ctypes.c_int], ctypes.c_int
            watch.argtypes, watch.restype = [ctypes.c_int, ctypes.c_char_p, ctypes.c_uint32], ctypes.c_int
            self.fd = init(os.O_NONBLOCK | os.O_CLOEXEC)
            if self.fd < 0:
                raise OSError(ctypes.get_errno(), 'inotify_init1')
            for directory in {os.path.dirname(path) for path in self.paths}:
                wd = watch(self.fd, os.fsencode(directory), self.MASK)
                if wd < 0:
                    raise OSError(ctypes.get_errno(), 'inotify_add_watch')
                self.watches[wd] = directory
            self.handle = reactor.register_fd(self.fd, self._readable)
        except (AttributeError, OSError):
            self.close()

    def _signatures(self):
        result = {}
        for path in self.paths:
            try:
                st = os.stat(path)
                result[path] = (st.st_dev, st.st_ino, st.st_size, st.st_mtime_ns, st.st_ctime_ns)
            except OSError:
                result[path] = None
        return result

    def _readable(self, eventtime):
        changed = set()
        # Bounded work per reactor dispatch. Remaining input wakes the fd again.
        try:
            payload = os.read(self.fd, 16384)
        except OSError as error:
            if error.errno in (errno.EAGAIN, errno.EWOULDBLOCK):
                return
            changed.update(section for sections in self.paths.values() for section in sections)
            self.close()
            payload = b''
        at = 0
        while at + 16 <= len(payload):
            wd, mask, cookie, size = struct.unpack_from('iIII', payload, at)
            name = os.fsdecode(payload[at+16:at+16+size].split(b'\0', 1)[0])
            at += 16 + size
            if mask & (0x00004000 | 0x00008000):  # queue overflow / watch lost
                changed.update(section for sections in self.paths.values() for section in sections)
                if mask & 0x00008000:
                    self.close()
            directory = self.watches.get(wd)
            if directory is not None:
                changed.update(self.paths.get(os.path.join(directory, name), ()))
        for section in changed:
            self.changed(section)

    def poll_fallback(self):
        if self.fd >= 0:
            return
        current = self._signatures()
        sections = set()
        for path, value in current.items():
            if value != self._stats.get(path):
                sections.update(self.paths[path])
        self._stats = current
        for section in sections:
            self.changed(section)

    def close(self):
        if self.handle is not None:
            self.reactor.unregister_fd(self.handle)
            self.handle = None
        if self.fd >= 0:
            os.close(self.fd)
            self.fd = -1
        self.watches.clear()
