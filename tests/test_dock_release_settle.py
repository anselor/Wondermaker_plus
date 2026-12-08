"""_WMP_SETTLE_DOCK_RELEASE: observation-only wait for docked<N> to clear after
a pickup retreat, before the stock _CHECK_T_SEQUENCE reads it (2026-12-04
14:56:11: docked1 still read True after M400 although Head 2 was coupled)."""
import logging
from pathlib import Path
from types import SimpleNamespace as NS

import pytest

from test_wm_material import material, FakeCommand  # noqa: F401

ROOT = Path(__file__).resolve().parents[1]


@pytest.fixture
def settle(material):
    clock = {'now': 0., 'waits': 0}
    sensor = {'filament_detected': True}
    saved = {'fail_flag': 0, 'is_nozzle_setting': 0}
    gcode = NS(quick_stop_flag=False)
    def pause(when):
        clock.update(now=when, waits=clock['waits'] + 1)
        return when
    reactor = NS(monotonic=lambda: clock['now'], pause=pause)
    original = material.printer.lookup_object
    objects = {'gcode': gcode,
               'save_variables': NS(get_status=lambda now: {'variables': saved}),
               'filament_switch_sensor docked1': NS(get_status=lambda now: sensor)}
    material.printer.lookup_object = lambda name, default=None: objects.get(name, original(name, default))
    material.printer.get_reactor = lambda: reactor
    state = {'shutdown': False}
    material.printer.is_shutdown = lambda: state['shutdown']
    snapshot = dict(saved)
    def run():
        material.cmd_SETTLE_DOCK_RELEASE(FakeCommand(HEAD='1'))
    return NS(run=run, clock=clock, sensor=sensor, saved=saved, reactor=reactor,
              gcode=gcode, state=state, snapshot=snapshot)


def settle_lines(caplog):
    return [r.getMessage() for r in caplog.records if r.getMessage().startswith('Pickup dock release settle')]


def test_clear_dock_returns_at_once(settle, caplog):
    settle.sensor['filament_detected'] = False
    with caplog.at_level(logging.INFO): settle.run()
    assert settle.clock['waits'] == 0
    assert settle_lines(caplog) == ['Pickup dock release settle head=1 initial=False final=False elapsed=0.000s']


def test_late_release_report_is_waited_for(settle, caplog):
    original = settle.reactor.pause
    def pause(when):
        original(when)
        if settle.clock['waits'] == 3: settle.sensor['filament_detected'] = False
    settle.reactor.pause = pause
    with caplog.at_level(logging.INFO): settle.run()
    assert settle.clock['waits'] == 3 and settle.clock['now'] == pytest.approx(.15)
    assert settle_lines(caplog) == ['Pickup dock release settle head=1 initial=True final=False elapsed=0.150s']
    assert settle.saved == settle.snapshot


def test_still_set_after_half_a_second_returns_without_writing(settle, caplog):
    with caplog.at_level(logging.INFO): settle.run()
    assert settle.clock['now'] == pytest.approx(.5) and settle.clock['waits'] == 10
    assert settle_lines(caplog) == ['Pickup dock release settle head=1 initial=True final=True elapsed=0.500s']
    assert settle.saved == settle.snapshot


@pytest.mark.parametrize('field', ['fail_flag', 'is_nozzle_setting'])
def test_fault_or_nozzle_setting_returns_at_once(settle, field):
    settle.saved[field] = -1 if field == 'fail_flag' else 1
    settle.run()
    assert settle.clock['waits'] == 0


@pytest.mark.parametrize('stop', ['shutdown', 'quick_stop'])
def test_stop_during_the_wait_returns_at_once(settle, stop):
    original = settle.reactor.pause
    def pause(when):
        original(when)
        if stop == 'shutdown': settle.state['shutdown'] = True
        else: settle.gcode.quick_stop_flag = True
    settle.reactor.pause = pause
    settle.run()
    assert settle.clock['waits'] == 1
    assert settle.saved == settle.snapshot


def test_stock_check_still_sets_minus_five_when_the_dock_stays_set():
    from test_config_macros import templates
    check = templates(ROOT / 'config/live')['_CHECK_T_SEQUENCE']
    printer = {'save_variables': {'variables': {'fail_flag': 0, 'is_nozzle_setting': 0}},
               'wm_material': {'session_id': 'session', 'command_generation': 4},
               'openace': {}, 'filament_switch_sensor docked2': {'filament_detected': True}}
    script = check.render(printer=printer, params={'T': '2'}, action_respond_info=lambda *a: '')
    assert 'SAVE_VARIABLE VARIABLE=fail_flag VALUE=-5' in script
    printer['filament_switch_sensor docked2']['filament_detected'] = False
    script = check.render(printer=printer, params={'T': '2'}, action_respond_info=lambda *a: '')
    assert 'fail_flag VALUE=-5' not in script


@pytest.mark.parametrize('owner', ['standalone', 'openace', 'openace_wm_service', 'AFC'])
def test_settle_runs_on_its_own_line_before_the_stock_sequence_check(owner):
    from test_config_macros import templates
    printer = {'save_variables': {'variables': {'fail_flag': 0, 'current_extruder': 99,
        **{'t%d_position' % i: [50. + i * 60, 335.] for i in range(4)}}},
        'toolhead': {'homed_axes': 'xyz'}, 'gcode_move': {'position': {'y': 270.}},
        'wm_material': {'session_id': 'session', 'command_generation': 4}}
    if owner.startswith('openace'): printer['openace'] = {}
    if owner == 'openace_wm_service': printer['wm_material']['physical_head_service'] = True
    if owner == 'AFC': printer['AFC'] = {}
    script = templates(ROOT / 'config/live')['_LOCK_TOOL'].render(printer=printer, params={'T': '2'})
    commands = [line.strip() for line in script.splitlines() if line.strip() and not line.lstrip().startswith('#')]
    settle = '_WMP_SETTLE_DOCK_RELEASE HEAD=2'
    if owner == 'openace':
        index = commands.index(settle)
        assert commands[index - 1] == 'M400' and commands[index + 1] == '_CHECK_T_SEQUENCE T=2'
    else:
        # WM-owned pickups already wait in _WMP_CHECK_PICKUP_RELEASE; AFC keeps the stock route.
        assert settle not in commands
    source = (ROOT / 'config/live/change_macros.cfg').read_text()
    check = source.split('[gcode_macro _CHECK_T_SEQUENCE]', 1)[1].split('[gcode_macro ', 1)[0]
    assert '_WMP_SETTLE_DOCK_RELEASE' not in check  # a wait inside it would read a pre-rendered value
