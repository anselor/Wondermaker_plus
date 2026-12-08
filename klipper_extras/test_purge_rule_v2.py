"""openACE purge-rule v2 (schema "openace.purge-rule.v3", openACE 4f37909, PURGE-03/04).

WM+'s hand-fed Load adds its cross-material purge on the same material test
as openACE: base type (upper case, split on whitespace and '+', first word;
empty or "Unknown" is no material). The vectors are copied unchanged from
openACE docs/contracts/purge-rule-v2/vectors.json; WM+ does not port the
colour formula (its hand-fed purge length is a setting).
"""
import hashlib
import json
from pathlib import Path

import pytest

from wmp_filament_types import cross_family_purge, purge_base_type

FIXTURE = Path(__file__).resolve().parents[1] / 'tests/fixtures/openace/purge-rule-v2/vectors.json'
SHA256 = 'c9fc5169b58f45d6e994f89dc0eda3ad5ce95813a21e5a47702c7d13b51de3a0'
CONTRACT = json.loads(FIXTURE.read_text())


def test_fixture_is_the_published_contract():
    assert hashlib.sha256(FIXTURE.read_bytes()).hexdigest() == SHA256
    assert CONTRACT['schema'] == 'openace.purge-rule.v3'
    assert len(CONTRACT['vectors']) == 33
    assert CONTRACT['rule']['material_mm3'] == {'same': 0, 'different_or_unknown': 150,
                                               'note': 'openACE addition, not in Orca'}


@pytest.mark.parametrize('vector', CONTRACT['vectors'], ids=[v['name'] for v in CONTRACT['vectors']])
def test_hand_fed_material_purge_matches_openace(vector):
    old, new = vector['old'], vector['new']
    previous = None if old is None else {'materials': [old], 'unknown_residue': False}
    assert cross_family_purge(new, previous) is (vector['expect']['material_mm3'] == 150)


@pytest.mark.parametrize('material,base', [
    ('PLA Matte', 'PLA'), ('PLA+', 'PLA'), ('PLA Silk', 'PLA'), (' pla ', 'PLA'), ('PETG+', 'PETG'),
    ('PLA-CF', 'PLA-CF'), ('PLA-S', 'PLA-S'), ('Unknown', None), ('unknown', None), ('', None),
    (None, None), ('+', None)])
def test_base_type(material, base):
    assert purge_base_type({'material': material}) == base
