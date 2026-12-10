"""The colour picker's opacity row and the editor's colour caption fit their
text in the factory fonts.

Geometry from client-preload/unified-ui/native/ui/opacity_slider.hpp (on the
695 px tab pane: end labels 80 px, track 447 px) and the editor colour caption
in native/stock_ace_filaments_views.hpp (width-268 on the 670 px pane, 28 px
tall). Widths measured with the stock lv_txt_get_size
(tests/native_font_measure.py).
"""
import json
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[1]
CLIENT = ROOT/'analysis/fw_1.1.13_payload/root/home/t13dp/TM_T1/bin/client'
PANE_W = 695
LABEL_W, LABEL_GAP = 80, 28
TRACK_W = PANE_W-32-2*(LABEL_W+LABEL_GAP)
EDITOR_CAPTION_W = 670-268


def readout(alpha):
    word = 'Clear' if alpha == 0 else 'Solid' if alpha == 255 else 'Translucent'
    return f'{word} · {(alpha*100+127)//255}%'


@pytest.fixture(scope='module')
def fonts():
    if not CLIENT.exists():
        pytest.skip('vendor client not available')
    pytest.importorskip('unicorn')
    from native_font_measure import StockFontMeasure
    measure = StockFontMeasure(ROOT)
    profile = json.loads((ROOT/'client-preload/unified-ui/native/profile1113.json').read_text())
    address = {r['name']: int(r['address'], 16) for r in profile['functions'] if r['name'].startswith('MyriadPro_')}
    return lambda font, text: measure.measure(address[font], text, 4000)


def test_track_matches_the_approved_mock():
    assert TRACK_W == 447


def test_opacity_readout_and_end_labels_fit(fonts):
    for alpha in range(256):
        w, h = fonts('MyriadPro_Bold_20', readout(alpha))
        assert w <= TRACK_W and h <= 28, (readout(alpha), w)
    for text in ('Clear', 'Solid'):
        w, h = fonts('MyriadPro_Bold_20', text)
        assert w <= LABEL_W and h <= 26, (text, w)


def test_editor_colour_caption_fits(fonts):
    for text in ('#ff0000', 'Clear', '#ff0000 · Translucent 50%', '#dadada · Translucent 99%'):
        w, h = fonts('MyriadPro_Regular_16', text)
        assert w <= EDITOR_CAPTION_W and h <= 28, (text, w)
