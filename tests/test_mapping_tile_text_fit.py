"""Mapping cards, chooser tiles and Filament tray tiles fit their text in the factory fonts.

Geometry from client-preload/unified-ui/native/ui/mapping_cards.hpp,
ui/slot_trays.hpp and ui/filament_trays.hpp; widths measured with the stock
lv_txt_get_size (tests/native_font_measure.py).
"""
import json
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[1]
CLIENT = ROOT/'analysis/fw_1.1.13_payload/root/home/t13dp/TM_T1/bin/client'

# Slicer filament types: up to four characters use Bold_20 in the card
# header, longer ones Regular_16 (TileArt::material_font).
SHORT = ['PLA', 'PETG', 'ABS', 'ASA', 'TPU', 'PA', 'PC', 'PVA', 'HIPS', 'PET', 'PLA+', 'PPS']
LONG = ['PLA-CF', 'PA-CF', 'PA6-CF', 'PETG-CF', 'PC-ABS', 'PLA Silk', 'Unknown']
# Longer than the card text; shown dotted.
DOTTED = ['PETG-HF', 'PLA Matte']
HEADS = [f'Head {n}' for n in range(1, 5)]
# Stock circled head number (screen_filament_number_icon_N_re.bin), 35 x 35.
ICON = 35
SLOTS = [f'{u}{n}' for u in 'ABCD' for n in range(1, 5)]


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


def fits(fonts, font, texts, width, height):
    for text in texts:
        w, h = fonts(font, text)
        assert w <= width and h <= height, (font, text, w, width)


def test_mapping_card_text(fonts):
    card_w = 90
    header = card_w-6-16                      # material left of ">"
    fits(fonts, 'MyriadPro_Bold_20', SHORT, header, 25)
    fits(fonts, 'MyriadPro_Regular_16', LONG, header, 20)
    for text in DOTTED:
        assert fonts('MyriadPro_Regular_16', text)[0] > header
    fits(fonts, 'MyriadPro_Regular_20', ['>'], 12, 26)
    fits(fonts, 'MyriadPro_Regular_16', ['<1 g', '49 g', '999 g', '9999 g', '999 mm', '999.9 m'], card_w-16, 20)
    text = card_w-30-4                         # right of the spool
    fits(fonts, 'MyriadPro_Regular_20', SLOTS, text, 26)
    fits(fonts, 'MyriadPro_Regular_16', SLOTS+[f'Slot {n}' for n in range(1, 5)]+['Choose'], text, 20)
    # openACE tool notes in place of "Choose" (preview.hpp openace_tool_rows).
    fits(fonts, 'MyriadPro_Regular_16', ['No slot', 'Empty', 'Offline', 'Busy', 'No tool'], text, 20)
    assert 30+ICON <= card_w-4                  # head icon right of the nozzle
    fits(fonts, 'MyriadPro_Regular_16', SHORT+['PLA-CF', 'PA-CF', 'PA6-CF', 'Empty'], text, 20)


@pytest.mark.parametrize('width', [670, 695])
def test_chooser_tile_text(fonts, width):
    tray = min(320, (width-24-16)//2)
    tile = (tray-2*8-3*8)//4
    text = tile-4
    fits(fonts, 'MyriadPro_Bold_24', ['Choose filament'], 190, 29)
    fits(fonts, 'MyriadPro_Bold_24', ['Choose tool route'], 210, 29)
    fits(fonts, 'MyriadPro_Bold_20', SHORT, 76, 25)            # chip
    # One line: slot id (Bold_20, up to 27 px) + 2 + the 35 px head icon
    # (circled number or struck ring), the size of the Filament head filter.
    for slot in SLOTS:
        assert fonts('MyriadPro_Bold_20', slot)[0] <= 27
    assert 27+2+ICON <= text
    fits(fonts, 'MyriadPro_Bold_20', [f'S{n}' for n in range(1, 5)], 27, 25)   # slots without a label
    fits(fonts, 'MyriadPro_Regular_16', SHORT+['PLA-CF', 'PA-CF', 'PA6-CF', '/'], text, 20)
    # The words the icons replace would not fit beside the id.
    for slot, word in [('A1', 'Head 2'), ('B4', 'Head 4'), ('D4', 'Head 4'), ('A1', 'Detached')]:
        assert fonts('MyriadPro_Bold_20', slot)[0]+4+fonts('MyriadPro_Regular_16', word)[0] > text
    fits(fonts, 'MyriadPro_Regular_16', ['ACE A', 'External', 'ACE B - Shelf left'], tray-16, 22)
    fits(fonts, 'MyriadPro_Regular_16', ['B3 is not available for this filament.', 'ACE B is not connected.', 'A3 is empty.'], width-24, 22)


def test_filament_tray_tile_text(fonts):
    width = 670
    tray = width-24
    tile = (tray-2*8-3*8)//4
    text = tile-16
    # Top line: slot id (Bold_20, left) and the 35 px head icon (right).
    fits(fonts, 'MyriadPro_Bold_20', SLOTS+[f'Slot {n}' for n in range(1, 5)], text-ICON-4, 25)
    fits(fonts, 'MyriadPro_Regular_16', ['Generic PLA', 'Generic PETG', 'ELEGOO PLA', 'eSUN PLA', 'Polymaker PLA',
                                         'SUNLU PLA Matte', 'Empty', 'Unknown filament', 'Unavailable'], text, 20)
    # Footer row: name, dryer caption (32 px right of the sun, 86 wide), Edit unit.
    fits(fonts, 'MyriadPro_Regular_20', ['ACE A', 'ACE B - Shelf left'], tray-24-124-112-16, 26)
    fits(fonts, 'MyriadPro_Regular_16', ['Dryer ?', 'Dryer Off', '45%  Off', '45%  1:20', '99%  12:59', '99%  59:59'], 86, 24)
    fits(fonts, 'MyriadPro_Regular_16', ['Edit unit'], 112-12, 40)
    fits(fonts, 'MyriadPro_Regular_16', ['Load', 'Unload'], tile-12-12, 40)
    menu = (tray-16-80-12-3*8)//4                 # Edit, Load, Unload, Cancel
    fits(fonts, 'MyriadPro_Regular_16', ['Edit', 'Load', 'Unload', 'Cancel'], menu-12, 40)
    fits(fonts, 'MyriadPro_Bold_20', SLOTS, 80-16, 25)


def test_tools_tab_text(fonts):
    # StockToolheadView: tile 180 x 128 (8 px inset, 35 px icon, 52 px pencil),
    # buttons 180 (tile column), 138 (Retract/Extrude), 304 (middle column).
    tile = 180
    fits(fonts, 'MyriadPro_Bold_20', SLOTS, tile-16-ICON-4, 25)
    fits(fonts, 'MyriadPro_Regular_16', ['ACE 1 / Slot 1', 'ACE 2 / Slot 4'], tile-16-ICON-4, 20)
    fits(fonts, 'MyriadPro_Regular_16', ['Generic PLA', 'Example PETG', 'Polymaker PLA', 'SUNLU PLA Matte',
                                         'Unknown filament'], tile-16, 20)
    fits(fonts, 'MyriadPro_Regular_16', ['Empty', 'Inserted', 'State unknown', 'In the tube'], tile-16-52, 20)
    fits(fonts, 'MyriadPro_Regular_16', ['Load', 'Unload', 'Stop', 'Dock', 'Mount', 'Mount state unknown'], tile-12, 40)
    fits(fonts, 'MyriadPro_Regular_16', ['Retract', 'Extrude', '50 mm', 'Retracting...', 'Stop retracting',
                                         'Stop extruding', 'Progress'], 138-12, 40)
    fits(fonts, 'MyriadPro_Regular_16', ['0.4 mm / Hardened steel', 'Applies when idle', 'Restart required'], 304-12, 40)
    fits(fonts, 'MyriadPro_Regular_16', ['215 / 220 C', '? / 0 C'], 304-48-6-12, 40)


def test_tools_refusal_line(fonts):
    # The Tools hint line (12 px inset, content 670): the refusal for an
    # ACE-fed tile, with openACE's label or the unit/slot fallback.
    width = 670-24
    lines = ['Edit A1 on the Filament tab.', 'Edit D4 on the Filament tab.',
             'Edit ACE 2 / Slot 4 on the Filament tab.', 'Edit this slot on the Filament tab.']
    # The stock tips label: checked in the body font and in Regular_22.
    fits(fonts, 'MyriadPro_Regular_16', lines, width, 28)
    fits(fonts, 'MyriadPro_Regular_22', lines, width, 28)


def test_openace_preview_reasons_fit_notice(fonts):
    """One line in the preview notice (stock_preview_page.hpp: content width
    minus 24, 24 px tall, MyriadPro_Regular_16). The mapping panel alone
    ends at 281+389 = 670 px of the content."""
    width = 670-24
    reasons = ["This file uses tools the printer can't map.", "This file's filament information can't be read.",
               'T31 has no filament assigned.', "T31's head is not available.", 'Slot 4 is empty.', 'D4 is empty.',
               'ACE B is not connected.', 'ACE D - Shelf is not connected.',
               'Head 4 has hand-loaded filament; unload it first.', "T31 can't be used right now.",
               'T40 is outside the 32 tools this printer has.', 'T99 is outside the 32 tools this printer has.']
    fits(fonts, 'MyriadPro_Regular_16', reasons, width, 24)


def test_editor_colour_text(fonts):
    # Filament editor colour row (stock_ace_filaments_views.hpp): the hex, or
    # "Clear" for openACE clear filament, right of the 88 px swatch.
    fits(fonts, 'MyriadPro_Regular_16', ['Clear', '#FFFFFF'], 670-268, 28)
