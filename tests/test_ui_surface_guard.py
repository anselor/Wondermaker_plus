"""Views open on a surface from native/ui/surface.hpp.

Rule: a view covers the whole screen only when it is an alert the user must
not be able to ignore (power-loss Continue at boot, the dock-fault rehome
prompt, the bed-lowering fault and Raise bed prompts, the pause prompt).
Every other view covers only the current tab's content pane.

The views that pick their own surface are opened in the fake LVGL by
surface_rule_table_test() (tests/unified_ui/native_lifecycle_surface.hpp).
This guard checks the surfaces that callers pick, and that no file outside
native/ui/ hand-places a parent with literal screen geometry.
"""
from pathlib import Path
import re

import pytest

NATIVE = Path(__file__).resolve().parents[1]/'client-preload/unified-ui/native'

# Literal display size, or the stock pane / print card offsets typed by hand.
SCREEN_SIZE = re.compile(r'\b800\s*,\s*480\b|\b(?:800|480)\s*-\s*\w|\b(?:w|width)\s*-\s*(?:100|104|105|210)\b|\b(?:h|height)\s*-\s*(?:65|120|122)\b')
PANE_OFFSET = re.compile(r'\b(?:90\s*,\s*(?:55|110)|116\s*,\s*172)\b')
# A view built straight on the screen or a display layer, not on a surface.
RAW_LAYER = re.compile(r'\.(?:show|create)\(\s*(?:layer|top|screen)\s*[,)]')

# Address tables, not views.
PROFILE = {'profile1113.hpp', 'profile1113.json', 'make_profile.py'}

# Caller-picked surfaces: file -> (fragment, expected count).
CALLERS = {
    'runtime_home.hpp': [
        ('home_status_.show(surface::tab_pane(', 2),        # homing progress
        ('home_status_.show(surface::full_screen(', 4),     # bed-lowering fault, clearance, Raise bed
        ('dock_rehome_notice_.show(surface::full_screen(', 2),  # dock-fault rehome prompt
    ],
    'runtime_calibration.hpp': [('bed_level_panel_.create(surface::tab_pane(', 1)],
    'runtime_gui_step.hpp': [
        ('nozzle_editor_.show(surface::tab_pane(', 1),
        ('maintenance_notice_.show(surface::tab_pane(', 1),
        ('factory_reset_notice_.show(surface::tab_pane(', 2),
    ],
    'runtime_filament.hpp': [('solid_colour_.show(surface::tab_pane(', 1)],
    'runtime_preload.hpp': [('preload_.render(on_page?surface::tab_pane(stock_filament_.content())', 1)],  # preload progress
    'stock_pause_prompt.hpp': [('dialog_.show(surface::full_screen(', 1)],
    'openace_activity.hpp': [('full_.open(surface::tab_pane(', 1), ('surface::print_card(', 1)],
    'wmp_openace_print_notice.hpp': [('form_.open(surface::print_card(', 1)],
    'stock_print_preparation.hpp': [('surface::tab_pane(screen)', 2)],
    'stock_resume_progress.hpp': [('surface::tab_pane()', 1)],
    'stock_recovery_progress.hpp': [('cancel_mode_?surface::tab_pane(parent):surface::full_screen(parent)', 1)],
    'running_now_view.hpp': [('.open(surface::tab_pane(layer))', 2)],
    'stock_probe_editor.hpp': [('surface::tab_pane(page_)', 1)],
    'stock_identification.hpp': [('surface::tab_pane(page_)', 1)],
    'stock_calibration_status.hpp': [('surface::tab_pane(page_)', 2)],
    # The setup guide has no tabs: its Prepare covers the guide's frame.
    'stock_nozzle_scrub.hpp': [('shell_.open(setup?surface::full_screen(page):surface::tab_pane(page)', 1)],
}


def code(path):
    """The file without // comments."""
    return '\n'.join(line.split('//', 1)[0] for line in path.read_text().splitlines())


def views():
    for path in sorted(NATIVE.rglob('*')):
        if path.is_file() and path.suffix in {'.hpp', '.cpp'} and 'ui' not in path.relative_to(NATIVE).parts[:-1]:
            if path.name not in PROFILE:
                yield path


@pytest.mark.parametrize('path', list(views()), ids=lambda p: str(p.relative_to(NATIVE)))
def test_no_literal_screen_geometry(path):
    text = code(path)
    for pattern in (SCREEN_SIZE, PANE_OFFSET):
        found = pattern.search(text)
        assert not found, f'{path.name}: literal screen geometry {found.group(0)!r}; use surface::tab_pane or surface::full_screen'


@pytest.mark.parametrize('path', [p for p in views() if p.name.startswith('runtime')], ids=lambda p: p.name)
def test_runtime_views_open_on_a_surface(path):
    found = RAW_LAYER.search(code(path))
    assert not found, f'{path.name}: {found.group(0)!r} builds a view on a layer; pass surface::tab_pane or surface::full_screen'


@pytest.mark.parametrize('name', sorted(CALLERS))
def test_caller_picks_the_rule_surface(name):
    text = code(NATIVE/name)
    for fragment, count in CALLERS[name]:
        assert text.count(fragment) == count, f'{name}: expected {count} x {fragment!r}, found {text.count(fragment)}'
