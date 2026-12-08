"""ACE slot tile head label fits the tile in the factory font."""
import json
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[1]
CLIENT = ROOT/'analysis/fw_1.1.13_payload/root/home/t13dp/TM_T1/bin/client'


@pytest.mark.skipif(not CLIENT.exists(), reason='vendor client not available')
def test_slot_card_head_line_fits():
    pytest.importorskip('unicorn')
    from native_font_measure import StockFontMeasure
    measure = StockFontMeasure(ROOT)
    profile = json.loads((ROOT/'client-preload/unified-ui/native/profile1113.json').read_text())
    font = next(int(r['address'], 16) for r in profile['functions'] if r['name'] == 'MyriadPro_Regular_16')
    # FilamentTrays: tiles are (width-24-16-24)/4 wide with an 8 px inset on
    # each side; 670 is the narrowest Filament content width the screen uses.
    available = (670-24-16-24)//4-16
    texts = [f'Head {n}' for n in range(1, 5)] + ['Detached']
    for text in texts:
        width, height = measure.measure(font, text, 4000)
        assert width <= available and height <= 20, (text, width, available)
