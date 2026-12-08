"""R5-MATERIAL-FAMILY-PURGE: purge temperature and cool-down when the nozzle
holds a different material family (owner spec, 2026-11-30)."""
import json
from types import SimpleNamespace

import pytest

from wmp_filament_types import material_transition
from test_wm_material import material, sequence_material, sequence_command, profile_command, FakeCommand  # noqa: F401

PLA = {'brand': 'Generic', 'material': 'PLA', 'color': '#ffffff'}
PETG = {'brand': 'Generic', 'material': 'PETG', 'color': '#ffffff'}
PC = {'brand': 'Generic', 'material': 'PC', 'color': '#ffffff'}


def residue(*materials):
    return {'state': 'purged', 'materials': list(materials), 'unknown_residue': False}


def test_overlapping_families_start_at_the_middle_of_the_overlap():
    result = material_transition(PETG, residue(PLA), 250)
    assert result['target'] == 230 and result['ramp'] is None  # PLA 190-240, PETG 220-260


def test_no_overlap_starts_hot_then_cools_while_purging():
    result = material_transition(PLA, residue(PC), 220)  # PC 260-290, PLA 190-240
    assert result['target'] == 260
    assert result['ramp'] == {'to': 240, 'hot_mm': 45., 'chunk_mm': 5., 'feedrate': 180.,
                              'within': 5., 'max_mm': 100., 'final_mm': 18.}
    assert 'PC' in result['note'] and '240' in result['note']


def test_hotter_incoming_material_loads_at_its_own_lowest_shared_start():
    result = material_transition(PC, residue(PLA), 270)
    assert result['target'] == 260 and result['ramp'] is None


def test_same_family_and_unknown_history_keep_the_current_rules():
    assert material_transition(PLA, residue(dict(PLA, color='#000000')), 220)['target'] == 220
    assert material_transition(PLA, None, 220)['target'] == 220


def _pla_after_pc(material):
    material.cmd_SET_FILAMENT(profile_command(material, PROFILE=json.dumps(PLA).encode().hex()))
    material._record_hotend_material('h2', PC, purged=True)


def test_pc_to_pla_is_no_longer_refused(sequence_material):
    material, objects = sequence_material
    _pla_after_pc(material)
    plan = material._filament_plan(2, 'load', 1.)
    assert plan['target'] == 260 and plan['ramp']['to'] == 240


@pytest.mark.parametrize('cools', [True, False])
def test_cool_down_purges_in_chunks_without_stopping(sequence_material, monkeypatch, cools):
    from wmp_filament_service import FilamentService
    actor = object()  # Klipper provides greenlet on the printer; the suite does not.
    monkeypatch.setattr(FilamentService, '_current_actor', staticmethod(lambda: actor))
    material, objects = sequence_material
    _pla_after_pc(material)
    heater = {'temperature': 260., 'target': 0., 'can_extrude': True}
    objects['extruder2'] = SimpleNamespace(get_status=lambda now: dict(heater))
    scripts = []
    def run(script):
        scripts.append(script)
        if script.startswith('SET_HEATER_TEMPERATURE HEATER=extruder2 TARGET='):
            heater['target'] = float(script.rsplit('=', 1)[1])
    objects['gcode'] = SimpleNamespace(run_script_from_command=run)
    moves = []
    def extrude(printer, sequence):
        moves.append(sequence)
        if cools and heater['target'] < heater['temperature'] and sequence == 'G1 E5 F180':
            heater['temperature'] -= 4.
    monkeypatch.setattr('wm_material.run_standalone_extrusion_sequence', extrude)
    material.cmd_FILAMENT_SEQUENCE(sequence_command(material))
    assert material.filament_operation['state'] == 'complete'
    purge = moves[1:]  # after the feed
    assert purge[0] == 'G1 E45 F400' and purge[-1] == 'G1 E18 F400'
    chunks = purge[1:-1]
    assert chunks and set(chunks) == {'G1 E5 F180'}
    assert len(chunks) == (4 if cools else 20)  # 260 -> 244 within 5 C of 240; else the 100 mm cap
    assert not any('M109' in m or 'TEMPERATURE_WAIT' in m for m in moves + scripts)
    assert 'SET_HEATER_TEMPERATURE HEATER=extruder2 TARGET=240' in scripts
    history = material._hotend_material_history()['h2']
    assert history['state'] == 'purged' and history['materials'] == [material._profiles()[0]['h2']]
