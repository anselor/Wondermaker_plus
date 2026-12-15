"""ATTENTION-ALERTS (owner, 2026-12-06): when WM+ waits on the user, flash the
case light and the waiting head's LED and give the head a short shake.

Any user action ends the alert: a door edge, a screen tap (wmp/attention/ack),
filament pushed into any head, or the awaited action itself (the wait ends).
A wait still active 5 minutes after an ack alerts again. The shake runs only
when X and Y are homed, a head is mounted and locked, nothing is moving, and no
print is running or paused; it plays two short 34 Hz bursts at no more than
the shake ceiling (12000 mm/s^2, owner 2026-12-09), restores the acceleration
and cruise ratio, and returns to where it started.
"""
import contextlib
import logging
from types import SimpleNamespace

import pytest

import wmp_attention


class Mutex:
    def __init__(self):
        self.locked = False

    def test(self):
        return self.locked

    def __enter__(self):
        self.locked = True

    def __exit__(self, *args):
        self.locked = False


class Reactor:
    NOW = 0.
    NEVER = float('inf')

    def __init__(self):
        self.now = 100.
        self.timers = []

    def monotonic(self):
        return self.now

    def register_timer(self, callback, waketime=NEVER):
        timer = [waketime, callback, False]
        self.timers.append(timer)
        return timer

    def update_timer(self, timer, waketime):
        timer[0] = waketime

    def register_callback(self, callback, waketime=NOW):
        self.timers.append([max(waketime, self.now), callback, True])

    def advance(self, seconds):
        end = self.now + seconds
        while True:
            due = sorted((t for t in self.timers if t[0] <= end), key=lambda t: t[0])
            if not due:
                break
            timer = due[0]
            self.now = max(self.now, timer[0])
            if timer[2]:
                self.timers.remove(timer)
                timer[1](self.now)
            else:
                timer[0] = timer[1](self.now)
        self.now = end


class Led:
    def __init__(self):
        self.led_state = [(0., 0., 1., 0.)]
        self.sent = []

    def set_color(self, index, color):
        self.led_state = [color]

    def check_transmit(self, print_time):
        self.sent.append(self.led_state[0])

    def get_status(self, eventtime=None):
        return {'color_data': list(self.led_state)}


class World:
    def __init__(self):
        self.reactor = Reactor()
        self.mutex = Mutex()
        self.scripts = []
        self.saved = {}
        self.handlers = {}
        self.endpoints = {}
        self.light = []
        self.stats = {'state': 'standby'}
        self.paused = False
        self.recovery = {'calibration_active': False, 'calibration_attempt': {}, 'nozzle_scrub': {'phase': 'idle'},
                         'homing': False, 'bed_clearance': {}, 'platform_stall_recovery_pending': False}
        self.toolhead = {'homed_axes': 'xyz', 'position': [150., 150., 10., 0.],
                         'axis_minimum': [-15., 0., 0., 0.], 'axis_maximum': [300., 300., 300., 0.],
                         'max_accel': 5000., 'minimum_cruise_ratio': .5}
        self.attachment = {'state': 'attached', 'head': 'h1'}
        self.sensors = [SimpleNamespace(detected=False) for _ in range(4)]
        self.doors = ['RELEASED', 'RELEASED']
        self.leds = [Led() for _ in range(4)]
        gcode = SimpleNamespace(run_script_from_command=self.run, get_mutex=lambda: self.mutex,
                                register_command=lambda name, fn, desc=None: self.handlers.__setitem__(name, fn),
                                respond_info=lambda *a, **k: None)
        self.objects = {
            'gcode': gcode,
            'webhooks': SimpleNamespace(register_endpoint=lambda path, fn: self.endpoints.__setitem__(path, fn)),
            'print_stats': SimpleNamespace(get_status=lambda now: dict(self.stats)),
            'pause_resume': SimpleNamespace(get_status=lambda now: {'is_paused': self.paused}),
            'toolhead': SimpleNamespace(get_status=lambda now: dict(self.toolhead)),
            'configfile': SimpleNamespace(get_status=lambda now: {'settings': {'printer': {'max_accel': 5000.}}}),
            'save_variables': SimpleNamespace(get_status=lambda now: {'variables': dict(self.saved)}),
            'wmp_recovery': SimpleNamespace(get_status=lambda now: self.recovery),
            'wmp_case_light': SimpleNamespace(request_attention=lambda owner: self.light.append(('on', owner)),
                                              release_attention=lambda owner: self.light.append(('off', owner))),
        }
        for index in range(4):
            self.objects['filament_switch_sensor filament%d' % index] = SimpleNamespace(
                get_status=lambda now, i=index: {'filament_detected': self.sensors[i].detected})
            self.objects['neopixel T%d_RGB' % index] = SimpleNamespace(led_helper=self.leds[index])
        for index in (1, 2):
            self.objects['gcode_button Door_button%d' % index] = SimpleNamespace(
                get_status=lambda now=None, i=index: {'state': self.doors[i - 1]})
        added = {}
        printer = SimpleNamespace(lookup_object=lambda name, default=None: self.objects.get(name, default),
                                  get_reactor=lambda: self.reactor,
                                  register_event_handler=lambda *args: None,
                                  add_object=lambda name, obj: added.__setitem__(name, obj))
        self.material = SimpleNamespace(printer=printer, filament_operation={}, toolhead_operation={},
                                        _pause_origin=None, _toolchange_pause=None,
                                        _attachment=lambda now: dict(self.attachment))
        self.attention = wmp_attention.Attention(self.material)
        assert added == {'wmp_attention': self.attention}
        self.attention.handle_ready()

    def run(self, script):
        for line in script.splitlines():
            self.scripts.append(line)
            if line.startswith('SAVE_VARIABLE VARIABLE=wmp_attention_shake_strength'):
                self.saved['wmp_attention_shake_strength'] = line.rsplit('=', 1)[1].strip('"')
            elif line.startswith('SAVE_VARIABLE VARIABLE=wmp_attention_shake'):
                self.saved['wmp_attention_shake'] = int(line.rsplit('=', 1)[1]) == 1
            if line == 'G1 X-0.5407 F12000' and getattr(self, 'fail_moves', False):
                raise RuntimeError('move refused')

    def tick(self, seconds=.6):
        self.reactor.advance(seconds)

    def status(self):
        return self.attention.get_status(self.reactor.now)

    def ack(self):
        sent = []
        self.endpoints['wmp/attention/ack'](SimpleNamespace(send=sent.append))
        return sent

    def shakes(self):
        return [line for line in self.scripts if line == 'SAVE_GCODE_STATE NAME=_wmp_attention_shake']

    def insert_wait(self, head=2, phase='inserting', ident='op-1'):
        self.material.filament_operation = {'id': ident, 'state': 'running', 'head': 'h%d' % head, 'phase': phase}


@pytest.fixture
def world():
    return World()


def fmt(value):
    return ('%.4f' % value).rstrip('0').rstrip('.')


ACCEL = {'low': 8000., 'normal': 10000., 'high': 12000.}


def burst(axis, stroke):
    lines = ['G1 %s%s F12000' % (axis, fmt(stroke / 2))]
    for index in range(16):
        lines.append('G1 %s%s%s F12000' % (axis, '-' if index % 2 == 0 else '', fmt(stroke)))
    return lines + ['G1 %s-%s F12000' % (axis, fmt(stroke / 2))]


def shake_lines(axis='X', strength='normal', original=5000., ratio=.5):
    """One shake: two 34 Hz bursts of 16 strokes (d = accel / (16 * 34^2)) with no
    cruise, M400 and a 200 ms dwell between them, input shaping untouched, then
    the limits back."""
    accel = ACCEL[strength]
    stroke = accel / (16 * 34. ** 2)
    return (['M400', 'SAVE_GCODE_STATE NAME=_wmp_attention_shake', 'G91',
             'SET_VELOCITY_LIMIT ACCEL=%g MINIMUM_CRUISE_RATIO=0' % accel]
            + burst(axis, stroke) + ['M400', 'G4 P200'] + burst(axis, stroke) + ['M400',
             'SET_VELOCITY_LIMIT ACCEL=%g MINIMUM_CRUISE_RATIO=%g' % (original, ratio),
             'RESTORE_GCODE_STATE NAME=_wmp_attention_shake MOVE=0'])


def calibration_wait(world):
    world.recovery['calibration_attempt'] = {'state': 'pending', 'request': 'r1'}
    world.tick(10.6)


def test_shake_pattern_is_the_owners_choice():
    """Owner, 2026-12-09, by ear: 34 Hz (45 Hz shook the whole printer), two
    0.25 s bursts 0.2 s apart, accel 8000 / 10000 / 12000 for low / normal / high."""
    assert {name: profile['accel'] for name, profile in wmp_attention.STRENGTHS.items()} == ACCEL
    assert wmp_attention.SHAKE_HZ == 34. and wmp_attention.SHAKE_HZ < 42
    assert (wmp_attention.SHAKE_BURSTS, wmp_attention.SHAKE_BURST_S, wmp_attention.SHAKE_GAP_S) == (2, .25, .2)
    assert wmp_attention.DEFAULT_STRENGTH == 'normal' and wmp_attention.SHAKE_ACCEL_CEILING == 12000.
    assert max(ACCEL.values()) <= wmp_attention.SHAKE_ACCEL_CEILING
    half, strokes = wmp_attention.shake_profile('normal')
    assert fmt(2 * half) == '0.5407' and strokes == 16             # +-0.27 mm


def test_the_whole_pattern_fits_in_one_alert_cycle():
    strokes = wmp_attention.shake_profile('high')[1]
    burst_s = strokes / (2 * wmp_attention.SHAKE_HZ)
    total = wmp_attention.SHAKE_BURSTS * burst_s + (wmp_attention.SHAKE_BURSTS - 1) * wmp_attention.SHAKE_GAP_S
    assert burst_s <= wmp_attention.SHAKE_BURST_S and total < wmp_attention.SHAKE_PERIOD_S


@pytest.mark.parametrize('strength', ['low', 'normal', 'high'])
def test_every_burst_and_gap_is_at_the_start_position(world, strength):
    world.saved['wmp_attention_shake_strength'] = strength
    calibration_wait(world)
    position = 0.
    for line in world.scripts:
        if line.startswith('G1 X'):
            position += float(line.split()[1][1:])
        elif line == 'G4 P200' or line.startswith('RESTORE_GCODE_STATE'):
            assert abs(position) < 1e-9, line
    assert world.scripts.count('G4 P200') == 1


@pytest.mark.parametrize('strength', ['low', 'normal', 'high'])
def test_shake_strengths(world, strength):
    if strength != 'normal':
        world.saved['wmp_attention_shake_strength'] = strength
    calibration_wait(world)
    assert world.scripts == shake_lines('X', strength)


def test_shake_restores_the_acceleration_and_cruise_ratio_it_found(world):
    world.toolhead.update(max_accel=20000., minimum_cruise_ratio=.25)
    calibration_wait(world)
    assert world.scripts == shake_lines('X', original=20000., ratio=.25)


def test_limits_come_back_when_a_move_fails(world):
    world.fail_moves = True
    calibration_wait(world)
    assert world.scripts[-2:] == ['SET_VELOCITY_LIMIT ACCEL=5000 MINIMUM_CRUISE_RATIO=0.5',
                                  'RESTORE_GCODE_STATE NAME=_wmp_attention_shake MOVE=0']
    assert 'G1 X0.5407 F12000' not in world.scripts                # stopped at the failure


def test_unknown_cruise_ratio_refuses_the_shake(world):
    del world.toolhead['minimum_cruise_ratio']
    assert world.attention.shake_refusal(world.reactor.now) == 'the acceleration limit is unknown'


def strength_command(**params):
    return SimpleNamespace(get=lambda name, default=None: params.get(name, default),
                           get_int=lambda name, default=None, minval=None, maxval=None: int(params.get(name, default)),
                           respond_info=lambda msg: None, error=lambda message: ValueError(message))


def test_strength_setting_is_saved_and_reported(world):
    assert world.status()['shake_strength'] == 'normal'
    world.handlers['SET_ATTENTION_SHAKE'](strength_command(STRENGTH='HIGH'))
    assert 'SAVE_VARIABLE VARIABLE=wmp_attention_shake_strength VALUE="high"' in world.scripts
    assert world.status()['shake_strength'] == 'high' and world.status()['shake'] is True
    with pytest.raises(ValueError, match='^STRENGTH must be low, normal or high.$'):
        world.handlers['SET_ATTENTION_SHAKE'](strength_command(STRENGTH='loud'))
    with pytest.raises(ValueError, match='^Use ENABLE=0\\|1 or STRENGTH=low\\|normal\\|high.$'):
        world.handlers['SET_ATTENTION_SHAKE'](strength_command())


def test_an_unknown_saved_strength_reads_as_normal(world):
    world.saved['wmp_attention_shake_strength'] = 'turbo'
    assert world.status()['shake_strength'] == 'normal'


# --- waits and signals -------------------------------------------------------

def test_no_wait_no_signal(world):
    world.tick(5)
    assert world.status() == {'active': False, 'owners': [], 'waits': [], 'shake': True, 'shake_strength': 'normal'}
    assert world.light == [] and world.scripts == []


def test_hand_fed_insert_wait_flashes_light_and_head_led_then_ends_on_insert(world):
    world.insert_wait(head=2)
    world.tick()
    assert world.status()['active'] is True and world.status()['owners'] == ['filament:h2']
    assert world.light == [('on', 'wmp_attention')]
    world.tick(1.0)
    assert wmp_attention.FLASH in world.leds[2].sent and world.leds[0].sent == []
    # The awaited action: filament arrives, the Load moves on.
    world.sensors[2].detected = True
    world.material.filament_operation['phase'] = 'feeding'
    world.tick()
    assert world.status()['active'] is False
    assert world.light[-1] == ('off', 'wmp_attention')
    assert world.leds[2].led_state == [wmp_attention.PRESENT]   # vendor colour: filament present


def test_unload_remove_wait_alerts(world):
    world.insert_wait(head=1, phase='removing')
    world.tick()
    assert world.status()['owners'] == ['filament:h1']


@pytest.mark.parametrize('action', ['tap', 'door_open', 'door_close', 'insert_other_head'])
def test_any_user_action_ends_the_alert_but_not_the_wait(world, action):
    world.doors[0] = 'PRESSED' if action == 'door_close' else 'RELEASED'
    world.attention.handle_ready()
    world.insert_wait(head=2)
    world.tick()
    assert world.status()['active'] is True
    if action == 'tap':
        assert world.ack() == [{'state': 'ok'}]
    elif action == 'door_open':
        world.doors[0] = 'PRESSED'
    elif action == 'door_close':
        world.doors[0] = 'RELEASED'
    else:
        world.sensors[3].detected = True
    world.tick()
    status = world.status()
    assert status['active'] is False and status['waits'] == ['filament:h2']
    assert world.light[-1] == ('off', 'wmp_attention')


def test_an_acked_wait_alerts_again_every_five_minutes(world):
    world.insert_wait(head=2)
    world.tick()
    world.ack()
    world.tick(299)
    assert world.status()['active'] is False
    world.tick(2)
    assert world.status()['active'] is True
    world.ack()
    world.tick(200)
    world.ack()                   # a new ack restarts the five minutes
    world.tick(200)
    assert world.status()['active'] is False
    world.tick(101)
    assert world.status()['active'] is True


def test_a_new_wait_alerts_even_after_an_ack_of_the_last_one(world):
    world.insert_wait(head=2, ident='op-1')
    world.tick()
    world.ack()
    world.insert_wait(head=2, ident='op-2')
    world.tick()
    assert world.status()['active'] is True


def paused(world, **origin):
    world.stats['state'] = 'paused'
    world.paused = True
    world.material._pause_origin = dict({'id': 'p1', 'head': 'h1'}, **origin)


def test_m600_pause_alerts_on_the_paused_head(world):
    paused(world, filament_change=True)
    world.tick(1.2)
    assert world.status()['owners'] == ['pause']
    assert wmp_attention.FLASH in world.leds[1].sent


def test_runout_pause_alerts_while_the_paused_head_is_empty(world):
    paused(world)
    world.tick()
    assert world.status()['owners'] == ['pause']


def test_a_pause_the_user_asked_for_does_not_alert(world):
    paused(world)
    world.sensors[1].detected = True
    world.tick()
    assert world.status()['waits'] == []


def test_toolchange_fault_pause_alerts(world):
    world.stats['state'] = 'paused'
    world.paused = True
    world.material._toolchange_pause = {'id': 't1', 'head': 'h3'}
    world.tick()
    assert world.status()['owners'] == ['pause']


def test_openace_attention_is_mirrored(world):
    ui = {'attention': {'message': 'Head 2 jammed'}}
    world.objects['openace_ui'] = SimpleNamespace(get_status=lambda now: ui)
    world.tick()
    assert world.status()['owners'] == ['openace']
    ui['attention'] = None
    world.tick()
    assert world.status()['waits'] == []


def test_calibration_waiting_for_review_alerts_after_a_short_settle(world):
    world.recovery['calibration_attempt'] = {'state': 'pending', 'request': 'r1', 'next': 5}
    world.tick(5)
    assert world.status()['waits'] == []
    world.tick(6)
    assert world.status()['owners'] == ['calibration']


def test_calibration_running_is_not_a_wait(world):
    world.recovery.update(calibration_active=True, calibration_attempt={'state': 'pending', 'request': 'r1'})
    world.tick(20)
    assert world.status()['waits'] == []


@pytest.mark.parametrize('recovery', [dict(platform_stall_recovery_pending=True),
                                      dict(bed_clearance={'state': 'blocked', 'ticket': 'k'})])
def test_bed_clearance_waiting_on_the_user_alerts(world, recovery):
    world.recovery.update(recovery)
    world.tick()
    assert world.status()['owners'] == ['clearance']


def test_scrub_prompt_requests_through_the_coordinator(world):
    world.attention.set_external('scrub', True, head=0)
    world.tick(1.2)
    assert world.status()['owners'] == ['scrub'] and wmp_attention.FLASH in world.leds[0].sent
    world.attention.set_external('scrub', False)
    world.tick()
    assert world.status()['waits'] == []


def test_alert_end_restores_the_vendor_colour_from_the_sensor(world):
    world.insert_wait(head=2)
    world.tick(1.0)
    world.material.filament_operation['phase'] = 'feeding'    # sensor still reads empty
    world.tick()
    assert world.leds[2].led_state == [wmp_attention.ABSENT]


def openace_busy(world, operation=None, busy=None):
    world.objects['openace'] = SimpleNamespace(get_status=lambda now: {'operation': operation})
    world.objects['openace_ui'] = SimpleNamespace(get_status=lambda now: {'busy': busy, 'attention': None})


@pytest.mark.parametrize('field', ['operation', 'busy'])
def test_openace_taking_the_head_leds_mid_flash_stops_our_flash_at_once(world, field):
    """openACE drives T<N>_RGB while its operation or busy is set: hand the LED over."""
    openace_busy(world)
    world.insert_wait(head=2)
    world.tick(1.0)
    assert wmp_attention.FLASH in world.leds[2].sent
    openace_busy(world, **{field: {'kind': 'select'} if field == 'operation' else 'load'})
    world.leds[2].led_state = [(0., 0., 1., 0.)]               # openACE's own colour
    sent = len(world.leds[2].sent)
    world.tick(2.0)
    assert world.leds[2].sent[sent:] == [] and world.leds[2].led_state == [(0., 0., 1., 0.)]
    assert world.status()['active'] is True                    # the case light still alerts
    world.material.filament_operation['phase'] = 'feeding'
    world.tick()
    assert world.leds[2].sent[sent:] == []                     # the end leaves openACE's LED alone


def test_no_flash_starts_while_openace_is_busy(world):
    openace_busy(world, busy='load')
    world.insert_wait(head=1)
    world.tick(2.0)
    assert world.leds[1].sent == []


# --- shake -----------------------------------------------------------------

def test_shake_repeats_with_the_light_cycle_until_the_alert_is_stopped(world, caplog):
    """Owner, 2026-12-08: the shake repeats like the case-light flash until an ack or the wait ends."""
    caplog.set_level(logging.INFO)
    assert wmp_attention.SHAKE_PERIOD_S == 2.5      # one case-light pattern cycle
    world.recovery['calibration_attempt'] = {'state': 'pending', 'request': 'r1'}
    world.tick(10.6)                                 # the calibration wait starts alerting
    assert len(world.shakes()) == 1
    world.tick(2.5)
    assert len(world.shakes()) == 2
    world.tick(5.0)
    assert len(world.shakes()) == 4
    world.ack()
    world.tick(60)
    assert len(world.shakes()) == 4                  # stopped by the ack
    world.tick(241)                                  # re-alert after 5 minutes
    assert len(world.shakes()) == 5
    world.tick(2.5)
    assert len(world.shakes()) == 6
    world.recovery['calibration_attempt'] = {}        # the wait ends
    world.tick(10)
    assert len(world.shakes()) == 6
    assert 'Attention shake' in caplog.text


def test_shake_in_a_hand_fed_wait_runs_inside_the_load(world):
    world.mutex.locked = True           # the Load holds the G-code mutex while it waits
    world.insert_wait(head=1)
    world.tick()
    assert world.scripts == []
    world.attention.in_wait()
    assert world.scripts == shake_lines('X')
    world.attention.in_wait()
    assert len(world.shakes()) == 1


def test_shakes_missed_while_gcode_is_busy_are_not_made_up(world):
    world.mutex.locked = True
    world.recovery['calibration_attempt'] = {'state': 'pending', 'request': 'r1'}
    world.tick(22)
    assert world.scripts == []
    world.mutex.locked = False
    world.tick(2.5)
    assert 1 <= len(world.shakes()) <= 2              # the current cycle at most, no backlog


def test_shake_uses_y_when_x_has_no_margin(world):
    world.toolhead['position'] = [-14., 285., 10., 0.]
    world.recovery['calibration_attempt'] = {'state': 'pending', 'request': 'r1'}
    world.tick(12)
    assert world.scripts == shake_lines('Y')


def refuse(world, kind):
    if kind == 'setting_off':
        world.saved['wmp_attention_shake'] = False
    elif kind == 'printing':
        world.stats['state'] = 'printing'
    elif kind == 'unhomed':
        world.toolhead['homed_axes'] = 'z'
    elif kind == 'y_unhomed':
        world.toolhead['homed_axes'] = 'x'
    elif kind == 'no_head':
        world.attachment = {'state': 'empty', 'head': ''}
    elif kind == 'unlocked':
        world.attachment = {'state': 'unknown', 'head': ''}
    elif kind == 'toolhead_operation':
        world.material.toolhead_operation = {'state': 'running'}
    elif kind == 'filament_moving':
        world.material.filament_operation = {'state': 'running', 'phase': 'feeding', 'head': 'h1'}
    elif kind == 'homing':
        world.recovery['homing'] = True
    elif kind == 'calibration_moving':
        world.recovery['calibration_active'] = True
    elif kind == 'scrub_moving':
        world.recovery['nozzle_scrub'] = {'phase': 'positioning'}
    elif kind == 'openace':
        world.objects['openace'] = SimpleNamespace(get_status=lambda now: {'operation': {'kind': 'select'}})
    elif kind == 'no_margin':
        world.toolhead['position'] = [-14.5, 299.5, 10., 0.]
    elif kind == 'busy_gcode':
        world.mutex.locked = True


@pytest.mark.parametrize('kind', ['setting_off', 'printing', 'unhomed', 'y_unhomed', 'no_head', 'unlocked',
                                  'toolhead_operation', 'filament_moving', 'homing', 'calibration_moving',
                                  'scrub_moving', 'openace', 'no_margin', 'busy_gcode'])
def test_shake_refuses_in_every_disallowed_state(world, kind):
    refuse(world, kind)
    assert world.attention.shake_refusal(world.reactor.now, inline=False) is not None
    world.attention.set_external('scrub', True, head=1)
    world.tick(2)
    assert world.status()['active'] is True     # the light and LED still alert
    assert world.shakes() == [] and 'G91' not in world.scripts


def test_shake_refuses_while_paused_even_on_a_pause_alert(world):
    paused(world, filament_change=True)
    world.tick(2)
    assert world.status()['active'] is True and world.scripts == []
    assert world.attention.shake_refusal(world.reactor.now, inline=False) is not None


def test_shake_setting_is_saved_and_on_by_default(world):
    assert world.status()['shake'] is True
    world.handlers['SET_ATTENTION_SHAKE'](strength_command(ENABLE=0))
    assert 'SAVE_VARIABLE VARIABLE=wmp_attention_shake VALUE=0' in world.scripts
    assert world.status()['shake'] is False


def test_attention_screen_status_without_the_coordinator():
    assert wmp_attention.status_of(SimpleNamespace(lookup_object=lambda name, default=None: default)) == {
        'active': False, 'owners': [], 'waits': [], 'shake': False, 'shake_strength': 'normal'}


def test_wm_material_constructs_the_coordinator():
    from pathlib import Path
    source = (Path(__file__).resolve().parent / 'wm_material.py').read_text()
    assert 'self._attention = wmp_attention.Attention(self)' in source


@pytest.mark.parametrize('name', ['wmp_screen_features.py', 'wm_material.py', 'wmp_material_status.py'])
def test_package_and_flat_imports_name_the_same_modules(name):
    """On the printer the package branch runs; both branches must import wmp_attention alike."""
    import ast
    from pathlib import Path
    tree = ast.parse((Path(__file__).resolve().parent / name).read_text())
    for node in tree.body:
        if isinstance(node, ast.Try) and node.handlers:
            def names(body):
                found = set()
                for item in body:
                    if isinstance(item, (ast.Import, ast.ImportFrom)):
                        found.update(alias.asname or alias.name for alias in item.names)
                return found
            package, flat = names(node.body), names(node.handlers[0].body)
            assert package == flat, (name, package ^ flat)


@pytest.mark.parametrize('module', ['wmp_screen_features', 'wm_material', 'wmp_attention', 'wmp_unload_hold'])
def test_modules_import_as_a_package_the_way_klippy_loads_extras(tmp_path, module):
    """klippy imports extras as the package ``extras``; the flat fallback must not hide a missing import."""
    import subprocess
    import sys
    from pathlib import Path
    here = Path(__file__).resolve().parent
    package = tmp_path / 'extras'
    package.mkdir()
    (package / '__init__.py').write_text('')
    for source in here.glob('*.py'):
        if not source.name.startswith('test_'):
            (package / source.name).symlink_to(source)
    check = ('import sys; sys.path.insert(0, %r); import importlib; '
             'm = importlib.import_module("extras.%s"); '
             'flat = [n for n in sys.modules if n.startswith("wmp_") or n == "wm_material"]; '
             'assert not flat, flat; '
             'assert getattr(m, "wmp_attention", m).status_of' % (str(tmp_path), module))
    result = subprocess.run([sys.executable, '-I', '-c', check], capture_output=True, text=True)
    assert result.returncode == 0, result.stderr[-2000:]


def test_the_tick_slows_to_one_second_while_printing(world):
    """WM-75: half the status reads while printing; a pause returns to 0.5 s."""
    assert world.attention._tick(world.reactor.now) == pytest.approx(world.reactor.now + .5)
    world.stats['state'] = 'printing'
    assert world.attention._tick(world.reactor.now) == pytest.approx(world.reactor.now + 1.)
    world.stats['state'] = 'paused'
    assert world.attention._tick(world.reactor.now) == pytest.approx(world.reactor.now + .5)
