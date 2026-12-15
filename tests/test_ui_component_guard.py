"""Only the shared components under native/ui/ create LVGL widgets.

Pages compose PageShell, FormPage, ProcedureView, SlotCard, ActionBar,
NoticeBar, ConfirmDialog and the other ui/ components. A page that creates a
widget directly fails here unless it is a vendor adapter listed in PENDING.
"""
from pathlib import Path
import re

import pytest

NATIVE = Path(__file__).resolve().parents[1]/'client-preload/unified-ui/native'
RAW = re.compile(r'\blv_(obj|label|btn|img|bar|arc|spinner|textarea|line|roller|slider|switch|checkbox|dropdown|table|canvas)_create\b')

# Address tables, not pages.
PROFILE = {'profile1113.hpp', 'profile1113.json', 'make_profile.py'}

# Vendor adapters: they add a widget to, or adopt, an object the vendor client
# built, so they create that widget themselves. Every other page uses ui/.
PENDING = {
    'bootstrap_popup_hooks.hpp',  # vendor adapter: adds the completed-print thumbnail into the vendor popup body
    'stock_brand_controls.hpp',  # vendor adapter: adds a brand dropdown inside each vendor filament card, in the vendor styles
    'stock_filament_native.hpp',  # vendor adapter: adopts the vendor filament page; FINISH and its notice go into the vendor content panel
    'stock_printed_blob.hpp',  # vendor adapter: adds the blob illustration into the vendor removal popup's instruction row
    'stock_tramming_row.hpp',  # vendor adapter: adds the Bed Tramming row into the vendor Maintenance list, in the vendor row styles
    'stock_usb_preview.hpp',  # vendor adapter: adopts the vendor preview page; its message label goes into the vendor source panel
}


def pages():
    for path in sorted(NATIVE.rglob('*')):
        if path.is_file() and path.suffix in {'.hpp', '.cpp'} and 'ui' not in path.relative_to(NATIVE).parts[:-1]:
            yield path


def creates_widgets(path):
    return bool(RAW.search(path.read_text()))


@pytest.mark.parametrize('path', list(pages()), ids=lambda p: str(p.relative_to(NATIVE)))
def test_page_uses_shared_components(path):
    name = str(path.relative_to(NATIVE))
    if name in PROFILE or name in PENDING:
        return
    assert not creates_widgets(path), name+' creates LVGL widgets directly; use the native/ui/ components'


def test_pending_list_is_current():
    stale = sorted(name for name in PENDING if not (NATIVE/name).exists() or not creates_widgets(NATIVE/name))
    assert not stale, 'remove from PENDING: '+', '.join(stale)
