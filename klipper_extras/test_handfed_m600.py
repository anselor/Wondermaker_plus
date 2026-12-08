"""M600-HAND-FED: standalone M600 swaps on a hand-fed head (R5 rules).

M600 pauses the print and says what to do. Load and Unload act on the head as
it is when pressed, through the dock-lane purge route and the cross-family
purge. A versioned M600 names the slicer's filament; a different choice is a
warning line, never a confirmation step. Resume stays a separate button.
"""
import json
from types import SimpleNamespace

import pytest

import wmp_m600
from test_wm_material import *  # noqa: F401,F403
from test_wm_material import FakeCommand

PLA = {'brand': 'Generic', 'material': 'PLA', 'color': '#ffffff'}


def manifest(path, rows, body='G1 X1\nM600 V1 P1 F2\nG1 X2\n'):
    lines = ['; OPENACE_MANUAL_V1_BEGIN']
    lines += ['; OPENACE_MANUAL_V1_%s %s' % (kind, json.dumps(row)) for kind, row in rows]
    lines += ['; OPENACE_MANUAL_V1_END', body]
    path.write_text('\n'.join(lines))
    return path


DECLARED = [('FILAMENT', {'id': 1, 'file_tool': 2, 'material': 'PETG', 'color': '#AB1234'}),
            ('FILAMENT', {'id': 2, 'file_tool': 2, 'material': 'PLA', 'color': '#00FF00',
                          'name': 'Green PLA'}),
            ('INITIAL', {'file_tool': 2, 'filament_id': 1})]


@pytest.fixture
def printing(paused_origin_material):
    """A running print of the fixture job; PAUSE runs the WM capture."""
    material, objects, state = paused_origin_material
    material._pause_origin = None
    state.update(paused=False, active=True, job='printing')
    commands = []

    def run(command):
        commands.append(command)
        if command == 'PAUSE':
            state.update(paused=True, active=False, job='paused')
            material.cmd_CAPTURE_PAUSE(FakeCommand())
    objects['gcode'] = SimpleNamespace(run_script_from_command=run, ready_gcode_handlers={},
                                       register_command=lambda *a, **k: None)
    return material, objects, state, commands


def m600(material, state, **params):
    state['from_sd'] = True
    command = FakeCommand(**params)
    try:
        wmp_m600.cmd_M600(material, command)
    finally:
        state['from_sd'] = False
    return command


@pytest.mark.parametrize('owner', [None, 'openace', 'AFC', 'macro'])
def test_m600_is_registered_only_when_nothing_else_owns_it(paused_origin_material, owner):
    material, objects, _ = paused_origin_material
    handlers = {'M600': object()} if owner == 'macro' else {}
    existing = handlers.get('M600')
    if owner in ('openace', 'AFC'):
        objects[owner] = object()
    objects['gcode'] = SimpleNamespace(ready_gcode_handlers=handlers,
        register_command=lambda name, handler, desc=None: handlers.update({name: handler}))
    wmp_m600.install(material)
    if owner is None:
        assert callable(handlers['M600'])
    else:
        assert handlers.get('M600') is existing


def test_m600_outside_a_print_says_so(printing):
    material, objects, state, commands = printing
    state.update(active=False, job='standby')
    with pytest.raises(ValueError, match='M600 only works while a print is running'):
        m600(material, state)
    assert commands == []


def test_plain_m600_pauses_and_load_uses_the_purge_route(printing):
    material, objects, state, commands = printing
    command = m600(material, state)
    assert commands == ['PAUSE']
    assert command.message == ('Filament change for Head 3. Load the new filament, then press Resume.')
    status = material._paused_filament_status(1)
    assert status['available'] and status['filament_change'] is True
    assert status['declared_filament'] is None and status['declaration_note'] == ''
    # Load acts on the head as it is: same dock-lane purge route as idle service.
    plan = material._filament_plan(2, 'load', 1)
    assert plan['service']['dock_lane_y'] == 260.0 and plan['service']['purge'] == [-13.0, 80.0]
    assert 'Slicer' not in plan['transition_note']
    # Resume stays separate: live sensors decide, not the M600 itself.
    with pytest.raises(ValueError, match='Load filament in Head 3 before resuming'):
        material.cmd_CHECK_RESUME(FakeCommand())
    objects['filament_switch_sensor filament2'].get_status(1)['filament_detected'] = True
    material.cmd_CHECK_RESUME(FakeCommand())
    assert state['paused'] is True


def test_versioned_m600_names_the_filament_and_warns_without_asking(printing, tmp_path):
    material, objects, state, commands = printing
    sd = objects['virtual_sdcard']
    sd.current_file = open(manifest(tmp_path / 'part.gcode', DECLARED), 'r')
    try:
        material._record_hotend_material('h2', PLA, purged=True)
        command = m600(material, state, V='1', P='1', F='2')
        assert commands == ['PAUSE']
        assert command.message == ('Filament change for Head 3. The slicer expects PLA #00FF00 (Green PLA). '
                                   'Load the new filament, then press Resume.')
        status = material._paused_filament_status(1)
        assert status['declared_filament'] == dict(DECLARED[1][1])
        # The selected spool is PETG #ab1234: plain warning lines, no refusal.
        plan = material._filament_plan(2, 'load', 1)
        assert ('Slicer filament is PLA #00FF00; the selected filament is PETG #ab1234. '
                'The print continues with the selected filament.') in plan['transition_note']
        assert plan['transition_note'] in plan['description']
        # Cross-family purge from the PLA residue (PLA 190-240, PETG 220-260).
        assert plan['target'] == 230 and plan['purge_source'] == 'cross_material'
        assert 'confirm' not in json.dumps(plan).lower()
    finally:
        sd.current_file.close()


@pytest.mark.parametrize('rows, params, reason', [
    (DECLARED, {'V': '2', 'P': '1', 'F': '2'}, 'Unsupported'),
    (DECLARED, {'V': '1', 'P': '1', 'F': '9'}, 'do not describe'),
    (DECLARED[:2], {'V': '1', 'P': '1', 'F': '2'}, 'initial'),
])
def test_unreadable_declaration_still_pauses_with_a_plain_note(printing, tmp_path, rows, params, reason):
    material, objects, state, commands = printing
    sd = objects['virtual_sdcard']
    sd.current_file = open(manifest(tmp_path / 'part.gcode', rows), 'r')
    try:
        command = m600(material, state, **params)
        assert commands == ['PAUSE']
        assert reason.lower() in command.message.lower()
        assert command.message.endswith('Load the new filament, then press Resume.')
        status = material._paused_filament_status(1)
        assert status['declared_filament'] is None and reason.lower() in status['declaration_note'].lower()
        assert 'Slicer' not in material._filament_plan(2, 'load', 1)['transition_note']
    finally:
        sd.current_file.close()


def test_a_later_plain_pause_forgets_the_m600(printing):
    material, objects, state, commands = printing
    m600(material, state)
    state.update(paused=False, active=True, job='printing')
    commands.clear()
    objects['gcode'].run_script_from_command('PAUSE')
    assert material._paused_filament_status(1)['filament_change'] is False
