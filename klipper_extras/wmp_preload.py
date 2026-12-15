# SPDX-License-Identifier: GPL-3.0-or-later
"""Filament pre-load: grip on insert, Release, and one Load for every held head.

When filament is pushed into an empty hand-fed head, the head's extruder motor
pulls it in GRIP_MM and stays on to hold it. FORCE_MOVE drives that stepper on
its own, so the head may be cold, docked or mounted, and the active extruder
does not change. Release backs out the same distance and turns the motor off.
A grip never times out; it ends on Release, on Load, or when the filament is
pulled out.

Load runs the mounted head first, then the others in head order. A standalone
head runs the existing hand-fed Load (WMP_FILAMENT_SEQUENCE). An openACE
external head (feed "direct") runs openACE's own load, OPENACE_LOAD_DIRECT
HEAD=hN GRIPPED=<mm> ORIGIN=preload, and grips only when openACE publishes the
"preload" feature. ACE-fed heads never grip.

Nothing here survives a restart: the motors are off after one.
"""
import copy
import logging
import uuid

GRIP_MM = 15.
GRIP_SPEED = 10.
DEBOUNCE_S = 1.
WATCH_S = .5
HOLDING = ('gripped', 'waiting', 'loading', 'failed')
LOADABLE = ('gripped', 'failed')
BEFORE_FEED_OPENACE = ('', 'position', 'heat')


def stepper_name(head):
    return 'extruder' if head == 0 else 'extruder%d' % head


def idle_load():
    return {'state': 'idle', 'queue': [], 'current': '', 'done': [], 'skipped': {}, 'error': ''}


def status_of(material):
    preload = getattr(material, '_preload', None)
    if preload is None:
        return {'enabled': False, 'protocol': 1, 'revision': 0, 'holding': False,
                'heads': [], 'load': idle_load()}
    return preload.status()


def guarded_command(method):
    """A G-code handler that raises anything but a command error shuts Klipper
    down; report it as a plain refusal instead."""
    def handler(self, gcmd):
        try:
            return method(self, gcmd)
        except Exception as error:
            if type(error) is type(gcmd.error('')):
                raise
            logging.exception('Preload: %s failed', method.__name__)
            raise gcmd.error('%s could not start: %s' % (COMMAND_NAMES.get(method.__name__, 'Pre-load'),
                                                         str(error).rstrip('.')))
    handler.__name__ = method.__name__
    return handler


COMMAND_NAMES = {'cmd_LOAD': 'Load', 'cmd_RELEASE': 'Release', 'cmd_INSERT': 'Pre-load'}


class Preload:
    def __init__(self, material):
        self.material = material
        self.printer = material.printer
        self.heads = {}
        self.load = idle_load()
        self.revision = 0
        self._available = False
        self._pending = set()
        self._empty_ticks = {}
        self._watch = None
        gcode = self.printer.lookup_object('gcode')
        gcode.register_command('_WMP_PRELOAD_INSERT', self.cmd_INSERT,
                               desc='Hold filament pushed into an empty hand-fed head')
        gcode.register_command('WMP_PRELOAD_RELEASE', self.cmd_RELEASE,
                               desc='Let go of filament held by a head')
        gcode.register_command('WMP_PRELOAD_LOAD', self.cmd_LOAD,
                               desc='Load every held head, mounted head first')
        self.printer.register_event_handler('klippy:ready', self.handle_ready)

    def handle_ready(self):
        reactor = self.printer.get_reactor()
        gcode = self.printer.lookup_object('gcode')
        try:
            commands = gcode.get_status(reactor.monotonic()).get('commands', {})
        except Exception:
            commands = {}
        self._available = 'FORCE_MOVE' in commands and 'SET_STEPPER_ENABLE' in commands
        if self._watch is None:
            self._watch = reactor.register_timer(self._watch_sensors, reactor.NEVER)

    # --- status ------------------------------------------------------------

    def status(self):
        return {'enabled': self._enabled(), 'protocol': 1, 'revision': self.revision,
                'holding': any(entry['state'] in HOLDING for entry in self.heads.values()),
                'heads': [dict(entry, head=key) for key, entry in sorted(self.heads.items())],
                'load': dict(self.load, queue=list(self.load['queue']), done=list(self.load['done']),
                             skipped=dict(self.load['skipped']))}

    def _enabled(self):
        return self._available and self.printer.lookup_object('AFC', None) is None

    def _changed(self):
        self.revision += 1

    def _set(self, key, state, error='', fed=False):
        now = self.printer.get_reactor().monotonic()
        entry = self.heads.get(key)
        if entry is None or entry['state'] != state:
            entry = {'state': state, 'since': now}
        entry.update(state=state, error=error, fed=fed)
        self.heads[key] = entry
        self._changed()
        if self._watch is not None:
            self.printer.get_reactor().update_timer(self._watch, now + WATCH_S)

    def _sensor(self, head, now):
        sensor = self.printer.lookup_object('filament_switch_sensor filament%d' % head, None)
        return sensor.get_status(now).get('filament_detected') if sensor is not None else None

    # --- grip --------------------------------------------------------------

    @guarded_command
    def cmd_INSERT(self, gcmd):
        head = gcmd.get_int('HEAD', minval=0, maxval=3)
        notice = gcmd.get_int('NOTICE', 1, minval=0, maxval=1)
        key = 'h%d' % head
        if key in self._pending:
            return
        self._pending.add(key)
        reactor = self.printer.get_reactor()
        reactor.register_callback(lambda now: self._debounced_safely(head, notice), reactor.monotonic() + DEBOUNCE_S)

    def _debounced_safely(self, head, notice):
        # Reactor callback: an exception here shuts Klipper down. Refuse instead.
        try:
            self._debounced(head, notice)
        except Exception:
            self._pending.discard('h%d' % head)
            logging.exception('Preload: grip check on head %d failed; not gripped', head)
            if notice:
                try:
                    self.printer.lookup_object('gcode').respond_info(
                        'Head %d has filament. Tap Load to feed it.' % (head + 1))
                except Exception:
                    logging.exception('Preload: notice failed')

    def _debounced(self, head, notice):
        key = 'h%d' % head
        self._pending.discard(key)
        gcode = self.printer.lookup_object('gcode')
        with gcode.get_mutex():
            now = self.printer.get_reactor().monotonic()
            if self._sensor(head, now) is not True:
                return  # Gone again before the debounce ended.
            refusal = self._grip_refusal(head, now)
            if refusal is None:
                try:
                    gcode.run_script_from_command('FORCE_MOVE STEPPER=%s DISTANCE=%g VELOCITY=%g'
                                                  % (stepper_name(head), GRIP_MM, GRIP_SPEED))
                except Exception as error:
                    logging.exception('Preload grip failed on head %d', head)
                    gcode.respond_info('Head %d could not hold the filament (%s). Tap Load to feed it.'
                                       % (head + 1, str(error).rstrip('.')))
                    return
                for other, entry in list(self.heads.items()):
                    if entry['state'] == 'loaded':
                        del self.heads[other]
                self._set(key, 'gripped')
                return
        logging.info('Preload: head %d not gripped: %s', head, refusal)
        if notice:
            gcode.respond_info('Head %d has filament. Tap Load to feed it.' % (head + 1))

    def _busy(self, now):
        """Why no grip, Release or Load may start now, or None."""
        material = self.material
        if any(getattr(material, name, {}).get('state') in ('pending', 'running')
               for name in ('filament_operation', 'toolhead_operation')):
            return 'Wait for the current Load or Unload to finish.'
        recovery = self.printer.lookup_object('wmp_recovery', None)
        current = recovery.get_status(now) if recovery is not None else {}
        if (current.get('calibration_active')
                or (current.get('calibration_attempt') or {}).get('state') == 'pending'
                or (current.get('nozzle_scrub') or {}).get('phase') in ('mounting', 'positioning', 'heating')):
            return 'Wait for the calibration to finish.'
        owner = self.printer.lookup_object('openace', None)
        if owner is not None and owner.get_status(now).get('operation') is not None:
            return 'Wait for openACE to finish.'
        return None

    def _grip_refusal(self, head, now):
        key = 'h%d' % head
        if not self._enabled():
            return 'preload is unavailable'
        if key in self.heads and self.heads[key]['state'] != 'loaded':
            return 'already held'
        if self.load['state'] == 'running':
            return 'a Load is running'
        reason = self._busy(now)
        if reason is not None:
            return reason
        if self.printer.lookup_object('openace', None) is not None:
            # openACE external heads grip only at idle; a paused job is openACE's.
            if not self.material._idle_for_filament_settings(now):
                return 'not idle'
            return self._openace_refusal(key, now)
        if self.material._filament_state()._load_filament_flags().get(key, False):
            return 'recorded loaded'
        if self.material._idle_for_filament_settings(now):
            return None
        try:
            origin = self.material._paused_filament_origin(head, now)
        except (ValueError, KeyError, AttributeError, TypeError) as error:
            return str(error)
        return None if origin.get('head') == key else 'not the paused head'

    def _openace_refusal(self, key, now):
        ui = self.printer.lookup_object('openace_ui', None)
        status = ui.get_status(now) if ui is not None else {}
        if not isinstance(status, dict) or 'preload' not in (status.get('features') or ()):
            return 'openACE has no preload'
        if (status.get('busy') is not None or status.get('attention') is not None
                or (status.get('job') or {}).get('active')):
            return 'openACE is not idle'
        row = next((row for row in status.get('heads') or () if row.get('id') == key), None)
        if row is None or row.get('feed') != 'direct':
            return 'not an external head'
        if row.get('state') not in ('empty', 'unknown'):
            return 'openACE head is ' + str(row.get('state'))
        return None

    # --- sensor watch --------------------------------------------------------

    def _watch_sensors(self, now):
        # Reactor timer: log an error and keep watching; never shut down.
        try:
            return self._watch_step(now)
        except Exception:
            logging.exception('Preload: sensor watch failed')
            return now + WATCH_S

    def _watch_step(self, now):
        """Drop an entry once its sensor reads empty; turn a held motor off."""
        for key, entry in list(self.heads.items()):
            if entry['state'] in ('waiting', 'loading'):
                self._empty_ticks.pop(key, None)
                continue
            if self._sensor(int(key[1]), now) is not False:
                self._empty_ticks.pop(key, None)
                continue
            self._empty_ticks[key] = self._empty_ticks.get(key, 0) + 1
            if self._empty_ticks[key] < 2:
                continue
            del self.heads[key]
            self._empty_ticks.pop(key, None)
            self._changed()
            if entry['state'] in ('gripped', 'failed') and not entry.get('fed'):
                self.printer.get_reactor().register_callback(lambda _, head=int(key[1]): self._motor_off(head))
        return now + WATCH_S if self.heads else self.printer.get_reactor().NEVER

    def _motor_off(self, head):
        try:
            gcode = self.printer.lookup_object('gcode')
            with gcode.get_mutex():
                if 'h%d' % head in self.heads:
                    return  # Held again since.
                gcode.run_script_from_command('SET_STEPPER_ENABLE STEPPER=%s ENABLE=0' % stepper_name(head))
        except Exception:
            logging.exception('Preload: could not turn the head %d motor off', head)

    # --- release -------------------------------------------------------------

    @guarded_command
    def cmd_RELEASE(self, gcmd):
        head = gcmd.get_int('HEAD', minval=0, maxval=3)
        key = 'h%d' % head
        entry = self.heads.get(key)
        if entry is None or entry['state'] in ('released', 'loaded'):
            raise gcmd.error('Head %d is not holding filament.' % (head + 1))
        if entry['state'] in ('waiting', 'loading'):
            raise gcmd.error('Wait for the Load to finish.')
        if entry.get('fed'):
            raise gcmd.error('Head %d has filament in the nozzle. Use Unload.' % (head + 1))
        reason = self._busy(self.printer.get_reactor().monotonic())
        if reason is not None:
            raise gcmd.error(reason)
        gcode = self.printer.lookup_object('gcode')
        gcode.run_script_from_command('FORCE_MOVE STEPPER=%s DISTANCE=%g VELOCITY=%g\n'
                                      'SET_STEPPER_ENABLE STEPPER=%s ENABLE=0'
                                      % (stepper_name(head), -GRIP_MM, GRIP_SPEED, stepper_name(head)))
        self._set(key, 'released')

    # --- load ----------------------------------------------------------------

    @guarded_command
    def cmd_LOAD(self, gcmd):
        if not self._enabled():
            raise gcmd.error('Filament pre-load is not available on this printer.')
        if self.load['state'] == 'running':
            raise gcmd.error('Load is already running. Wait for it to finish or press Stop.')
        now = self.printer.get_reactor().monotonic()
        reason = self._busy(now)
        if reason is not None:
            raise gcmd.error(reason)
        listed = gcmd.get('HEADS', None)
        if listed is None:
            keys = sorted(key for key, entry in self.heads.items() if entry['state'] in LOADABLE)
        else:
            keys = []
            for part in listed.split(','):
                part = part.strip()
                if part not in ('h0', 'h1', 'h2', 'h3'):
                    raise gcmd.error('HEADS lists heads as h0..h3, separated by commas.')
                if part not in keys:
                    keys.append(part)
        skipped, queue = {}, []
        for key in keys:
            entry = self.heads.get(key)
            if entry is None or entry['state'] not in LOADABLE or self._sensor(int(key[1]), now) is not True:
                skipped[key] = 'Head %d is not held any more.' % (int(key[1]) + 1)
            else:
                queue.append(key)
        if not queue:
            self.load = dict(idle_load(), skipped=skipped)
            self._changed()
            raise gcmd.error('No held filament to load.')
        mounted = self.material._attachment(now)
        first = mounted.get('head') if mounted.get('state') == 'attached' else None
        queue.sort(key=lambda key: (key != first, key))
        for key in list(self.heads):
            if self.heads[key]['state'] == 'loaded':
                del self.heads[key]
        for key in queue:
            self._set(key, 'waiting')
        self.load = dict(idle_load(), state='running', queue=list(queue), skipped=skipped)
        self._changed()
        self.printer.get_reactor().register_callback(lambda now: self._run_safely(queue))

    def _run_safely(self, queue):
        # Reactor callback: an error ends the Load as failed; held heads stay held.
        try:
            self._run(queue)
        except Exception as error:
            logging.exception('Preload: Load queue failed')
            for key in queue:
                entry = self.heads.get(key)
                if entry is not None and entry.get('state') in ('waiting', 'loading'):
                    entry['state'] = 'gripped'
            self.load.update(state='failed', current='', error=str(error))
            self.revision += 1

    def _run(self, queue):
        outcome = 'complete'
        for index, key in enumerate(queue):
            self.load['current'] = key
            self._set(key, 'loading')
            try:
                state, fed, message = self._load_one(key)
            except Exception as error:
                logging.exception('Preload load of %s failed', key)
                state, fed, message = 'failed', False, str(error)
            if state == 'loaded':
                self._set(key, 'loaded')
                self.load['done'].append(key)
                continue
            if state == 'stopped':
                self._set(key, 'failed' if fed else 'gripped', message if fed else '', fed)
            else:
                self._set(key, 'failed', message, fed)
            outcome = state
            self.load['error'] = message
            for rest in queue[index + 1:]:
                self._set(rest, 'gripped')
            break
        self.load.update(state=outcome, current='')
        self._changed()

    def _load_one(self, key):
        """Load one head; return (loaded|failed|stopped, fed, message)."""
        head = int(key[1])
        request_id = 'preload-%s-%s' % (uuid.uuid4().hex[:12], key)
        if self.printer.lookup_object('openace', None) is not None:
            return self._load_openace(key, request_id)
        gcode = self.printer.lookup_object('gcode')
        command = gcode.create_gcode_command('WMP_FILAMENT_SEQUENCE', 'WMP_FILAMENT_SEQUENCE',
                                             {'HEAD': str(head), 'ACTION': 'load', 'ID': request_id})
        try:
            with gcode.get_mutex():
                self.material.cmd_FILAMENT_SEQUENCE(command)
        except Exception as error:
            operation = self.material.filament_operation
            if operation.get('id') != request_id:
                return 'failed', False, str(error)
        reactor = self.printer.get_reactor()
        operation = self.material.filament_operation
        while operation.get('state') == 'running':
            reactor.pause(reactor.monotonic() + .25)
        if operation.get('state') == 'complete':
            return 'loaded', True, ''
        phases = [step.get('phase') for step in operation.get('steps', ())]
        phase = operation.get('phase')
        fed = ('feeding' in phases and phase in phases and phases.index(phase) >= phases.index('feeding'))
        message = operation.get('message') or 'Head %d did not load.' % (head + 1)
        if operation.get('cancelled') or operation.get('cancel_requested'):
            return 'stopped', fed, message
        return 'failed', fed, message

    def _load_openace(self, key, request_id):
        gcode = self.printer.lookup_object('gcode')
        error = None
        try:
            with gcode.get_mutex():
                gcode.run_script_from_command('OPENACE_LOAD_DIRECT HEAD=%s GRIPPED=%g ORIGIN=preload ID=%s'
                                              % (key, GRIP_MM, request_id))
        except Exception as raised:
            error = raised
        progress = self.printer.lookup_object('openace_progress', None)
        published = progress.get_status(self.printer.get_reactor().monotonic()) if progress is not None else {}
        operation = published.get('operation') if published.get('schema') == 1 else None
        if not isinstance(operation, dict) or operation.get('id') != request_id:
            operation = {}
        result, phase = operation.get('result'), operation.get('phase') or ''
        message = operation.get('message') or (str(error) if error is not None else '')
        if result == 'complete' and error is None:
            return 'loaded', True, ''
        fed = phase not in BEFORE_FEED_OPENACE
        if result in ('stopped', 'aborted'):  # Stop, or STOP NOW (an abort without intent)
            return 'stopped', fed, message or 'Stopped.'
        return 'failed', fed, message or 'Head %d did not load.' % (int(key[1]) + 1)
