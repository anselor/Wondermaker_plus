"""WM-69 (owner, 2026-12-09): after a hand-fed Unload the nozzle stays hot.

The heater stays on through "Pull the filament out"; then the result offers
Load for the same head for 3 minutes at the same target. The heater goes off on
timeout, Done (WMP_UNLOAD_HOLD_END), Stop or any other operation, never stays
on while printing or paused, and goes off if the mounted head changes. A Load
of the same head takes the hot nozzle over without turning it off.
"""
from types import SimpleNamespace

import pytest

import wmp_unload_hold


class Reactor:
    NEVER = float('inf')

    def __init__(self):
        self.now = 100.
        self.timers = []

    def monotonic(self):
        return self.now

    def register_timer(self, callback, waketime=NEVER):
        timer = [waketime, callback]
        self.timers.append(timer)
        return timer

    def update_timer(self, timer, waketime):
        timer[0] = waketime

    def advance(self, seconds):
        end = self.now + seconds
        while True:
            due = [t for t in self.timers if t[0] <= end]
            if not due:
                break
            timer = min(due, key=lambda t: t[0])
            self.now = max(self.now, timer[0])
            timer[0] = timer[1](self.now)
        self.now = end


class Heater:
    def __init__(self):
        self.target_temp = 0.

    def set_temp(self, degrees):
        self.target_temp = degrees


class World:
    def __init__(self):
        self.reactor = Reactor()
        self.heater = Heater()
        self.handlers = {}
        self.stats = {'state': 'standby'}
        self.paused = False
        self.attachment = {'state': 'attached', 'head': 'h2'}
        self.recovery = {'calibration_active': False, 'homing': False}
        self.objects = {
            'gcode': SimpleNamespace(register_command=lambda name, fn, desc=None: self.handlers.__setitem__(name, fn)),
            'heaters': SimpleNamespace(lookup_heater=lambda name: self.heater if name == 'extruder2' else None),
            'extruder2': SimpleNamespace(get_status=lambda now: {'target': self.heater.target_temp}),
            'print_stats': SimpleNamespace(get_status=lambda now: dict(self.stats)),
            'pause_resume': SimpleNamespace(get_status=lambda now: {'is_paused': self.paused}),
            'wmp_recovery': SimpleNamespace(get_status=lambda now: self.recovery),
        }
        printer = SimpleNamespace(lookup_object=lambda name, default=None: self.objects.get(name, default),
                                  get_reactor=lambda: self.reactor,
                                  register_event_handler=lambda *args: None)
        self.material = SimpleNamespace(printer=printer, toolhead_operation={},
                                        filament_operation={'id': 'unload-1', 'state': 'running',
                                                            'action': 'unload', 'head': 'h2'},
                                        _attachment=lambda now: dict(self.attachment))
        self.hold = wmp_unload_hold.UnloadHold(self.material)
        self.hold.handle_ready()

    def start(self):
        self.heater.set_temp(215.)
        self.hold.start('h2', 'extruder2', 215.)
        self.material.filament_operation['state'] = 'complete'

    def status(self):
        return self.hold.status(self.reactor.now)


@pytest.fixture
def world():
    return World()


def test_hold_keeps_the_heater_on_and_offers_load_for_three_minutes(world):
    world.start()
    world.reactor.advance(10)
    status = world.status()
    assert status == {'active': True, 'head': 'h2', 'target': 215., 'remaining_s': 170.,
                      'offer': 'load', 'ended': ''}
    assert world.heater.target_temp == 215.
    world.reactor.advance(171)
    assert world.heater.target_temp == 0.
    assert world.status() == {'active': False, 'head': 'h2', 'target': 215., 'remaining_s': 0.,
                              'offer': '', 'ended': 'timeout'}


def test_done_turns_the_heater_off(world):
    world.start()
    world.handlers['WMP_UNLOAD_HOLD_END'](SimpleNamespace(respond_info=lambda text: None))
    assert world.heater.target_temp == 0. and world.status()['ended'] == 'done'


def change(world, kind):
    if kind == 'printing':
        world.stats['state'] = 'printing'
    elif kind == 'paused':
        world.paused = True
    elif kind == 'head_change':
        world.attachment = {'state': 'attached', 'head': 'h1'}
    elif kind == 'unmounted':
        world.attachment = {'state': 'empty', 'head': ''}
    elif kind == 'toolhead':
        world.material.toolhead_operation = {'state': 'running'}
    elif kind == 'other_unload':
        world.material.filament_operation = {'id': 'u2', 'state': 'running', 'action': 'unload', 'head': 'h1'}
    elif kind == 'load_other_head':
        world.material.filament_operation = {'id': 'l2', 'state': 'pending', 'action': 'load', 'head': 'h0'}
    elif kind == 'calibration':
        world.recovery['calibration_active'] = True
    elif kind == 'homing':
        world.recovery['homing'] = True
    elif kind == 'openace':
        world.objects['openace'] = SimpleNamespace(get_status=lambda now: {'operation': {'kind': 'select'}})


@pytest.mark.parametrize('kind', ['printing', 'paused', 'head_change', 'unmounted', 'toolhead', 'other_unload',
                                  'load_other_head', 'calibration', 'homing', 'openace'])
def test_any_other_operation_turns_the_heater_off(world, kind):
    world.start()
    world.reactor.advance(5)
    change(world, kind)
    world.reactor.advance(.6)
    assert world.heater.target_temp == 0.
    assert world.status()['active'] is False and world.status()['ended'] == wmp_unload_hold.REASONS[kind]


def test_a_load_of_the_same_head_takes_the_hot_nozzle_over(world):
    world.start()
    world.material.filament_operation = {'id': 'load-1', 'state': 'running', 'action': 'load', 'head': 'h2'}
    world.reactor.advance(.6)
    assert world.heater.target_temp == 215.
    assert world.status()['active'] is False and world.status()['ended'] == 'load'


def test_a_changed_heater_target_is_left_to_whoever_set_it(world):
    world.start()
    world.heater.set_temp(240.)
    world.reactor.advance(.6)
    assert world.heater.target_temp == 240. and world.status()['ended'] == 'heater changed'


def test_the_unload_that_started_the_hold_does_not_end_it(world):
    world.heater.set_temp(215.)
    world.hold.start('h2', 'extruder2', 215.)     # the Unload is still running when it hands over
    world.reactor.advance(.6)
    assert world.status()['active'] is True and world.heater.target_temp == 215.


def test_a_new_hold_replaces_the_old_one(world):
    world.start()
    world.reactor.advance(100)
    world.hold.start('h2', 'extruder2', 215.)
    assert world.status()['remaining_s'] == 180.


def test_an_error_in_the_watch_turns_the_heater_off(world, caplog):
    world.start()
    world.objects['print_stats'] = SimpleNamespace(get_status=lambda now: (_ for _ in ()).throw(RuntimeError('x')))
    world.reactor.advance(.6)
    assert world.heater.target_temp == 0. and world.status()['ended'] == 'error'


@pytest.mark.parametrize('plan,action,heats,expected', [
    ({'service': {}}, 'unload', True, True),
    ({'service': {}}, 'load', True, False),
    ({'service': {}, 'pause_origin': {'id': 'p'}}, 'unload', True, False),
    ({'paused_direct': True}, 'unload', True, False),
    ({'service': {'return_head': 1}}, 'unload', True, False),
    ({}, 'unload', False, False),
])
def test_only_an_idle_hand_fed_unload_holds(world, plan, action, heats, expected):
    assert world.hold.eligible(action, plan, heats) is expected


def test_status_without_a_hold_module():
    assert wmp_unload_hold.status_of(SimpleNamespace()) == {
        'active': False, 'head': '', 'target': 0., 'remaining_s': 0., 'offer': '', 'ended': ''}


def test_wm_material_builds_the_hold_and_publishes_it():
    from pathlib import Path
    here = Path(__file__).resolve().parent
    assert 'self._unload_hold = wmp_unload_hold.UnloadHold(self)' in (here / 'wm_material.py').read_text()
    assert '"unload_hold": wmp_unload_hold.status_of(self.material),' in (here / 'wmp_material_status.py').read_text()
    assert "changes['unload_hold'] = wmp_unload_hold.status_of(m)" in (here / 'wmp_screen_features.py').read_text()
