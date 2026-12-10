"""WM-68 colour opacity (owner, 2026-12-09): filament colours are #RRGGBB or
#RRGGBBAA. An alpha of FF is opaque and is stored as #RRGGBB; any other alpha is
kept as #RRGGBBAA. The Translucent appearance becomes Standard with alpha 80;
alpha 00 is clear filament (openACE "transparent"). Gradient and Co-extrusion
keep their appearance, and their extra colours may carry an alpha too.
Purge: WM+'s hand-fed purge is decided by material only, so a colour's alpha
never changes it (translucent purges like solid)."""
import json
from types import SimpleNamespace

import pytest

import wmp_filament_profiles as profiles
from wmp_filament_types import cross_family_purge

PLA = {'brand': 'Generic', 'material': 'PLA', 'color': '#AB1234'}


@pytest.mark.parametrize('value,stored', [
    ('#AB1234', '#AB1234'), ('#ab1234', '#ab1234'), ('#AB1234FF', '#AB1234'), ('#ab1234ff', '#ab1234'),
    ('#AB123480', '#AB123480'), ('#AB123400', '#AB123400'), ('#ab12347f', '#ab12347f')])
def test_colours_are_six_digits_when_opaque_and_eight_otherwise(value, stored):
    assert profiles.normalise_colour(value) == stored
    identity = profiles.prepare_identity_write(dict(PLA, color=value), None)
    profiles.validate_identity(identity)
    assert identity['color'] == stored


@pytest.mark.parametrize('value', ['AB1234', '#AB123', '#AB12345', '#AB1234F', '#AB1234FFF', '#GG1234', 7])
def test_malformed_colours_are_refused(value):
    with pytest.raises(ValueError, match='Color must be #RRGGBB or #RRGGBBAA'):
        profiles.validate_identity(dict(PLA, color=value))


@pytest.mark.parametrize('value,alpha', [('#AB1234', 255), ('#AB1234FF', 255), ('#AB123480', 128), ('#AB123400', 0)])
def test_alpha_reads_as_ff_when_missing(value, alpha):
    assert profiles.colour_alpha(value) == alpha


def test_extra_colours_carry_alpha_on_gradient_and_co_extrusion():
    identity = profiles.prepare_identity_write(dict(PLA, appearance='gradient',
        additional_colors=['#112233FF', '#44556680', '#77889900']), None)
    profiles.validate_identity(identity)
    assert identity['appearance'] == 'gradient'
    assert identity['additional_colors'] == ['#112233', '#44556680', '#77889900']
    with pytest.raises(ValueError, match='list of #RRGGBB or #RRGGBBAA'):
        profiles.validate_identity(dict(PLA, appearance='co-extrusion', additional_colors=['#1122334']))


@pytest.mark.parametrize('color,migrated', [('#AB1234', '#AB123480'), ('#AB1234FF', '#AB123480'),
                                            ('#AB123400', '#AB123400'), ('#AB123440', '#AB123440')])
def test_translucent_becomes_standard_with_alpha_80(color, migrated):
    identity = profiles.migrate_identity(dict(PLA, color=color, appearance='translucent'))
    assert identity['appearance'] == 'standard' and identity['color'] == migrated
    written = profiles.prepare_identity_write(dict(PLA, color=color, appearance='translucent'), None)
    assert written == identity


def test_other_appearances_are_not_migrated():
    for appearance in ('standard', 'gradient', 'co-extrusion'):
        identity = dict(PLA, appearance=appearance)
        assert profiles.migrate_identity(identity) == identity


def test_saved_translucent_profiles_read_as_standard_with_alpha_80(tmp_path):
    path = tmp_path / 'wmp_filaments.json'
    raw = {'h1': dict(PLA, appearance='translucent'), 'h2': dict(PLA, color='#00FF00')}
    path.write_text(json.dumps(raw))
    store = profiles.ProfileStore(str(path))
    read, revision = store.read(lambda: None, profiles.validate_identity)
    assert read['h1'] == dict(PLA, appearance='standard', color='#AB123480')
    assert read['h2'] == raw['h2'] and store.errors == {}
    # The revision binds to the file as saved, so an unchanged file keeps it.
    assert store.read(lambda: None, profiles.validate_identity)[1] == revision


@pytest.mark.parametrize('old,new', [('#FFFFFF00', '#FFFFFF'), ('#FFFFFF80', '#FFFFFF'), ('#FFFFFF', '#000000')])
def test_alpha_never_changes_the_hand_fed_purge(old, new):
    """Owner 2026-12-09: translucent purges like solid. WM+ decides its extra purge
    by material only; alpha 00, 80 and FF all purge alike."""
    previous = {'materials': [dict(PLA, color=old)], 'unknown_residue': False}
    assert cross_family_purge(dict(PLA, color=new), previous) is False
    assert cross_family_purge(dict(PLA, material='PETG', color=new), previous) is True


@pytest.mark.parametrize('assignment,colour', [
    ({'color': '#AB1234', 'transparent': False}, '#AB1234'),
    ({'color': 'AB1234'}, '#AB1234'),
    ({'color': '#AB1234', 'transparent': True}, '#AB123400'),
    ({'color': '#AB1234', 'transparent': True, 'color_rgba': '#AB123480'}, '#AB123480'),
    ({'color': '#AB1234', 'color_rgba': 'AB1234FF'}, '#AB1234'),
    ({'color': '#AB1234', 'color_rgba': 'nonsense'}, '#AB1234'),
])
def test_openace_colour_reads_the_full_colour_field_then_transparent(assignment, colour):
    assert profiles.openace_colour(assignment) == colour


def test_openace_colour_without_a_colour_is_none():
    assert profiles.openace_colour({'color': ''}) is None
    assert profiles.openace_colour({}) is None


def test_hand_fed_recipe_identity_keeps_openace_alpha():
    from wmp_filament_service import FilamentService
    identity = FilamentService._handfed_recipe_identity(
        {'material': 'PLA', 'color': '#AB1234', 'transparent': True, 'vendor': 'Clear Co'})
    assert identity['color'] == '#AB123400'


def test_openace_assigned_identity_accepts_eight_digit_colours():
    from wmp_material_owners import MaterialOwners
    ace = {'inventory': {'ace0:1': {'material': 'PLA', 'color': '#AB123480'}}}
    assert MaterialOwners._openace_assigned_identity(ace, 'ace0:1')['color'] == '#AB123480'


@pytest.mark.parametrize('value,stored', [('AB1234', '#AB1234'), ('AB123480', '#AB123480'), ('ab1234ff', '#AB1234')])
def test_standalone_set_color_takes_six_or_eight_digits(value, stored):
    assert profiles.metadata_colour(value) == stored
    with pytest.raises(ValueError):
        profiles.metadata_colour('AB12345')


def test_orca_lane_colours_stay_rgb():
    """Orca/AFC lane rows publish the opaque part only."""
    assert profiles.rgb_part('#AB123480') == '#AB1234' and profiles.rgb_part('#AB1234') == '#AB1234'


def test_m600_slicer_colour_matches_its_opaque_alpha():
    import wmp_m600
    origin = {'head': 'h2', 'declared_filament': {'material': 'PLA', 'color': '#AB1234FF'}}
    assert wmp_m600.load_warning(origin, 'h2', {'material': 'PLA', 'color': '#ab1234'}) == ''
    assert 'Slicer filament' in wmp_m600.load_warning(origin, 'h2', {'material': 'PLA', 'color': '#AB123480'})


@pytest.mark.parametrize('status,colour', [
    # openACE alpha contract (2026-12-09): color_rgba "#RRGGBBAA" upper case with "#",
    # next to color "#RRGGBB" and transparent (alpha 00); "" is unknown.
    ({'color_rgba': '#AB1234FF', 'color': '#AB1234', 'transparent': False}, '#AB1234'),
    ({'color_rgba': '#AB123480', 'color': '#AB1234', 'transparent': False}, '#AB123480'),
    ({'color_rgba': '#AB123400', 'color': '#AB1234', 'transparent': True}, '#AB123400'),
    # Fallback, today's builds: no color_rgba.
    ({'color': '#AB1234', 'transparent': True}, '#AB123400'),
    ({'color': '#AB1234', 'transparent': False}, '#AB1234'),
    ({'color_rgba': '', 'color': '', 'transparent': False}, None),
])
def test_openace_alpha_contract(status, colour):
    assert profiles.OPENACE_FULL_COLOUR_KEYS == ('color_rgba',)
    assert profiles.openace_colour(status) == colour
