"""AUTO-PRELOAD (owner, 2026-12-06): an empty hand-fed head grips inserted
filament, Release lets it go, and one Load loads every held head in turn.

Grip is FORCE_MOVE 15 mm at 10 mm/s on the head's own extruder stepper, cold,
docked or mounted. Release backs out the same 15 mm and turns that motor off.
A grip never times out. Load runs the mounted head first, then head order:
standalone heads through the existing hand-fed Load, openACE external heads
through OPENACE_LOAD_DIRECT ... GRIPPED=15 ORIGIN=preload, only when openACE
publishes the "preload" feature.
"""
import contextlib
from types import SimpleNamespace

import pytest

import wmp_preload


class Command:
    def __init__(self, **params):
        self.params = {key: str(value) for key, value in params.items()}
        self.messages = []

    def get(self, key, default=None):
        return self.params.get(key, default)

    def get_int(self, key, default=None, minval=None, maxval=None):
        if key not in self.params:
            if default is None:
                raise ValueError('missing ' + key)
            return default
        value = int(self.params[key])
        if (minval is not None and value < minval) or (maxval is not None and value > maxval):
            raise ValueError('range')
        return value

    def error(self, message):
        return ValueError(message)

    def respond_info(self, message):
        self.messages.append(message)

    def get_command_parameters(self):
        return dict(self.params)


class Reactor:
    NOW = 0.
    NEVER = float('inf')

    def __init__(self, world):
        self.world = world
        self.now = 10.
        self.timers = []

    def monotonic(self):
        return self.now

    def register_callback(self, callback, waketime=NOW):
        self.timers.append([max(waketime, self.now) if waketime else self.now, callback, True])

    def register_timer(self, callback, waketime=NEVER):
        timer = [waketime, callback, False]
        self.timers.append(timer)
        return timer

    def update_timer(self, timer, waketime):
        timer[0] = waketime

    def unregister_timer(self, timer):
        if timer in self.timers:
            self.timers.remove(timer)

    def pause(self, waketime):
        self.now = max(self.now, waketime)
        self.world.on_pause()
        return self.now

    def advance(self, seconds):
        """Run every timer and callback due within ``seconds``."""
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
        self.now = max(self.now, end)


class Gcode:
    def __init__(self, world):
        self.world = world
        self.scripts = []
        self.messages = []
        self.handlers = {}
        self.commands = {'FORCE_MOVE': {}, 'SET_STEPPER_ENABLE': {}}

    def register_command(self, name, handler, desc=None):
        self.handlers[name] = handler

    def run_script_from_command(self, script):
        for line in script.splitlines():
            self.scripts.append(line)
            self.world.on_script(line)

    def respond_info(self, message, log=True):
        self.messages.append(message)

    def get_mutex(self):
        return contextlib.nullcontext()

    def create_gcode_command(self, command, commandline, params):
        return Command(**params)

    def get_status(self, eventtime=None):
        return {'commands': self.commands}


class Sensor:
    def __init__(self, detected=False):
        self.detected = detected

    def get_status(self, eventtime):
        return {'filament_detected': self.detected, 'enabled': True}


class World:
    """A printer, the parts of wm_material that preload uses, and an openACE."""

    def __init__(self):
        self.reactor = Reactor(self)
        self.gcode = Gcode(self)
        self.sensors = [Sensor() for _ in range(4)]
        self.objects = {'gcode': self.gcode}
        for index, sensor in enumerate(self.sensors):
            self.objects['filament_switch_sensor filament%d' % index] = sensor
        self.recovery = {'calibration_active': False, 'calibration_attempt': {}, 'nozzle_scrub': {'phase': 'idle'}}
        self.objects['wmp_recovery'] = SimpleNamespace(get_status=lambda now: self.recovery)
        self.idle = True
        self.paused_head = None
        self.loaded = {}
        self.mounted = 'h1'
        self.sequence = []          # WMP_FILAMENT_SEQUENCE heads, in order
        self.outcomes = {}          # head -> (state, phase, message, cancelled)
        self.running = None
        printer = SimpleNamespace(lookup_object=lambda name, default=None: self.objects.get(name, default),
                                  get_reactor=lambda: self.reactor,
                                  register_event_handler=lambda *args: None)
        self.material = SimpleNamespace(
            printer=printer, filament_operation={}, toolhead_operation={},
            _filament_state=lambda: SimpleNamespace(_load_filament_flags=lambda: dict(self.loaded)),
            _attachment=lambda now: {'state': 'attached', 'head': self.mounted},
            _idle_for_filament_settings=lambda now: self.idle,
            _paused_filament_origin=self.paused_origin,
            cmd_FILAMENT_SEQUENCE=self.filament_sequence)
        self.preload = wmp_preload.Preload(self.material)
        self.preload.handle_ready()

    def paused_origin(self, head, now):
        if self.paused_head is None:
            raise ValueError('Wait for the print to finish pausing.')
        return {'head': self.paused_head}

    # Existing hand-fed Load: accepted at once, finishes while preload waits.
    def filament_sequence(self, gcmd):
        head = int(gcmd.get('HEAD'))
        self.sequence.append(head)
        state, phase, message, cancelled = self.outcomes.get(head, ('complete', 'finishing', 'Filament loaded.', False))
        operation = {'id': gcmd.get('ID'), 'head': 'h%d' % head, 'action': 'load', 'state': 'running',
                     'steps': [{'phase': p} for p in ('mounting', 'heating', 'inserting', 'feeding',
                                                      'purging', 'wiping', 'finishing')],
                     'phase': 'mounting'}
        self.material.filament_operation = operation
        if state == 'refused':
            operation.update(state='refused', message=message)
            raise gcmd.error(message)
        self.running = (operation, dict(state=state, phase=phase, message=message, cancelled=cancelled))

    def on_pause(self):
        if self.running is not None:
            operation, result = self.running
            self.running = None
            if result['state'] == 'complete':
                self.loaded['h%d' % self.sequence[-1]] = True
            operation.update(result)

    def on_script(self, line):
        pass

    def insert(self, head, notice=1, settle=1.5):
        self.sensors[head].detected = True
        command = Command(HEAD=head, NOTICE=notice)
        self.gcode.handlers['_WMP_PRELOAD_INSERT'](command)
        self.reactor.advance(settle)
        return command

    def run(self, name, **params):
        command = Command(**params)
        self.gcode.handlers[name](command)
        return command

    def status(self):
        return self.preload.status()

    def head(self, key):
        return next((row for row in self.status()['heads'] if row['head'] == key), None)


@pytest.fixture
def world():
    return World()


def grip_line(head, distance=15):
    return 'FORCE_MOVE STEPPER=%s DISTANCE=%g VELOCITY=10' % ('extruder' if head == 0 else 'extruder%d' % head, distance)


def motor_off_line(head):
    return 'SET_STEPPER_ENABLE STEPPER=%s ENABLE=0' % ('extruder' if head == 0 else 'extruder%d' % head)


NOTICE = 'Head %d has filament. Tap Load to feed it.'


# --- grip ------------------------------------------------------------------

@pytest.mark.parametrize('head', [0, 2])
def test_insert_on_an_empty_idle_head_grips_after_the_debounce(world, head):
    world.sensors[head].detected = True
    world.gcode.handlers['_WMP_PRELOAD_INSERT'](Command(HEAD=head, NOTICE=1))
    world.reactor.advance(0.9)
    assert world.gcode.scripts == []        # still debouncing
    world.reactor.advance(0.2)
    assert world.gcode.scripts == [grip_line(head)]
    row = world.head('h%d' % head)
    assert row['state'] == 'gripped' and row['error'] == ''
    status = world.status()
    assert status['enabled'] is True and status['protocol'] == 1 and status['holding'] is True
    assert world.gcode.messages == []       # the screen opens instead of the notice


def test_filament_gone_before_the_debounce_ends_does_nothing(world):
    world.sensors[1].detected = True
    world.gcode.handlers['_WMP_PRELOAD_INSERT'](Command(HEAD=1, NOTICE=1))
    world.sensors[1].detected = False
    world.reactor.advance(1.5)
    assert world.gcode.scripts == [] and world.gcode.messages == [] and world.status()['heads'] == []


def busy(world, kind):
    if kind == 'printing':
        world.idle = False
    elif kind == 'filament':
        world.material.filament_operation = {'state': 'running', 'head': 'h0'}
    elif kind == 'toolhead':
        world.material.toolhead_operation = {'state': 'pending'}
    elif kind == 'calibration':
        world.recovery['calibration_active'] = True
    elif kind == 'attempt':
        world.recovery['calibration_attempt'] = {'state': 'pending'}
    elif kind == 'scrub':
        world.recovery['nozzle_scrub'] = {'phase': 'heating'}
    elif kind == 'loaded':
        world.loaded['h1'] = True
    elif kind == 'afc':
        world.objects['AFC'] = object()
    elif kind == 'paused_other_head':
        world.idle = False
        world.paused_head = 'h3'


@pytest.mark.parametrize('kind', ['printing', 'filament', 'toolhead', 'calibration', 'attempt', 'scrub',
                                  'loaded', 'afc', 'paused_other_head'])
def test_refused_grip_does_not_move_and_shows_the_notice(world, kind):
    busy(world, kind)
    world.insert(1)
    assert world.gcode.scripts == []
    assert world.status()['heads'] == []
    assert world.gcode.messages == [NOTICE % 2]


def test_refused_grip_stays_quiet_when_the_macro_said_no_notice(world):
    busy(world, 'printing')
    world.insert(1, notice=0)
    assert world.gcode.scripts == [] and world.gcode.messages == []


def test_without_force_move_preload_is_off_and_the_notice_stays(world):
    world.gcode.commands.pop('FORCE_MOVE')
    world.preload.handle_ready()
    assert world.status()['enabled'] is False
    world.insert(1)
    assert world.gcode.scripts == [] and world.gcode.messages == [NOTICE % 2]


def test_during_a_pause_only_the_paused_head_grips(world):
    world.idle = False
    world.paused_head = 'h1'
    world.insert(1)
    assert world.gcode.scripts == [grip_line(1)]
    world.insert(2)
    assert world.gcode.scripts == [grip_line(1)]
    assert world.gcode.messages == [NOTICE % 3]


def test_a_second_insert_edge_on_a_held_head_does_not_grip_again(world):
    world.insert(1)
    world.insert(1)
    assert world.gcode.scripts == [grip_line(1)]


def test_a_failed_force_move_says_so_and_holds_nothing(world):
    def fail(line):
        if line.startswith('FORCE_MOVE'):
            raise RuntimeError('Unknown stepper extruder1')
    world.on_script = fail
    world.insert(1)
    assert world.status()['heads'] == []
    assert world.gcode.messages == ['Head 2 could not hold the filament (Unknown stepper extruder1). '
                                    'Tap Load to feed it.']


def openace(world, features=('preload',), feed='direct', state='empty', busy=None, attention=None,
            job_active=False, operation=None):
    world.objects['openace'] = SimpleNamespace(get_status=lambda now: {'operation': operation})
    world.objects['openace_ui'] = SimpleNamespace(get_status=lambda now: {
        'features': list(features), 'busy': busy, 'attention': attention, 'job': {'active': job_active},
        'heads': [{'id': 'h%d' % i, 'feed': feed, 'state': state, 'sensor': False} for i in range(4)]})


def test_openace_external_head_grips_with_the_preload_feature(world):
    openace(world)
    world.insert(1)
    assert world.gcode.scripts == [grip_line(1)]
    assert world.head('h1')['state'] == 'gripped'


@pytest.mark.parametrize('change', [dict(features=()), dict(feed='unit'), dict(state='loaded'),
                                    dict(state='in_transit'), dict(busy='load'),
                                    dict(attention={'message': 'x'}), dict(job_active=True),
                                    dict(operation={'kind': 'select'})])
def test_openace_heads_do_not_grip_outside_openaces_idle(world, change):
    openace(world, **change)
    world.insert(1)
    assert world.gcode.scripts == [] and world.status()['heads'] == []


def test_openace_heads_do_not_grip_during_a_print_or_pause(world):
    openace(world)
    world.idle = False
    world.paused_head = 'h1'
    world.insert(1)
    assert world.gcode.scripts == [] and world.status()['heads'] == []


def test_openace_unknown_head_state_still_grips(world):
    openace(world, state='unknown')
    world.insert(2)
    assert world.gcode.scripts == [grip_line(2)]


# --- release and pull-out --------------------------------------------------

def test_release_backs_out_the_grip_and_turns_the_motor_off(world):
    world.insert(2)
    world.run('WMP_PRELOAD_RELEASE', HEAD=2)
    assert world.gcode.scripts == [grip_line(2), grip_line(2, -15), motor_off_line(2)]
    assert world.head('h2')['state'] == 'released'
    assert world.status()['holding'] is False
    # The entry goes when the sensor reads empty; the motor is already off.
    world.sensors[2].detected = False
    world.reactor.advance(1.5)
    assert world.status()['heads'] == [] and world.gcode.scripts[-1] == motor_off_line(2)
    assert world.gcode.scripts.count(motor_off_line(2)) == 1


def test_filament_pulled_out_while_held_drops_the_entry_and_turns_the_motor_off(world):
    world.insert(3)
    world.sensors[3].detected = False
    world.reactor.advance(1.5)
    assert world.status()['heads'] == []
    assert world.gcode.scripts == [grip_line(3), motor_off_line(3)]


def test_a_grip_never_times_out(world):
    world.insert(1)
    world.reactor.advance(3600)
    assert world.head('h1')['state'] == 'gripped'
    assert world.gcode.scripts == [grip_line(1)]


def test_release_refusals_are_plain(world):
    with pytest.raises(ValueError, match='^Head 2 is not holding filament.$'):
        world.run('WMP_PRELOAD_RELEASE', HEAD=1)
    world.insert(1)
    world.material.filament_operation = {'state': 'running', 'head': 'h0'}
    with pytest.raises(ValueError, match='^Wait for the current Load or Unload to finish.$'):
        world.run('WMP_PRELOAD_RELEASE', HEAD=1)


# --- load ------------------------------------------------------------------

def grip(world, *heads):
    for head in heads:
        world.insert(head)


def load(world, **params):
    command = world.run('WMP_PRELOAD_LOAD', **params)
    world.reactor.advance(5)
    return command


def test_load_runs_the_mounted_head_first_then_head_order(world):
    world.mounted = 'h2'
    grip(world, 3, 0, 2)
    load(world)
    assert world.sequence == [2, 0, 3]
    status = world.status()
    assert [row['state'] for row in status['heads']] == ['loaded'] * 3
    assert status['load']['state'] == 'complete'
    assert status['load']['queue'] == ['h2', 'h0', 'h3'] and status['load']['done'] == ['h2', 'h0', 'h3']
    assert status['load']['current'] == '' and status['holding'] is False


def test_a_single_held_head_loads_with_no_heads_given(world):
    grip(world, 1)
    load(world)
    assert world.sequence == [1] and world.head('h1')['state'] == 'loaded'


def test_load_uses_only_the_listed_heads_and_skips_one_no_longer_held(world):
    grip(world, 0, 2)
    load(world, HEADS='h2,h3')
    assert world.sequence == [2]
    assert world.head('h0')['state'] == 'gripped'
    assert world.status()['load']['skipped'] == {'h3': 'Head 4 is not held any more.'}


def test_load_with_nothing_held_is_refused(world):
    with pytest.raises(ValueError, match='^No held filament to load.$'):
        world.run('WMP_PRELOAD_LOAD')


def test_load_refuses_while_another_load_runs(world):
    grip(world, 0, 1)
    world.run('WMP_PRELOAD_LOAD')
    with pytest.raises(ValueError, match='^Load is already running. Wait for it to finish or press Stop.$'):
        world.run('WMP_PRELOAD_LOAD')


def test_release_of_a_queued_head_waits_for_the_load(world):
    grip(world, 0, 1)
    world.run('WMP_PRELOAD_LOAD')
    with pytest.raises(ValueError, match='^Wait for the Load to finish.$'):
        world.run('WMP_PRELOAD_RELEASE', HEAD=0)


def test_a_failure_stops_the_queue_and_keeps_the_rest_held(world):
    world.mounted = 'h0'
    grip(world, 0, 1, 2)
    world.outcomes[1] = ('failed', 'heating', 'Head 2 did not reach 220 C in 5 minutes.', False)
    load(world)
    assert world.sequence == [0, 1]
    assert world.head('h0')['state'] == 'loaded'
    assert world.head('h1') == dict(world.head('h1'), state='failed',
                                    error='Head 2 did not reach 220 C in 5 minutes.')
    assert world.head('h2')['state'] == 'gripped'
    assert world.status()['load']['state'] == 'failed'
    assert world.status()['holding'] is True
    # Load on the failed head's page retries it.
    world.outcomes.pop(1)
    load(world, HEADS='h1')
    assert world.sequence == [0, 1, 1] and world.head('h1')['state'] == 'loaded'


def test_a_refused_load_marks_the_head_failed_with_the_reason(world):
    grip(world, 1)
    world.outcomes[1] = ('refused', '', 'Set the filament for Head 2 first.', False)
    load(world)
    assert world.head('h1')['state'] == 'failed'
    assert world.head('h1')['error'] == 'Set the filament for Head 2 first.'


def test_stop_before_the_feed_leaves_the_heads_held(world):
    world.mounted = 'h0'
    grip(world, 0, 1)
    world.outcomes[0] = ('failed', 'heating', 'Stopped. Heater is off.', True)
    load(world)
    assert world.sequence == [0]
    assert world.head('h0')['state'] == 'gripped' and world.head('h1')['state'] == 'gripped'
    assert world.status()['load']['state'] == 'stopped'


def test_stop_after_the_feed_marks_the_head_failed_and_release_is_refused(world):
    grip(world, 1)
    world.outcomes[1] = ('failed', 'purging', 'Stopped. Heater is off.', True)
    load(world)
    assert world.head('h1')['state'] == 'failed'
    assert world.status()['load']['state'] == 'stopped'
    with pytest.raises(ValueError, match='^Head 2 has filament in the nozzle. Use Unload.$'):
        world.run('WMP_PRELOAD_RELEASE', HEAD=1)


def test_the_paused_head_loads_through_the_existing_paused_load(world):
    world.idle = False
    world.paused_head = 'h1'
    grip(world, 1)
    load(world)
    assert world.sequence == [1] and world.head('h1')['state'] == 'loaded'


def progress(world, result=None, phase='purge', message=''):
    published = {}
    world.objects['openace_progress'] = SimpleNamespace(get_status=lambda now: published)

    def on_script(line):
        if line.startswith('OPENACE_LOAD_DIRECT'):
            ident = dict(part.split('=', 1) for part in line.split()[1:])['ID']
            published.update(schema=1, operation={'id': ident, 'kind': 'load_direct', 'origin': 'preload',
                                                  'phase': phase, 'result': result, 'message': message})
    world.on_script = on_script


def test_openace_external_heads_load_through_openace(world):
    openace(world)
    world.mounted = 'h3'
    grip(world, 1, 3)
    progress(world, 'complete')
    load(world)
    loads = [line for line in world.gcode.scripts if line.startswith('OPENACE_LOAD_DIRECT')]
    assert [line.split(' ID=')[0] for line in loads] == [
        'OPENACE_LOAD_DIRECT HEAD=h3 GRIPPED=15 ORIGIN=preload',
        'OPENACE_LOAD_DIRECT HEAD=h1 GRIPPED=15 ORIGIN=preload']
    assert world.sequence == []           # WM+ runs no Load of its own
    assert world.head('h1')['state'] == 'loaded' and world.status()['load']['state'] == 'complete'


def test_openace_failure_keeps_its_message(world):
    openace(world)
    grip(world, 1)
    progress(world, 'failed', 'push', 'Head 2 filament did not reach the nozzle.')
    load(world)
    assert world.head('h1')['state'] == 'failed'
    assert world.head('h1')['error'] == 'Head 2 filament did not reach the nozzle.'


def test_openace_stop_while_heating_leaves_the_head_held(world):
    openace(world)
    grip(world, 1)
    progress(world, 'stopped', 'heat')
    load(world)
    assert world.head('h1')['state'] == 'gripped' and world.status()['load']['state'] == 'stopped'


def test_openace_stop_now_ends_the_queue_as_stopped(world):
    openace(world)
    world.mounted = 'h1'
    grip(world, 1, 2)
    progress(world, 'aborted', 'push', 'Stopped.')
    load(world)
    assert world.head('h1')['state'] == 'failed' and world.head('h1')['fed'] is True
    assert world.head('h2')['state'] == 'gripped'
    assert world.status()['load']['state'] == 'stopped'


def test_load_start_and_end_each_move_the_revision(world):
    grip(world, 1)
    before = world.status()['revision']
    world.run('WMP_PRELOAD_LOAD')
    started = world.status()
    assert started['load']['state'] == 'running' and started['revision'] > before
    world.reactor.advance(5)
    assert world.status()['revision'] > started['revision']


def test_openace_command_error_fails_the_head(world):
    openace(world)
    grip(world, 1)

    def refuse(line):
        if line.startswith('OPENACE_LOAD_DIRECT'):
            raise RuntimeError('openACE is busy.')
    world.on_script = refuse
    load(world)
    assert world.head('h1')['state'] == 'failed' and world.head('h1')['error'] == 'openACE is busy.'


# --- status ----------------------------------------------------------------

def test_status_revision_moves_on_every_change(world):
    first = world.status()['revision']
    world.insert(1)
    second = world.status()['revision']
    world.run('WMP_PRELOAD_RELEASE', HEAD=1)
    assert first < second < world.status()['revision']


def test_status_of_a_material_without_preload_is_disabled():
    assert wmp_preload.status_of(SimpleNamespace()) == {
        'enabled': False, 'protocol': 1, 'revision': 0, 'holding': False, 'heads': [],
        'load': {'state': 'idle', 'queue': [], 'current': '', 'done': [], 'skipped': {}, 'error': ''}}


def test_material_status_and_construction_include_preload():
    from pathlib import Path
    here = Path(__file__).resolve().parent
    assert '"preload": wmp_preload.status_of(self.material)' in (here / 'wmp_material_status.py').read_text()
    assert 'self._preload = wmp_preload.Preload(self)' in (here / 'wm_material.py').read_text()


# --- the real WMMaterial surface (2026-12-08: a fake-only method shut Klipper down) ---

def material_surface(module):
    import re
    from pathlib import Path
    source = (Path(__file__).resolve().parent / module).read_text()
    names = set(re.findall(r"self\.material\.(\w+)", source))
    names |= set(re.findall(r"getattr\((?:self\.)?material, ['\"](\w+)['\"]", source))
    names |= {name for group in re.findall(r"for name in \(([^)]*)\)", source)
              for name in re.findall(r"['\"](\w+)['\"]", group)}
    return names


@pytest.mark.parametrize('module', ['wmp_preload.py', 'wmp_attention.py', 'wmp_unload_hold.py'])
def test_every_material_member_used_exists_on_the_real_wm_material(module):
    from wm_material import WMMaterial
    names = material_surface(module)
    assert names
    from pathlib import Path
    constructor = (Path(__file__).resolve().parent / 'wm_material.py').read_text()
    # A member is real when the class has it or WMMaterial's constructor sets it.
    missing = sorted(name for name in names if not hasattr(WMMaterial, name)
                     and 'self.%s = ' % name not in constructor)
    assert missing == []


def test_loaded_flags_come_from_the_real_filament_state():
    from wmp_filament_state import FilamentState
    from wm_material import WMMaterial
    assert hasattr(WMMaterial, '_filament_state') and hasattr(FilamentState, '_load_filament_flags')


def test_an_error_in_the_debounce_refuses_the_grip_without_a_shutdown(world, caplog):
    def broken(now):
        raise AttributeError('no such member')
    world.material._idle_for_filament_settings = broken
    world.insert(1)                                   # an unhandled error here shut Klipper down
    assert world.gcode.scripts == [] and world.status()['heads'] == []
    assert world.gcode.messages == [NOTICE % 2]
    assert 'Preload' in caplog.text


def test_an_error_in_the_sensor_watch_is_logged_and_the_watch_continues(world, caplog):
    world.insert(1)
    world.objects['filament_switch_sensor filament1'] = SimpleNamespace(
        get_status=lambda now: (_ for _ in ()).throw(RuntimeError('sensor gone')))
    world.reactor.advance(2)
    assert 'Preload' in caplog.text
    world.objects['filament_switch_sensor filament1'] = world.sensors[1]
    world.sensors[1].detected = False
    world.reactor.advance(2)
    assert world.status()['heads'] == []


def test_an_unexpected_error_in_a_command_is_a_plain_refusal(world, caplog):
    """A non-command exception in a G-code handler would shut Klipper down."""
    grip(world, 1)
    world.material._attachment = lambda now: (_ for _ in ()).throw(RuntimeError('attachment unreadable'))
    with pytest.raises(ValueError, match='^Load could not start: attachment unreadable$'):
        world.run('WMP_PRELOAD_LOAD')
    assert world.status()['load']['state'] != 'running'


def test_an_error_in_the_load_queue_ends_the_load_as_failed(world, caplog):
    grip(world, 1, 2)
    world.run('WMP_PRELOAD_LOAD')
    world.preload._set = lambda *a, **k: (_ for _ in ()).throw(RuntimeError('status broke'))
    world.reactor.advance(5)
    assert world.status()['load']['state'] == 'failed'
    assert world.status()['load']['error'] == 'status broke'
    assert 'Preload' in caplog.text


def test_status_copies_are_independent_without_deepcopy(world, monkeypatch):
    """WM-75 round 3: status is read four times a second by the screen tick."""
    import copy
    grip(world, 1)
    world.run('WMP_PRELOAD_LOAD', HEADS='h1,h3')
    monkeypatch.setattr(copy, 'deepcopy', lambda *a, **k: pytest.fail('status used deepcopy'))
    status = world.status()
    status['load']['queue'].append('h0')
    status['load']['skipped']['h2'] = 'x'
    status['heads'][0]['state'] = 'edited'
    again = world.status()
    assert again['load']['queue'] == ['h1'] and 'h2' not in again['load']['skipped']
    assert again['heads'][0]['state'] == 'waiting'
