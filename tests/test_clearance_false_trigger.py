"""Guarded bed-clearance lift: load-cell stops without travel are re-zeroed, not contact."""
from types import SimpleNamespace as NS

import pytest

from test_bottom_z import module


class Lift:
    """A lift from Z=305 with a scripted probe stop per homing move.

    stops: one entry per homing move; None completes the segment, a number
    stops it after that many millimetres.
    """

    def __init__(self, stops, rezero=True, stop_after=None):
        self.stops = list(stops)
        self.events = []
        self.position = [150., 150., 0., 0.]
        self.stop_after = stop_after
        stepper = NS(get_name=lambda: 'stepper_z', is_active_axis=lambda axis: axis == 'z')
        kin = NS(get_steppers=lambda: [stepper], rails=[None, None, NS(get_range=lambda: (-5., 305.))],
                 note_z_not_homed=lambda: self.events.append('unhomed'))
        toolhead = NS(get_kinematics=lambda: kin, wait_moves=lambda: None,
                      get_status=lambda now: {'homed_axes': 'xy'},
                      get_position=lambda: list(self.position),
                      set_position=lambda pos, homing_axes=(): self.position.__setitem__(slice(None), pos),
                      get_last_move_time=lambda: 1.)
        self.probe = NS(multi='OFF', get_steppers=lambda: [stepper],
                        probe_prepare=lambda move: self.events.append('prepare'),
                        probe_finish=lambda move: self.events.append('finish'),
                        query_endstop=lambda t: False,
                        home_start=lambda *a, **kw: None)
        objects = {'toolhead': toolhead, 'probe': NS(mcu_probe=self.probe)}
        self.printer = NS(lookup_object=lambda name, default=None: objects.get(name, default),
                          get_reactor=lambda: NS(monotonic=lambda: 0.),
                          invoke_shutdown=lambda why: self.events.append(('shutdown', why)))
        self.rezero = (lambda: self.events.append('rezero')) if rezero else None
        self.progress = []

    def homing_move(self, printer, endstops):
        lift = self
        endstop = endstops[0][0]

        class Move:
            stepper_positions = []

            def homing_move(self, target, speed, probe_pos=False, check_triggered=True):
                stop = lift.stops.pop(0)
                start = lift.position[2]
                if stop is None:
                    endstop.probe.home_wait = lambda end_time: 0.
                    lift.position[2] = target[2]
                else:
                    endstop.probe.home_wait = lambda end_time: 2.
                    lift.position[2] = start - stop
                    Move.stepper_positions = [NS(stepper_name='stepper_z', start_pos=0,
                                                 trig_pos=-round(stop / .0025))]
                endstop.home_wait(1.)
                lift.events.append(('move', round(start - lift.position[2], 4)))
                return list(lift.position)
        return Move()

    def run(self, lift_mm=25.):
        stops = iter(range(10 ** 6))
        return module.raise_for_clearance(
            self.printer, self.homing_move, clearance_confirmed=True, lift_mm=lift_mm,
            verified_travel_mm=lift_mm,
            stop_requested=lambda: self.stop_after is not None and next(stops) >= self.stop_after,
            report_progress=self.progress.append, rezero=self.rezero)


def test_false_trigger_is_rezeroed_and_the_segment_repeated(caplog):
    lift = Lift([0.0025, None] + [None] * 12)
    with caplog.at_level('INFO'):
        assert lift.run() == 'travel_limit'
    assert lift.progress[-1] == 25. and len(lift.progress) == 13
    first = lift.events.index(('move', 0.0025))
    assert lift.events[first + 1:first + 4] == ['finish', 'prepare', 'rezero']
    assert lift.events.count('rezero') == 1
    assert 'probe stopped segment 1 after 0.0025 mm (attempt 1; steps stepper_z=-1)' in caplog.text


def test_two_repeats_then_probe_unsettled():
    lift = Lift([0., 0.05, 0.0999])
    assert lift.run() == 'probe_unsettled'
    assert lift.events.count('rezero') == 2 and lift.events.count('prepare') == 3
    assert lift.progress == []
    assert lift.events[-1] == 'unhomed'


def test_each_segment_gets_its_own_repeats():
    lift = Lift([None, 0.01, None, 0.02, 0.03, None] + [None] * 10)
    assert lift.run() == 'travel_limit'
    assert lift.events.count('rezero') == 3
    assert lift.progress[:3] == [2., 4., 6.]


@pytest.mark.parametrize('travel', [0.1, 0.5, 1.99])
def test_stop_after_real_travel_is_contact_without_repeat(travel):
    lift = Lift([travel])
    assert lift.run() == 'probe_contact'
    assert 'rezero' not in lift.events


def test_contact_after_a_repeated_false_trigger_is_still_contact():
    lift = Lift([0., 0.4])
    assert lift.run() == 'probe_contact'
    assert lift.events.count('rezero') == 1


def test_without_a_slow_zero_a_false_trigger_ends_unsettled():
    lift = Lift([0.], rezero=False)
    assert lift.run() == 'probe_unsettled'
    assert lift.events.count('prepare') == 1


def test_stop_request_between_repeats_stops_the_lift():
    lift = Lift([0.], stop_after=2)
    assert lift.run() == 'stopped'
    assert lift.events.count(('move', 0.)) == 1 and 'rezero' not in lift.events


def test_unsettled_result_offers_retry_lift_with_its_own_state(monkeypatch):
    results = iter(['probe_unsettled', 'travel_limit'])
    seen = []

    def raise_for_clearance(printer, homing_move, **kwargs):
        seen.append(kwargs['rezero'])
        return next(results)
    monkeypatch.setattr(module, 'raise_for_clearance', raise_for_clearance)
    extra, objects, th = unhomed_extra()
    objects['gcode_macro _LEVELING_TRIGGER_S'] = object()
    extra.clearance = dict(ticket='t', sequence=0, state='blocked', origin='platform_stall',
                           raised_mm=0., target_mm=0.)
    gcmd = NS(error=ValueError, get_float=lambda key, minval=None: minval)
    extra.cmd_raise_clearance(gcmd)
    assert extra.clearance['state'] == 'probe_unsettled'
    seen[0]()
    assert ('script', '_LEVELING_TRIGGER_S') in extra._calls
    extra.cmd_raise_clearance(gcmd)  # RETRY LIFT
    assert extra.clearance['state'] == 'clear'


def test_rezero_is_unavailable_without_the_vendor_macro():
    extra, objects, th = unhomed_extra()
    assert extra._clearance_rezero() is None


def unhomed_extra():
    from test_bottom_z import harness
    extra, gcmd, calls, objects, events, callbacks, th, settings = harness()
    extra._calls = calls
    objects['virtual_sdcard'] = NS(get_status=lambda now: {'is_active': False})
    objects['wm_material'] = NS(_material_operation_active=lambda kind: False,
                                _attachment=lambda now: {'state': 'attached', 'head': 'h0'})
    settings['bed_mesh'] = {'mesh_min': [10., 10.], 'mesh_max': [290., 290.]}
    extra.printer.is_shutdown = lambda: False
    extra.calibration.active = False
    extra.calibration.probe_editor.busy = lambda: False
    toolhead = objects['toolhead']
    toolhead.get_kinematics = lambda: NS(rails=[None, None, NS(get_range=lambda: (-5., 305.))])
    toolhead.manual_move = lambda pos, speed: None
    objects['homing'] = NS(cmd_G28=lambda gcmd: None)
    objects['homing'].cmd_G28.__globals__['HomingMove'] = object()
    extra.xy_homing = NS(cmd_home=lambda gcmd, extra_guard=None: th.update(homed_axes='xy'))
    return extra, objects, th
