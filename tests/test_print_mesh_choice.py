"""PRINT-MESH-CHOICE (owner, 2026-12-05): the print option ON probes only the
print area; OFF loads the saved Maintenance mesh, or prints with no mesh when
none is saved. No print start ever probes the whole bed."""
import pytest

from test_config_macros import HeaterModel, ROOT

OBJECTS = [{'name': 'part', 'polygon': [[100, 100], [120, 120]]}]


def start(enabled, objects=OBJECTS, saved=True, params=None):
    m = HeaterModel(ROOT / 'config/live')
    m.p['configfile']['settings']['printer'] = {'max_velocity': 600, 'max_accel': 10000}
    m.p['exclude_object'] = {'objects': objects}
    m.p['bed_mesh'] = {'profiles': {'default': {}} if saved else {}}
    m.p['wm_material'] = {}
    script = m.templates['START_PRINT'].render(
        printer=m.p, params={'BED': '60', 'EXTRUDER': '220', 'INITIAL_TOOL': '1', **(params or {})},
        adaptive_mesh_enable=enabled, action_respond_info=lambda *a: '')
    return [line.strip() for line in script.splitlines() if line.strip() and not line.strip().startswith('#')]


def mesh_commands(lines):
    return [line for line in lines if line.startswith(('BED_MESH_CALIBRATE', 'BED_MESH_PROFILE LOAD'))]


def test_on_probes_the_print_area_from_object_outlines():
    lines = start(True)
    assert mesh_commands(lines) == ['BED_MESH_CALIBRATE PROFILE=wmp_print ADAPTIVE=1']
    assert any(line.startswith('_WMP_PRINT_PREPARE_BEGIN') and line.endswith('MESH=probe') for line in lines)


def test_on_with_slicer_bounds_probes_those_bounds():
    lines = start(True, objects=[], params={'MESH_MIN_X': '10', 'MESH_MIN_Y': '20', 'MESH_MAX_X': '30',
                                            'MESH_MAX_Y': '40', 'PROBE_COUNT_X': '3', 'PROBE_COUNT_Y': '3'})
    [command] = mesh_commands(lines)
    assert command.startswith('BED_MESH_CALIBRATE PROFILE=wmp_print MESH_MIN=10.0,20.0 MESH_MAX=30.0,40.0')


@pytest.mark.parametrize('saved', [True, False])
def test_on_without_a_print_area_never_probes_the_whole_bed(saved):
    lines = start(True, objects=[], saved=saved)
    assert not any(line.startswith('BED_MESH_CALIBRATE') for line in lines)
    note = [line for line in lines if line.startswith('M118 This file has no object outlines')]
    assert note and ('Using the saved bed mesh.' in note[0]) == saved
    assert mesh_commands(lines) == (['BED_MESH_PROFILE LOAD="default"'] if saved else [])


def test_off_loads_the_saved_mesh_without_probing():
    lines = start(False)
    assert mesh_commands(lines) == ['BED_MESH_PROFILE LOAD="default"']
    # The saved 'default' counts as a 55 C Maintenance mesh (MESH-PER-BED-TEMP).
    assert any(line.startswith('_WMP_PRINT_PREPARE_BEGIN') and line.endswith('MESH=load MESH_TEMP=55') for line in lines)
    assert 'BED_MESH_PROFILE_BASE SAVE=wmp_print' in lines and '_WMP_SAVE_PRINT_MESH' in lines


def test_off_without_a_saved_mesh_prints_with_none():
    lines = start(False, saved=False)
    assert mesh_commands(lines) == []
    assert 'M118 No bed mesh is saved; printing without one. Run Bed Leveling in Maintenance to save one.' in lines
    assert any(line.startswith('_WMP_PRINT_PREPARE_BEGIN') and line.endswith('MESH=none') for line in lines)
    assert '_WMP_SAVE_PRINT_MESH NONE=1' in lines
    assert 'BED_MESH_PROFILE_BASE SAVE=wmp_print' not in lines
    assert """SET_GCODE_VARIABLE MACRO=START_PRINT VARIABLE=print_mesh VALUE='"none"'""" in lines


@pytest.mark.parametrize('enabled', [True, False])
@pytest.mark.parametrize('objects', [OBJECTS, []])
@pytest.mark.parametrize('saved', [True, False])
def test_no_print_start_probes_the_whole_bed(enabled, objects, saved):
    for line in mesh_commands(start(enabled, objects=objects, saved=saved)):
        if line.startswith('BED_MESH_CALIBRATE'):
            assert 'ADAPTIVE=1' in line or 'MESH_MIN=' in line


def test_context_commit_without_a_mesh_saves_an_empty_context():
    m = HeaterModel(ROOT / 'config/live')
    m.p.update({'openace': {}, 'wm_material': {}, 'gcode_macro START_PRINT': {'print_mesh': 'none'},
                'bed_mesh': {'profile_name': ''}, 'print_stats': {'filename': 'part.gcode'}})
    m.p['save_variables']['variables'].update({'t%d_offset' % i: [0, 0, 0] for i in range(4)}, probe_tool=0)
    script = m.templates['_WMP_PRINT_CONTEXT_COMMIT'].render(
        printer=m.p, params={}, action_raise_error=lambda message: pytest.fail(message))
    saves = [line.strip() for line in script.splitlines() if 'wmp_print_context' in line and 'SAVE_VARIABLE' in line]
    assert saves == ['SAVE_VARIABLE VARIABLE=wmp_print_context VALUE="{}"']


def test_no_mesh_marks_this_print_unsaved_for_continuing(tmp_path):
    from types import SimpleNamespace
    from wmp_config_save import ConfigurationSave
    material = SimpleNamespace(printer=SimpleNamespace(lookup_object=lambda *a: pytest.fail('no lookups')))
    saver = ConfigurationSave.__new__(ConfigurationSave)
    saver.material = material
    saver.cmd_SAVE_PRINT_MESH(SimpleNamespace(get=lambda key, default=None: '1' if key == 'NONE' else default))
    assert material._print_mesh_persisted is False
    assert material._print_recovery_error == 'This print has no bed mesh'
