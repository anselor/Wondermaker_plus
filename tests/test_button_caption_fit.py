"""WM+ button captions fit one line of their caption box in the factory fonts."""
from pathlib import Path
import re
import sys

import pytest

ROOT = Path(__file__).resolve().parents[1]
UI = ROOT/'client-preload/unified-ui'
CLIENT = ROOT/'analysis/fw_1.1.13_payload/root/home/t13dp/TM_T1/bin/client'
BOLD_20 = 0xf84928
# center_button_caption: the caption box is the button content width less 12.
CAPTION_INSET = 12


@pytest.fixture(scope='module')
def measure():
    if not CLIENT.is_file():
        pytest.skip('exact stock client required for font measurement')
    pytest.importorskip('unicorn')
    sys.path.insert(0, str(ROOT/'tests'))
    from native_font_measure import StockFontMeasure
    return StockFontMeasure(ROOT)


def one_line(measure, font, text, width):
    w, h = measure.measure(font, text, width)
    return w <= width and h == measure.measure(font, 'Ag', 4000)[1]


def test_view_progress_fits_one_line(measure):
    source = (UI/'native/stock_print_preparation.hpp').read_text()
    width = int(re.search(r'stock_header_action\(parent,"VIEW PROGRESS",area\.x\+150,area\.y,(\d+)\)',
                          source).group(1))
    assert one_line(measure, BOLD_20, 'VIEW PROGRESS', width - CAPTION_INSET), width


def test_paper_guide_toggle_fits_one_line(measure):
    source = (UI/'native/stock_probe_editor.hpp').read_text()
    width = int(re.search(r'guide_\.attach\(root,w-24,body_y,(\d+),guide_h\)', source).group(1))
    shown, hidden = re.search(r'paper_help_\?"([^"]+)":"([^"]+)"', source).groups()
    assert (shown, hidden) == ('HIDE GUIDE', 'PAPER GUIDE')
    for text in (shown, hidden):
        assert one_line(measure, BOLD_20, text, width - CAPTION_INSET), (text, width)
