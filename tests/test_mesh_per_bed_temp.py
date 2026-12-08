"""MESH-PER-BED-TEMP (owner, 2026-12-05): Maintenance Bed Leveling saves a mesh
per bed temperature (profile bed_<C>); a print start with the option off loads
the one measured closest to the bed target."""
import pytest

from test_config_macros import HeaterModel, ROOT

A = [[0.0, 0.1], [0.2, 0.3]]
B = [[0.5, 0.1], [0.2, 0.3]]
C = [[0.9, 0.9], [0.9, 0.9]]


def start(profiles, bed=60, enabled=False, objects=()):
    m = HeaterModel(ROOT / 'config/live')
    m.p['configfile']['settings']['printer'] = {'max_velocity': 600, 'max_accel': 10000}
    m.p['exclude_object'] = {'objects': list(objects)}
    m.p['bed_mesh'] = {'profiles': {name: {'points': points} for name, points in profiles.items()}}
    m.p['wm_material'] = {}
    script = m.templates['START_PRINT'].render(
        printer=m.p, params={'BED': str(bed), 'EXTRUDER': '220', 'INITIAL_TOOL': '1'},
        adaptive_mesh_enable=enabled, action_respond_info=lambda *a: '')
    return [line.strip() for line in script.splitlines() if line.strip() and not line.strip().startswith('#')]


def loads(lines):
    return [line for line in lines if line.startswith('BED_MESH_PROFILE LOAD=')]


def notes(lines):
    return [line[5:] for line in lines if line.startswith('M118 ') and 'mesh' in line]


def test_exact_temperature_is_used():
    lines = start({'default': B, 'bed_55': A, 'bed_60': B}, bed=60)
    assert loads(lines) == ['BED_MESH_PROFILE LOAD="bed_60"']
    assert 'Using the bed mesh measured at 60 C for this 60 C bed.' in notes(lines)
    assert any(line.startswith('_WMP_PRINT_PREPARE_BEGIN') and line.endswith('MESH=load MESH_TEMP=60') for line in lines)


def test_nearest_within_five_degrees_wins_and_a_tie_goes_lower():
    assert loads(start({'bed_55': A, 'bed_65': B, 'default': B}, bed=63)) == ['BED_MESH_PROFILE LOAD="bed_65"']
    assert loads(start({'bed_55': A, 'bed_65': B, 'default': B}, bed=60)) == ['BED_MESH_PROFILE LOAD="bed_55"']


def test_nothing_in_range_takes_the_closest_and_says_so():
    lines = start({'bed_55': A, 'bed_60': B, 'default': B}, bed=100)
    assert loads(lines) == ['BED_MESH_PROFILE LOAD="bed_60"']
    assert ('No bed mesh was measured within 5 C of 100 C; using the one measured at 60 C. '
            'Measure one at 100 C in Maintenance.') in notes(lines)


def test_legacy_default_counts_as_a_55_degree_mesh():
    lines = start({'default': A}, bed=60)
    assert loads(lines) == ['BED_MESH_PROFILE LOAD="default"']
    assert 'Using the saved bed mesh (measured at 55 C).' in notes(lines)


def test_default_measured_outside_maintenance_is_named_and_not_used():
    lines = start({'default': C, 'bed_55': A}, bed=60)
    assert loads(lines) == ['BED_MESH_PROFILE LOAD="bed_55"']
    assert 'The default mesh was not measured from Maintenance and is not used.' in notes(lines)
    assert not any('not measured from Maintenance' in n for n in notes(start({'default': A, 'bed_55': A})))


def test_no_saved_mesh_prints_without_one():
    lines = start({}, bed=60)
    assert loads(lines) == []
    assert any(line.startswith('_WMP_PRINT_PREPARE_BEGIN') and line.endswith('MESH=none') for line in lines)


def test_option_on_without_outlines_uses_the_nearest_saved_mesh():
    lines = start({'bed_55': A, 'bed_100': B, 'default': B}, bed=95, enabled=True)
    assert loads(lines) == ['BED_MESH_PROFILE LOAD="bed_100"']
    assert not any(line.startswith('BED_MESH_CALIBRATE') for line in lines)


def g29(bed=None, max_temp=120):
    m = HeaterModel(ROOT / 'config/live')
    m.p['print_stats'] = {'state': 'standby'}
    m.p['save_variables']['variables']['fail_flag'] = 0
    m.p['gcode_macro Z_HOMING'] = {'z_raise': 5}
    m.p['configfile']['settings']['heater_bed'] = {'max_temp': max_temp}
    def refuse(message):
        raise ValueError(message)
    script = m.templates['G29'].render(printer=m.p, params={} if bed is None else {'BED': str(bed)},
                                       action_raise_error=refuse)
    return [line.strip() for line in script.splitlines() if line.strip() and not line.strip().startswith('#')]


@pytest.mark.parametrize('bed, profile', [(None, 'bed_55'), (60, 'bed_60'), (100.4, 'bed_100')])
def test_g29_measures_at_the_chosen_bed_temperature_and_saves_both_profiles(bed, profile):
    lines = g29(bed)
    temp = profile[4:]
    assert 'M140 S%s' % temp in lines and 'M190 S%s' % temp in lines
    calibrate = lines.index('BED_MESH_CALIBRATE')
    assert lines[calibrate + 1] == 'BED_MESH_PROFILE_BASE SAVE=%s' % profile


@pytest.mark.parametrize('bed', [39, 116, 'hot'])
def test_g29_refuses_a_bed_temperature_outside_the_heater_range(bed):
    with pytest.raises(ValueError, match='^Choose a bed temperature from 40 to 115 C\\.$'):
        g29(bed, max_temp=120)


@pytest.mark.parametrize('settings, expected', [({'heater_bed': {'max_temp': 120}}, 115.),
                                                ({'heater_bed': {'max_temp': 100.0}}, 95.), ({}, 115.)])
def test_bed_temperature_max_is_published_for_the_screen(settings, expected):
    from types import SimpleNamespace as NS
    import wmp_recovery
    import wmp_screen_features
    recovery = wmp_recovery.BottomZ.__new__(wmp_recovery.BottomZ)
    config = NS(get_status=lambda eventtime: {'settings': settings})
    recovery.printer = NS(lookup_object=lambda name, default=None: config if name == 'configfile' else default)
    assert recovery.bed_temperature_max() == expected
    assert 'bed_temperature_max' in wmp_screen_features.MAINTENANCE


def klipper_params(line):
    """Parameters exactly as the vendor GCodeDispatch builds them for a line."""
    import importlib.util
    path = ROOT / 'analysis/fw_1.1.13_payload/root/home/t13dp/klipper/klippy/gcode.py'
    if not path.exists():
        pytest.skip('vendor 1.1.13 sources unavailable')
    spec = importlib.util.spec_from_file_location('vendor_gcode_for_g29', path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    parts = module.GCodeDispatch.args_r.split(line.upper())
    return {parts[i]: parts[i + 1].strip() for i in range(1, len(parts), 2)}


def g29_from_line(line, max_temp=120):
    m = HeaterModel(ROOT / 'config/live')
    m.p['print_stats'] = {'state': 'standby'}
    m.p['save_variables']['variables']['fail_flag'] = 0
    m.p['gcode_macro Z_HOMING'] = {'z_raise': 5}
    m.p['configfile']['settings']['heater_bed'] = {'max_temp': max_temp}
    def refuse(message):
        raise ValueError(message)
    script = m.templates['G29'].render(printer=m.p, params=klipper_params(line), action_raise_error=refuse)
    return [line.strip() for line in script.splitlines() if line.strip() and not line.strip().startswith('#')]


def test_klipper_splits_a_traditional_g29_parameter_with_its_equals_sign():
    assert klipper_params('G29 BED=60') == {'G': '29', 'BED': '=60'}


@pytest.mark.parametrize('line, temp', [('G29 BED=60', '60'), ('G29', '55'), ('G29 BED=100', '100')])
def test_g29_line_as_sent_by_the_screen_measures_at_that_temperature(line, temp):
    lines = g29_from_line(line)
    assert 'M140 S%s' % temp in lines and 'M190 S%s' % temp in lines
    assert 'BED_MESH_PROFILE_BASE SAVE=bed_%s' % temp in lines


@pytest.mark.parametrize('line', ['G29 BED=39', 'G29 BED=116', 'G29 BED=HOT'])
def test_g29_line_out_of_range_is_refused(line):
    with pytest.raises(ValueError, match='^Choose a bed temperature from 40 to 115 C\\.$'):
        g29_from_line(line)
