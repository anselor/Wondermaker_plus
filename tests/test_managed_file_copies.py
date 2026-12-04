"""Owner rule (2026-12-05): WM+'s own files are always replaced. A printer copy
that is not what WM+ installed is kept next to it first, and the install names
that copy. Matching copies are replaced quietly."""
import json
import os
import re
from pathlib import Path

import pytest

from test_screen_config_reconcile import printer, apply_plan, run_remote_script, ROOT  # noqa: F401
from test_factory_config_removal import legacy_bytes
import kept_copy
import reconcile_screen_config as reconcile


def managed(printer):
    return printer / reconcile.FILENAME


def copies(directory):
    return sorted(p.name for p in Path(directory).iterdir() if kept_copy.SUFFIX in p.name)


def test_copy_name_is_next_to_the_file_with_a_utc_stamp(tmp_path):
    target = tmp_path / 'wmp-screen-runtime.cfg'
    target.write_bytes(b'new')
    first = kept_copy.keep_copy(target, b'old', now=0)
    second = kept_copy.keep_copy(target, b'older', now=0)
    assert Path(first).name == 'wmp-screen-runtime.cfg.bak-19700101T000000Z'
    assert Path(second).name == 'wmp-screen-runtime.cfg.bak-19700101T000000Z-1'
    assert Path(first).read_bytes() == b'old' and Path(second).read_bytes() == b'older'
    assert kept_copy.message('wmp-screen-runtime.cfg', first) == (
        'Replaced wmp-screen-runtime.cfg; your previous copy is at %s if you want to compare.' % first)


def test_stock_to_r4_to_r5_is_quiet(printer):
    # R4 kept WM+ behaviour in the vendor files; R5 moves it to the generated file.
    for name in ('macros.cfg', 'change_macros.cfg', 'offset_calibrate.cfg'):
        (printer / name).write_bytes(legacy_bytes(name))
    planned = reconcile.plan(ROOT, printer)
    assert planned['keep_copies'] == []
    reconcile.publish(printer, planned)
    assert planned['kept_copies'] == [] and copies(printer) == []
    again = reconcile.plan(ROOT, printer)
    assert again['keep_copies'] == [] and not again['changes']


def test_published_r5_file_without_a_digest_is_replaced_quietly(printer):
    planned = reconcile.plan(ROOT, printer)
    for change in planned['changes']:
        if change['file'] == reconcile.FILENAME:
            # The published R5 generator wrote no whole-file digest line.
            change['after'] = b''.join(line for line in change['after'].splitlines(keepends=True)
                                       if not line.startswith(reconcile.FILE_DIGEST.encode()))
    apply_plan(printer, planned)
    upgrade = reconcile.plan(ROOT, printer)
    assert upgrade['keep_copies'] == []
    reconcile.publish(printer, upgrade)
    assert copies(printer) == []
    assert reconcile.generated_digest(managed(printer).read_text()) is not None


def test_unchanged_reinstall_makes_no_copy(printer):
    apply_plan(printer, reconcile.plan(ROOT, printer))
    planned = reconcile.plan(ROOT, printer)
    assert planned['keep_copies'] == [] and not planned['changes']
    assert reconcile.publish(printer, planned) is None
    assert copies(printer) == []


def edit_start_print(printer):
    text = managed(printer).read_text()
    edited = re.sub(r'(?m)^(\[gcode_macro START_PRINT\]\n(?:.*\n)*?gcode = \n)', r'\1\tRESPOND MSG="my edit"\n', text, count=1)
    assert edited != text
    managed(printer).write_text(edited)
    return edited.encode()


def test_edited_start_print_is_replaced_and_the_copy_named(printer):
    apply_plan(printer, reconcile.plan(ROOT, printer))
    generated = managed(printer).read_bytes()
    edited = edit_start_print(printer)
    result = json.loads(run_remote_script(reconcile.remote_script(ROOT, printer)))
    planned = result['plan']
    assert planned['keep_copies'] == [reconcile.FILENAME]
    published = json.loads(run_remote_script(reconcile.remote_script(ROOT, printer, planned)))
    assert published['state'] == 'published'
    [copy] = published['kept']
    assert Path(copy).parent == printer and Path(copy).name.startswith(reconcile.FILENAME + '.bak-')
    assert Path(copy).read_bytes() == edited
    assert managed(printer).read_bytes() == generated
    assert b'my edit' not in managed(printer).read_bytes()


def test_config_install_prints_the_copy_path(monkeypatch, capsys):
    from types import SimpleNamespace
    from components import config, material
    import preflight
    ctx = SimpleNamespace(user='t13dp', screen_config_plan={'changes': []}, DeployError=RuntimeError)
    monkeypatch.setattr(material, 'install', lambda *a, **k: [])
    path = '/home/t13dp/printer_data/config/wmp-screen-runtime.cfg.bak-20261205T010203Z'
    monkeypatch.setattr(preflight, 'remote', lambda ctx, script, quiet=False: json.dumps(
        {'state': 'published', 'backup': '/b', 'kept': [path]}))
    config.install(ctx)
    assert ('Replaced wmp-screen-runtime.cfg; your previous copy is at %s if you want to compare.' % path) in capsys.readouterr().out


def test_a_copy_that_cannot_be_saved_stops_before_any_write(printer, monkeypatch):
    import config_publication
    apply_plan(printer, reconcile.plan(ROOT, printer))
    edit_start_print(printer)
    before = {p.name: p.read_bytes() for p in printer.iterdir() if p.is_file()}
    planned = reconcile.plan(ROOT, printer)
    def refuse(path, data, now=None):
        raise PermissionError('read-only')
    monkeypatch.setattr(config_publication, 'keep_copy', refuse)
    with pytest.raises(PermissionError):
        reconcile.publish(printer, planned)
    assert {p.name: p.read_bytes() for p in printer.iterdir() if p.is_file()} == before
    assert not any(p.name.startswith('.wmp-config-backup-') for p in printer.iterdir())


def test_file_not_written_by_wmp_is_still_refused(printer):
    managed(printer).write_text('[gcode_macro MINE]\ngcode: RESPOND MSG="mine"\n')
    with pytest.raises(ValueError, match='was not written by WM\\+'):
        reconcile.plan(ROOT, printer)
