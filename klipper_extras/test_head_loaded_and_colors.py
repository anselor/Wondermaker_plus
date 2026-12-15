"""Head filament found at idle reads as loaded; multi-colour filament identities."""
import json

import pytest

from test_wm_material import material, filament_check, profile_command  # noqa: F401


def flags(obj):
    return obj._filament_state()._load_filament_flags()


# Head-loaded after openACE (or any load WM+ did not record)

def test_idle_sensor_filament_without_flag_reads_loaded_with_profile_identity(filament_check):
    obj, sensor, _ = filament_check
    obj._set_filament_loaded('h2', False)
    sensor.detected = True
    record = obj._loaded_filament_status(1.)['h2']
    assert record['state'] == 'loaded' and record['source'] == 'external:h2'
    assert record['identity']['material'] == 'PETG' and record['identity']['color'] == '#ab1234'
    assert record['identity_known'] is True
    assert flags(obj)['h2'] is False  # reported, not recorded as a WM+ load


def test_idle_sensor_filament_with_no_profile_reads_loaded_unknown_material(filament_check, monkeypatch):
    obj, sensor, _ = filament_check
    obj._set_filament_loaded('h2', False)
    monkeypatch.setattr(obj, '_profiles', lambda: ({}, 'r'))
    # Presence reads the settings component directly (WM-75 borrowed read).
    monkeypatch.setattr(obj._material_settings(), '_profiles', lambda: ({}, 'r'))
    record = obj._loaded_filament_status(1.)['h2']
    assert record['state'] == 'loaded' and record['identity'] == {}
    assert record['identity_known'] is False


@pytest.mark.parametrize('busy', ['printing', 'operation'])
def test_unrecorded_filament_stays_empty_while_not_idle(filament_check, busy):
    obj, sensor, _ = filament_check
    obj._set_filament_loaded('h2', False)
    if busy == 'printing':
        obj.printer.state = 'printing'
        obj.printer.sd_active = True
    else:
        obj.filament_operation = {'state': 'running', 'head': 'h0'}
    record = obj._loaded_filament_status(1.)['h2']
    assert record['state'] == 'empty' and 'identity' not in record


def test_recorded_load_is_unchanged(filament_check):
    obj, sensor, _ = filament_check
    record = obj._loaded_filament_status(1.)['h2']
    assert record['state'] == 'loaded' and record['identity_known'] is True


def test_sensor_presence_record_is_unchanged(filament_check):
    obj, sensor, _ = filament_check
    obj._set_filament_loaded('h2', False)
    assert 'identity_known' not in obj._sensor_filament_status(1.)['h2']


# Multi-colour identities: "color" is the primary colour, "additional_colors" the
# others (contract agreed with openACE 2026-11-29).

def identity(appearance=None, colors=None, color='#ab1234'):
    value = {'brand': 'Generic', 'material': 'PETG', 'color': color}
    if appearance is not None:
        value['appearance'] = appearance
    if colors is not None:
        value['additional_colors'] = colors
    return value


@pytest.mark.parametrize('appearance,extra', [
    ('gradient', 1), ('gradient', 4), ('co-extrusion', 1), ('co-extrusion', 2),
    ('standard', 0), ('translucent', 0), (None, 0)])
def test_multicolour_identity_is_saved_and_read_back(material, appearance, extra):
    value = identity(appearance, ['#%06x' % (0x101010 * (i + 1)) for i in range(extra)])
    material.cmd_SET_FILAMENT(profile_command(material, PROFILE=json.dumps(value).encode().hex()))
    if appearance in ('gradient', 'co-extrusion'):
        assert material._profiles()[0]['h2'] == value
    elif appearance == 'translucent':  # WM-68: Standard with alpha 80
        assert material._profiles()[0]['h2'] == identity('standard', color='#ab123480')
    else:  # an empty list is cleared like any extra colours
        assert material._profiles()[0]['h2'] == identity(appearance)


@pytest.mark.parametrize('appearance,extra,message', [
    ('gradient', 5, 'gradient filament can have at most 5 colours'),
    ('co-extrusion', 3, 'co-extrusion filament can have at most 3 colours')])
def test_too_many_colours_are_refused_without_overwriting(material, appearance, extra, message):
    material.cmd_SET_FILAMENT(profile_command(material))
    before = material._profiles()
    value = identity(appearance, ['#00ff00'] * extra)
    with pytest.raises(ValueError, match=message):
        material.cmd_SET_FILAMENT(profile_command(material, PROFILE=json.dumps(value).encode().hex()))
    assert material._profiles() == before


def save(material, value):
    material.cmd_SET_FILAMENT(profile_command(material, PROFILE=json.dumps(value).encode().hex()))
    return material._profiles()[0]['h2']


@pytest.mark.parametrize('appearance', ['standard', 'translucent', None])
def test_standard_or_translucent_write_clears_additional_colours(material, appearance):
    save(material, identity('gradient', ['#00ff00', '#0000ff']))
    saved = save(material, identity(appearance, ['#00ff00', '#0000ff']))
    assert 'additional_colors' not in saved
    assert saved == (identity('standard', color='#ab123480') if appearance == 'translucent' else identity(appearance))


def test_omitted_additional_colours_are_kept_on_write(material):
    save(material, identity('gradient', ['#00ff00', '#0000ff']))
    assert save(material, identity('gradient', color='#123456'))['additional_colors'] == ['#00ff00', '#0000ff']
    assert save(material, identity('co-extrusion'))['additional_colors'] == ['#00ff00', '#0000ff']
    assert save(material, identity('gradient', []))['additional_colors'] == []


def test_standard_identity_with_extra_colours_is_invalid_when_read():
    from wmp_filament_profiles import validate_identity
    with pytest.raises(ValueError, match='standard filament has one colour'):
        validate_identity(identity('standard', ['#00ff00']))


@pytest.mark.parametrize('colors', ['#00ff00', ['00ff00'], ['#00ff0'], ['#00ff00', 7], {'a': '#00ff00'}, [None]])
def test_malformed_colours_are_refused(colors):
    from wmp_filament_profiles import validate_identity
    with pytest.raises(ValueError, match='colours'):
        validate_identity(identity('gradient', colors))


def test_extra_colours_are_cosmetic():
    from wmp_material_settings import MaterialSettings
    plain = identity('gradient')
    coloured = identity('gradient', ['#00ff00', '#0000ff'])
    assert MaterialSettings._filament_recipe(plain) == MaterialSettings._filament_recipe(coloured)
    current = {'state': 'loaded', 'source': 'external:h2', 'identity': coloured}
    assert MaterialSettings._loaded_source_matches(current, dict(current, identity=plain))
