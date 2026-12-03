"""WM+ tip shaping and purge must match the shared recipe.

docs/reference/tip-shaping-recipe.json is a copy of the JSON block in openACE
docs/reference/tip-shaping-recipe.md. WM+ and openACE keep separate
implementations of one recipe; a change lands as a recipe version bump first,
then both implementations follow. These tests fail when WM+ drifts from the
recipe version it claims.
"""
import ast
import json
import re
import sys
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tests'))
sys.path.insert(0, str(ROOT / 'klipper_extras'))
from test_config_macros import HeaterModel  # noqa: E402
import wmp_filament_types  # noqa: E402

RECIPE = json.loads((ROOT / 'docs/reference/tip-shaping-recipe.json').read_text())
RECIPE_VERSION = 'v1'
MOVE = re.compile(r'G1 E(-?[0-9.]+) F([0-9.]+)$')


def test_recipe_version_is_the_one_wmp_implements():
    assert RECIPE['recipe_version'] == RECIPE_VERSION


def macro_variables(text, name):
    section = text.split('[gcode_macro %s]' % name, 1)[1].split('\ngcode:', 1)[0]
    return {key: ast.literal_eval(value) for key, value in
            re.findall(r'^variable_(\w+):\s*(.+?)\s*$', section, re.M)}


def rendered_moves(material_class):
    model = HeaterModel(ROOT / 'config/live')
    variables = macro_variables((ROOT / 'config/live/macros.cfg').read_text(), '_TIP_SHAPE_MOVES')
    script = model.templates['_TIP_SHAPE_MOVES'].render(
        printer=model.p, params={'CLASS': material_class, 'ACE_ASSIST': '0'}, **variables)
    moves = []
    for line in script.splitlines():
        line = line.split(';', 1)[0].strip()
        match = MOVE.fullmatch(line)
        if match:
            moves.append([float(match.group(1)), float(match.group(2))])
        elif line == 'M400' and moves:
            moves.append('M400')
    while moves and moves[-1] == 'M400':
        moves.pop()
    return moves


@pytest.mark.parametrize('material_class', sorted(RECIPE['classes']))
def test_tip_shape_moves_match_recipe(material_class):
    expected = [m if m == 'M400' else [float(m[0]), float(m[1])]
                for m in RECIPE['classes'][material_class]['moves']]
    assert rendered_moves(material_class) == expected


@pytest.mark.parametrize('material_class', sorted(RECIPE['classes']))
def test_recipe_net_retract_matches_its_moves(material_class):
    entry = RECIPE['classes'][material_class]
    total = sum(m[0] for m in entry['moves'] if m != 'M400')
    assert -total == pytest.approx(entry['net_retract_mm'])


def test_tip_shape_parameters_match_recipe():
    variables = macro_variables((ROOT / 'config/live/macros.cfg').read_text(), '_TIP_SHAPE_MOVES')
    for key, value in RECIPE['classes']['petg']['parameters'].items():
        assert variables[key] == value, key


def test_unload_temperatures_match_recipe():
    variables = macro_variables((ROOT / 'config/live/macros.cfg').read_text(), '_TIP_SHAPE_RETRACT')
    assert variables['unload_temps'] == RECIPE['unload_temps_c']


def test_material_temperature_tables_match_recipe():
    assert dict(wmp_filament_types.MATERIALS) == RECIPE['recipe_temps_c']
    assert {k: list(v) for k, v in wmp_filament_types.GENERIC_NOZZLE_RANGES.items()} == \
        RECIPE['generic_nozzle_ranges_c']
