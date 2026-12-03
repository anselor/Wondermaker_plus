# SPDX-License-Identifier: GPL-3.0-or-later
import os
from types import SimpleNamespace
from wmp_screen_files import ScreenFiles


def test_atomic_and_timestamp_preserving_edits_invalidate_metadata(tmp_path):
    path = tmp_path/'filaments.json';path.write_text('old')
    changed = []
    reactor = SimpleNamespace(register_fd=lambda fd, callback: fd, unregister_fd=lambda handle: None)
    watch = ScreenFiles(reactor, {str(path): ('filaments',)}, changed.append)
    try:
        assert watch.fd >= 0
        previous = path.stat()
        path.write_text('new')
        os.utime(path, ns=(previous.st_atime_ns, previous.st_mtime_ns))
        watch._readable(1)
        assert changed == ['filaments']
        changed.clear()
        other = tmp_path/'replacement';other.write_text('next')
        os.replace(other, path)
        watch._readable(2)
        assert changed == ['filaments']
        changed.clear()
        (tmp_path/'unrelated').write_text('ignored')
        watch._readable(3)
        assert changed == []
    finally:
        watch.close()


def test_stat_fallback_never_loses_atomic_replacement(tmp_path):
    path = tmp_path/'nozzles.json';path.write_text('one')
    changed=[]
    watch=ScreenFiles(SimpleNamespace(), {str(path): ('core', 'nozzles')}, changed.append)
    assert watch.fd == -1
    watch.poll_fallback();assert changed == []
    new=tmp_path/'new';new.write_text('two');os.replace(new,path)
    watch.poll_fallback();assert set(changed) == {'core', 'nozzles'}
