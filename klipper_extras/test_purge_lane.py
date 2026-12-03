"""Moves to the purge spot never run sideways through the dock lane."""
from types import SimpleNamespace as NS

import pytest

import test_wm_material as base

# Reuse every test_wm_material fixture (the recovery fixtures form a long chain).
globals().update({name: value for name, value in vars(base).items()
                  if isinstance(value, type(base.material))})
from wmp_filament_types import purge_route, saved_dock_lane_y, DEFAULT_DOCK_LANE_Y


def test_dock_lane_setting_defaults_to_260_and_validates():
    assert DEFAULT_DOCK_LANE_Y == 260.0
    assert saved_dock_lane_y({}) == 260.0
    assert saved_dock_lane_y({'dock_lane_y': 250}) == 250.0
    for bad in ('260', float('nan'), True, None, [260]):
        with pytest.raises(ValueError, match='dock_lane_y'):
            saved_dock_lane_y({'dock_lane_y': bad})


@pytest.mark.parametrize('start,target,expected', [
    # In front of the lane: X, then Y (unchanged behaviour).
    ((100., 150.), (-13., 80.), [[-13., 150.], [-13., 80.]]),
    ((100., 150.), (-13., 285.), [[-13., 150.], [-13., 285.]]),
    # Behind the lane: forward to the lane first, X unchanged.
    ((100., 300.), (-13., 285.), [[100., 260.], [-13., 260.], [-13., 285.]]),
    ((100., 300.), (-13., 80.), [[100., 260.], [-13., 260.], [-13., 80.]]),
    # Already at the purge X: no repeated waypoints (a first move to the
    # current position is kept, as the routes always had).
    ((-13., 285.), (-13., 240.), [[-13., 260.], [-13., 240.]]),
    ((-13., 80.), (-13., 240.), [[-13., 80.], [-13., 240.]]),
])
def test_purge_route(start, target, expected):
    assert purge_route(start, target, 260.) == expected


def test_service_from_behind_the_lane_moves_forward_first(service_material):
    obj, objects, state = service_material
    saved = state['save_variables']['variables']
    saved['purge_position'] = [-13.0, 285.0]
    state['toolhead']['position'] = [100, 300, 20, 0]
    scripts = []
    objects['gcode'] = NS(run_script_from_command=scripts.append)
    obj._prepare_service(2, obj._service_context(2, 1))
    travel = next(s for s in scripts if '_WMP_XY_TRAVEL' in s)
    assert travel == ('_WMP_XY_TRAVEL Y=260 HOT=1\n_WMP_XY_TRAVEL X=-13 HOT=1\n'
                      '_WMP_XY_TRAVEL Y=285 HOT=1\nM400')


def test_service_in_front_of_the_lane_is_unchanged(service_material):
    obj, objects, state = service_material
    scripts = []
    objects['gcode'] = NS(run_script_from_command=scripts.append)
    obj._prepare_service(2, obj._service_context(2, 1))
    assert '_WMP_XY_TRAVEL X=-13 HOT=1\n_WMP_XY_TRAVEL Y=80 HOT=1\nM400' in scripts


def test_service_reads_the_lane_setting_once(service_material):
    obj, objects, state = service_material
    saved = state['save_variables']['variables']
    saved['dock_lane_y'] = 250
    state['toolhead']['position'] = [100, 255, 20, 0]
    context = obj._service_context(2, 1)
    saved['dock_lane_y'] = 300  # a later change does not move a planned service
    scripts = []
    objects['gcode'] = NS(run_script_from_command=scripts.append)
    obj._prepare_service(2, context)
    assert any(s.startswith('_WMP_XY_TRAVEL Y=250 HOT=1') for s in scripts)


def test_service_refuses_a_malformed_lane(service_material):
    obj, objects, state = service_material
    state['save_variables']['variables']['dock_lane_y'] = 'back'
    with pytest.raises(ValueError, match='dock_lane_y'):
        obj._service_context(2, 1)


def test_recovery_purge_behind_the_lane_and_wipe_avoid_sideways_lane_moves(recovery_reference_machine):
    material, objects, states, calls, review, request = recovery_reference_machine
    objects['save_variables'].values['variables']['purge_position'] = [-13., 285.]
    result = material._recovery_attempt.run(request, material._recovery_initial_stages(review))
    assert result['state'] == 'complete', result
    travel = [c.split('\n')[0] for c in calls if c.startswith('G1 X')]
    # Purge: X at the current Y (22, in front of the lane), then straight back.
    assert travel[:2] == ['G1 X-13 Y22 F12000', 'G1 X-13 Y285 F12000']
    # Wipe: forward to the lane before any X travel, then down to the wiper.
    assert travel[2:4] == ['G1 X-13 Y260 F12000', 'G1 X-13 Y240 F12000']
    previous = None
    for move in travel:
        x, y = (float(word[1:]) for word in move.split()[1:3])
        if previous is not None and x != previous[0]:
            assert y <= 260 and previous[1] <= 260, travel  # sideways only in front of the lane
        previous = (x, y)


@pytest.mark.parametrize('value,ok', [(-10, True), (350, True), (260.5, True), (-10.01, False), (351, False),
                                      (True, False), (False, False)])
def test_dock_lane_must_be_a_number_within_y_travel(value, ok):
    if ok:
        assert saved_dock_lane_y({'dock_lane_y': value}, -10, 350) == float(value)
    else:
        with pytest.raises(ValueError, match='dock_lane_y'):
            saved_dock_lane_y({'dock_lane_y': value}, -10, 350)


def test_service_refuses_a_lane_outside_y_travel(service_material):
    obj, objects, state = service_material
    state['save_variables']['variables']['dock_lane_y'] = 400  # axis_maximum Y is 350
    with pytest.raises(ValueError, match='within the Y travel'):
        obj._service_context(2, 1)


def test_recovery_refuses_a_lane_outside_y_travel(recovery_reference_machine):
    material, objects, states, calls, review, request = recovery_reference_machine
    objects['save_variables'].values['variables']['dock_lane_y'] = -50  # axis_minimum Y is -10
    with pytest.raises(ValueError, match='within the Y travel'):
        material._recovery_attempt.run(request, material._recovery_initial_stages(review))
    assert not any(c.startswith('G1 E') for c in calls)
