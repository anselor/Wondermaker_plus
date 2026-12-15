# SPDX-License-Identifier: GPL-3.0-or-later
"""Alert the user when WM+ waits on them.

The waits are read from live state every TICK_S:
  filament:hN  hand-fed Load waiting for filament, Unload waiting for removal
  pause        a print paused by M600, a runout or a head change fault
  openace      openACE asks for attention (openace_ui.attention)
  calibration  a calibration attempt waits for review (after SETTLE_S)
  clearance    bed clearance or a platform stall waits for the user
  scrub        the nozzle scrub prompt (set by the scrub, set_external)

While a wait alerts, the case light flashes (wmp_case_light attention), the
waiting head's RGB LED flashes, and the head shakes once at the start (see
shake_refusal for when it may). Any user action ends the alert: a door edge,
filament pushed into any head, a screen tap (wmp/attention/ack) or the wait
ending. A wait still active REALERT_S after an ack alerts again. The ack only
stops these signals; openACE's own attention stays openACE's.
"""
import logging

TICK_S = .5
PRINTING_TICK_S = 1.
REALERT_S = 300.
SETTLE_S = {'calibration': 10.}
SHAKE_DUE_S = 1.          # a shake not run within this is dropped, never made up
# The shake repeats once per case-light pattern cycle (0.5 + 0.5 + 0.5 + 1.0 s,
# wmp_case_light.ATTENTION_PATTERN) while a wait alerts.
SHAKE_PERIOD_S = 2.5
SHAKE_MARGIN_MM = 1.
SHAKE_FEED = 12000
SHAKE_VARIABLE = 'wmp_attention_shake'
STRENGTH_VARIABLE = 'wmp_attention_shake_strength'
# The shake: SHAKE_BURSTS bursts of back-to-back strokes at SHAKE_HZ,
# d = accel / (16 f^2), with no cruise (MINIMUM_CRUISE_RATIO=0) and input
# shaping left on; M400 and a SHAKE_GAP_S dwell between bursts. Each burst has
# an even stroke count and ends where it started. Owner, 2026-12-09, by ear:
# 34 Hz (30 audible, 45 shook the whole printer, 90 silent), two 0.25 s bursts
# 0.2 s apart, accel 10000 for normal. The acceleration and cruise ratio in use
# are restored straight after. No strength goes above SHAKE_ACCEL_CEILING.
SHAKE_ACCEL_CEILING = 12000.
SHAKE_HZ = 34.
SHAKE_BURSTS = 2
SHAKE_BURST_S = .25
SHAKE_GAP_S = .2
STRENGTHS = {
    'low': {'accel': 8000.},
    'normal': {'accel': 10000.},
    'high': {'accel': 12000.},
}
DEFAULT_STRENGTH = 'normal'


def shake_profile(strength):
    """(half stroke mm, strokes per burst) for a strength."""
    accel = min(STRENGTHS[strength]['accel'], SHAKE_ACCEL_CEILING)
    stroke = accel / (16. * SHAKE_HZ ** 2)
    return stroke / 2., int(SHAKE_BURST_S * SHAKE_HZ) * 2


def mm(value):
    return ('%.4f' % value).rstrip('0').rstrip('.')
WAIT_PHASES = ('inserting', 'removing')
FLASH = (1., .4, 0., 0.)
# The vendor's head LED colours, also openACE's (LED_PRESENT / LED_ABSENT).
PRESENT = (0., 0., 1., 0.)
ABSENT = (1., 0., 0., 0.)
LIGHT_OWNER = 'wmp_attention'


def status_of(printer):
    attention = printer.lookup_object('wmp_attention', None)
    if attention is None:
        return {'active': False, 'owners': [], 'waits': [], 'shake': False, 'shake_strength': DEFAULT_STRENGTH}
    return attention.get_status(None)


def head_index(head):
    if isinstance(head, int) and 0 <= head <= 3:
        return head
    if isinstance(head, str) and len(head) == 2 and head[0] == 'h' and head[1] in '0123':
        return int(head[1])
    return None


class Attention:
    def __init__(self, material):
        self.material = material
        self.printer = material.printer
        self.reactor = self.printer.get_reactor()
        self.waits = {}
        self._external = {}
        self._external_serial = 0
        self._candidates = {}
        self._baseline = None
        self._light_on = False
        self._flash = False
        self._leds = set()
        self._shake_due = None
        self._next_shake = None
        self._timer = None
        self.printer.add_object('wmp_attention', self)
        gcode = self.printer.lookup_object('gcode')
        gcode.register_command('SET_ATTENTION_SHAKE', self.cmd_SET_ATTENTION_SHAKE,
                               desc='Turn the head shake of attention alerts on (1) or off (0)')
        gcode.register_command('_WMP_ATTENTION_ACK', lambda gcmd: self.ack(),
                               desc='Stop the attention signals as after a user action')
        self.printer.lookup_object('webhooks').register_endpoint('wmp/attention/ack', self._handle_ack)
        self.printer.register_event_handler('klippy:ready', self.handle_ready)

    def handle_ready(self):
        self._baseline = self._inputs(self.reactor.monotonic())
        if self._timer is None:
            self._timer = self.reactor.register_timer(self._tick, self.reactor.monotonic() + TICK_S)

    # --- status and commands -------------------------------------------------

    def get_status(self, eventtime):
        return {'active': any(w['alerting'] for w in self.waits.values()),
                'owners': sorted(k for k, w in self.waits.items() if w['alerting']),
                'waits': sorted(self.waits), 'shake': self._shake_enabled(eventtime),
                'shake_strength': self._shake_strength(eventtime)}

    def _handle_ack(self, request):
        self.ack()
        request.send({'state': 'ok'})

    def ack(self):
        now = self.reactor.monotonic()
        for wait in self.waits.values():
            wait.update(alerting=False, acked_at=now)
        self._shake_due = None
        self._signal(now)

    def set_external(self, key, value, head=None):
        """A wait the screen drives (the scrub prompt)."""
        if value:
            if key not in self._external:
                self._external_serial += 1
            self._external[key] = (self._external_serial, head_index(head))
        else:
            self._external.pop(key, None)

    def cmd_SET_ATTENTION_SHAKE(self, gcmd):
        enable, strength = gcmd.get('ENABLE', None), gcmd.get('STRENGTH', None)
        if enable is None and strength is None:
            raise gcmd.error('Use ENABLE=0|1 or STRENGTH=low|normal|high.')
        if strength is not None and strength.lower() not in STRENGTHS:
            raise gcmd.error('STRENGTH must be low, normal or high.')
        run = self.printer.lookup_object('gcode').run_script_from_command
        if enable is not None:
            enable = gcmd.get_int('ENABLE', minval=0, maxval=1)
            run('SAVE_VARIABLE VARIABLE=%s VALUE=%d' % (SHAKE_VARIABLE, enable))
            gcmd.respond_info('Attention head shake %s.' % ('on' if enable else 'off'))
        if strength is not None:
            run('SAVE_VARIABLE VARIABLE=%s VALUE="%s"' % (STRENGTH_VARIABLE, strength.lower()))
            gcmd.respond_info('Attention head shake strength: %s.' % strength.lower())

    # --- live state ----------------------------------------------------------

    def _object_status(self, name, now):
        obj = self.printer.lookup_object(name, None)
        try:
            return obj.get_status(now) if obj is not None else {}
        except Exception:
            logging.exception('Attention: %s status unavailable', name)
            return {}

    def _sensor(self, head, now):
        return self._object_status('filament_switch_sensor filament%d' % head, now).get('filament_detected')

    def _inputs(self, now):
        doors = tuple(self._object_status('gcode_button Door_button%d' % i, now).get('state') for i in (1, 2))
        return doors, tuple(self._sensor(i, now) for i in range(4))

    def _user_acted(self, now):
        current = self._inputs(now)
        previous, self._baseline = self._baseline, current
        if previous is None:
            return False
        doors = any(a is not None and b is not None and a != b for a, b in zip(previous[0], current[0]))
        inserted = any(a is False and b is True for a, b in zip(previous[1], current[1]))
        return doors or inserted

    def _paused(self, now):
        return (self._object_status('print_stats', now).get('state') == 'paused'
                or self._object_status('pause_resume', now).get('is_paused') is True)

    def _current_waits(self, now):
        found = {}
        operation = getattr(self.material, 'filament_operation', {}) or {}
        if operation.get('state') == 'running' and operation.get('phase') in WAIT_PHASES:
            head = head_index(operation.get('head'))
            if head is not None:
                found['filament:h%d' % head] = ('%s:%s' % (operation.get('id'), operation['phase']), head)
        if self._paused(now):
            fault = getattr(self.material, '_toolchange_pause', None)
            origin = getattr(self.material, '_pause_origin', None)
            if fault:
                found['pause'] = ('fault:%s' % fault.get('id', id(fault)), head_index(fault.get('head')))
            elif origin:
                head = head_index(origin.get('head'))
                if origin.get('filament_change') or (head is not None and self._sensor(head, now) is False):
                    found['pause'] = ('origin:%s' % origin.get('id'), head)
        attention = self._object_status('openace_ui', now).get('attention')
        if attention is not None:
            found['openace'] = (repr(attention.get('message') if isinstance(attention, dict) else attention), None)
        recovery = self._object_status('wmp_recovery', now)
        scrub = (recovery.get('nozzle_scrub') or {}).get('phase')
        attempt = recovery.get('calibration_attempt') or {}
        if (attempt.get('state') == 'pending' and not recovery.get('calibration_active')
                and not recovery.get('homing') and scrub not in ('mounting', 'positioning', 'heating')
                and 'scrub' not in self._external):
            found['calibration'] = ('%s:%s' % (attempt.get('request'), attempt.get('next')), None)
        clearance = recovery.get('bed_clearance') or {}
        if recovery.get('platform_stall_recovery_pending') or clearance.get('state') == 'blocked':
            found['clearance'] = (str(clearance.get('ticket', 'stall')), None)
        for key, (serial, head) in self._external.items():
            found[key] = (serial, head)
        # Waits that need a settle (between calibration steps) start later.
        for key in list(self._candidates):
            if key not in found:
                del self._candidates[key]
        for key, settle in SETTLE_S.items():
            if key in found:
                since = self._candidates.setdefault(key, (found[key][0], now))
                if since[0] != found[key][0]:
                    since = self._candidates[key] = (found[key][0], now)
                if now - since[1] < settle:
                    del found[key]
        return found

    # --- tick ----------------------------------------------------------------

    def _tick(self, now):
        try:
            self._step(now)
        except Exception:
            logging.exception('Attention tick failed')
        # While printing only openACE attention or a bed clearance can alert
        # and the shake never runs: read half as often (WM-75).
        printing = self._object_status('print_stats', now).get('state') == 'printing'
        return now + (PRINTING_TICK_S if printing else TICK_S)

    def _step(self, now):
        if self._user_acted(now):
            self.ack()
        current = self._current_waits(now)
        for key in list(self.waits):
            if key not in current:
                del self.waits[key]
        for key, (token, head) in current.items():
            wait = self.waits.get(key)
            if wait is None or wait['token'] != token:
                self.waits[key] = {'token': token, 'head': head, 'alerting': True, 'acked_at': None}
                self._next_shake = now
                logging.info('Attention: %s waits on the user', key)
                continue
            wait['head'] = head
            if not wait['alerting'] and wait['acked_at'] is not None and now - wait['acked_at'] >= REALERT_S:
                wait.update(alerting=True, acked_at=None)
                self._next_shake = now
                logging.info('Attention: %s still waits, alerting again', key)
        self._flash = not self._flash
        self._signal(now)
        if not any(w['alerting'] for w in self.waits.values()):
            self._next_shake = self._shake_due = None
        elif self._next_shake is not None and now >= self._next_shake - 1e-6:
            # Repeat with the light until an ack or the wait ends.
            self._shake_due = now
            self._next_shake = now + SHAKE_PERIOD_S
        if self._shake_due is not None:
            if now - self._shake_due > SHAKE_DUE_S:
                self._shake_due = None
            elif not self.printer.lookup_object('gcode').get_mutex().test():
                self._shake_due = None
                self.reactor.register_callback(self._shake_callback)

    def _signal(self, now):
        alerting = [w for w in self.waits.values() if w['alerting']]
        light = self.printer.lookup_object('wmp_case_light', None)
        if light is not None and bool(alerting) != self._light_on:
            try:
                (light.request_attention if alerting else light.release_attention)(LIGHT_OWNER)
            except Exception:
                logging.exception('Attention: case light signal failed')
        self._light_on = bool(alerting)
        heads = {w['head'] for w in alerting if w['head'] is not None}
        if self._openace_owns_leds(now):
            # openACE drives the head LEDs during its operations: hand them over.
            self._leds.clear()
            return
        for head in sorted(heads | self._leds):
            self._led(head, head in heads, now)

    def _openace_owns_leds(self, now):
        if self.printer.lookup_object('openace', None) is None:
            return False
        return (self._object_status('openace', now).get('operation') is not None
                or self._object_status('openace_ui', now).get('busy') is not None)

    def _led(self, head, on, now):
        """Flash between amber and the vendor colour; end on the vendor colour."""
        neopixel = self.printer.lookup_object('neopixel T%d_RGB' % head, None)
        helper = getattr(neopixel, 'led_helper', None)
        if helper is None:
            return
        resting = PRESENT if self._sensor(head, now) is True else ABSENT
        color = FLASH if on and self._flash else resting
        if on:
            self._leds.add(head)
        else:
            self._leds.discard(head)
        try:
            helper.set_color(None, color)
            helper.check_transmit(None)
        except Exception:
            logging.exception('Attention: head %d LED signal failed', head)

    # --- shake ---------------------------------------------------------------

    def _shake_enabled(self, now):
        value = self._object_status('save_variables', now).get('variables', {}).get(SHAKE_VARIABLE, True)
        return value not in (False, 0)

    def _shake_strength(self, now):
        value = self._object_status('save_variables', now).get('variables', {}).get(STRENGTH_VARIABLE)
        return value if value in STRENGTHS else DEFAULT_STRENGTH

    def _shake_plan(self, now, inline):
        """(refusal, axis, acceleration in use, cruise ratio in use)."""
        if not self._shake_enabled(now):
            return 'the head shake is turned off', None, 0, 0
        if self._object_status('print_stats', now).get('state') in ('printing', 'paused') or self._paused(now):
            return 'a print is running or paused', None, 0, 0
        toolhead = self._object_status('toolhead', now)
        homed = toolhead.get('homed_axes', '')
        if 'x' not in homed or 'y' not in homed:
            return 'X and Y are not homed', None, 0, 0
        if self.material._attachment(now).get('state') != 'attached':
            return 'no head is mounted and locked', None, 0, 0
        if (getattr(self.material, 'toolhead_operation', {}) or {}).get('state') in ('pending', 'running'):
            return 'a head change is running', None, 0, 0
        operation = getattr(self.material, 'filament_operation', {}) or {}
        if operation.get('state') in ('pending', 'running') and operation.get('phase') not in WAIT_PHASES:
            return 'a Load or Unload is moving', None, 0, 0
        recovery = self._object_status('wmp_recovery', now)
        if (recovery.get('homing') or recovery.get('calibration_active')
                or (recovery.get('nozzle_scrub') or {}).get('phase') in ('mounting', 'positioning')):
            return 'homing or calibration is moving', None, 0, 0
        if self._object_status('openace', now).get('operation') is not None:
            return 'an openACE operation is running', None, 0, 0
        if not inline and self.printer.lookup_object('gcode').get_mutex().test():
            return 'another command is running', None, 0, 0
        original, ratio = toolhead.get('max_accel'), toolhead.get('minimum_cruise_ratio')
        if not isinstance(original, (int, float)) or not isinstance(ratio, (int, float)):
            return 'the acceleration limit is unknown', None, 0, 0
        half = shake_profile(self._shake_strength(now))[0]
        position = toolhead.get('position') or ()
        low, high = toolhead.get('axis_minimum') or (), toolhead.get('axis_maximum') or ()
        axis = None
        for index, name in ((0, 'X'), (1, 'Y')):
            try:
                if (position[index] - half - SHAKE_MARGIN_MM >= low[index]
                        and position[index] + half + SHAKE_MARGIN_MM <= high[index]):
                    axis = name
                    break
            except (IndexError, TypeError):
                pass
        if axis is None:
            return 'the head is too close to the axis limits', None, 0, 0
        return None, axis, float(original), float(ratio)

    def shake_refusal(self, now, inline=False):
        return self._shake_plan(now, inline)[0]

    def _shake(self, now, inline):
        refusal, axis, original, ratio = self._shake_plan(now, inline)
        if refusal is not None:
            logging.info('Attention shake skipped: %s', refusal)
            return
        strength = self._shake_strength(now)
        half, strokes = shake_profile(strength)
        accel = min(STRENGTHS[strength]['accel'], SHAKE_ACCEL_CEILING)
        setup = ['M400', 'SAVE_GCODE_STATE NAME=_wmp_attention_shake', 'G91',
                 'SET_VELOCITY_LIMIT ACCEL=%g MINIMUM_CRUISE_RATIO=0' % accel]
        burst = ['G1 %s%s F%d' % (axis, mm(half), SHAKE_FEED)]
        for stroke in range(strokes):
            burst.append('G1 %s%s%s F%d' % (axis, '-' if stroke % 2 == 0 else '', mm(2 * half), SHAKE_FEED))
        burst.append('G1 %s-%s F%d' % (axis, mm(half), SHAKE_FEED))
        moves = []
        for index in range(SHAKE_BURSTS):
            if index:
                moves += ['M400', 'G4 P%d' % int(SHAKE_GAP_S * 1000)]
            moves += burst
        moves.append('M400')
        restore = ['SET_VELOCITY_LIMIT ACCEL=%g MINIMUM_CRUISE_RATIO=%g' % (original, ratio),
                   'RESTORE_GCODE_STATE NAME=_wmp_attention_shake MOVE=0']
        logging.info('Attention shake (%s): %s axis, %g Hz, +-%s mm, %d x %d strokes, accel %g',
                     strength, axis, SHAKE_HZ, mm(half), SHAKE_BURSTS, strokes, accel)
        run = self.printer.lookup_object('gcode').run_script_from_command
        try:
            run('\n'.join(setup + moves + restore))
        except Exception:
            logging.exception('Attention shake failed; restoring the acceleration and G-code state')
            run('\n'.join(restore))

    def _shake_callback(self, now):
        with self.printer.lookup_object('gcode').get_mutex():
            self._shake(self.reactor.monotonic(), inline=True)

    def in_wait(self):
        """Called by a procedure that holds the G-code mutex while it waits."""
        now = self.reactor.monotonic()
        if self._shake_due is None:
            return
        due, self._shake_due = self._shake_due, None
        if now - due <= SHAKE_DUE_S:
            self._shake(now, inline=True)
