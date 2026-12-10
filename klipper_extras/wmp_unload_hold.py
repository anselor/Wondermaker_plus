# SPDX-License-Identifier: GPL-3.0-or-later
"""Keep the nozzle hot after a hand-fed Unload (WM-69, owner 2026-12-09).

An idle hand-fed Unload keeps its heater on through "Pull the filament out";
when it completes, the hold keeps the same target for HOLD_S and the screen
offers Load for the same head. The heater goes off on timeout, on Done or Stop
(WMP_UNLOAD_HOLD_END), and when anything else happens: a print running or
paused, another head mounted or the head unmounted, a head change, another Load
or Unload, homing or calibration, an openACE operation. A Load of the same head
takes the hot nozzle over without turning it off; a heater target changed by
someone else is left as it is. The hold is in memory only.

wait_for_removal is the "Pull the filament out" step of every hand-fed Unload.
"""
import logging

HOLD_S = 180.
WATCH_S = .5
REMOVAL_S = 180.
REASONS = {'printing': 'print', 'paused': 'print', 'head_change': 'head change', 'unmounted': 'head change',
           'toolhead': 'head change', 'other_unload': 'other operation', 'load_other_head': 'other operation',
           'calibration': 'calibration', 'homing': 'calibration', 'openace': 'openACE operation'}


def idle_status():
    return {'active': False, 'head': '', 'target': 0., 'remaining_s': 0., 'offer': '', 'ended': ''}


def status_of(material):
    hold = getattr(material, '_unload_hold', None)
    return hold.status() if hold is not None else idle_status()


def wait_for_removal(material, head, presence, checkpoint):
    """Wait up to REMOVAL_S for the head sensor to read empty; True when stopped."""
    reactor = material.printer.get_reactor()
    deadline = reactor.monotonic() + REMOVAL_S
    material.filament_operation.update(message="Pull the filament out of Head %d" % (head + 1))
    checkpoint("removing")
    while presence(reactor.monotonic()) != "empty":
        attention = getattr(material, "_attention", None)
        if attention is not None:
            attention.in_wait()
        if material.filament_operation.get("cancel_requested"):
            return True
        if reactor.monotonic() >= deadline:
            break
        reactor.pause(reactor.monotonic() + .25)
    return False


class UnloadHold:
    def __init__(self, material):
        self.material = material
        self.printer = material.printer
        self.hold = None
        self.last = idle_status()
        self._timer = None
        self.printer.lookup_object('gcode').register_command(
            'WMP_UNLOAD_HOLD_END', self.cmd_END, desc='Turn the heater off that an Unload kept hot')
        self.printer.register_event_handler('klippy:ready', self.handle_ready)

    def handle_ready(self):
        reactor = self.printer.get_reactor()
        if self._timer is None:
            self._timer = reactor.register_timer(self._watch, reactor.NEVER)

    @staticmethod
    def eligible(action, plan, heats_nozzle):
        """An idle hand-fed Unload that heated the nozzle; never during a pause."""
        return (action == 'unload' and bool(heats_nozzle) and not plan.get('paused_direct')
                and not plan.get('pause_origin') and plan.get('service', {}).get('return_head') is None)

    def start(self, head, heater, target):
        now = self.printer.get_reactor().monotonic()
        operation = getattr(self.material, 'filament_operation', {}) or {}
        self.hold = {'head': head, 'heater': heater, 'target': float(target),
                     'deadline': now + HOLD_S, 'operation': operation.get('id')}
        if self._timer is not None:
            self.printer.get_reactor().update_timer(self._timer, now + WATCH_S)

    def status(self, now=None):
        if self.hold is None:
            return dict(self.last)
        if now is None:
            now = self.printer.get_reactor().monotonic()
        return {'active': True, 'head': self.hold['head'], 'target': self.hold['target'],
                'remaining_s': round(max(0., self.hold['deadline'] - now), 1), 'offer': 'load', 'ended': ''}

    def end(self, reason, heater_off=True):
        hold, self.hold = self.hold, None
        if hold is None:
            return
        self.last = dict(idle_status(), head=hold['head'], target=hold['target'], ended=reason)
        logging.info('Unload hold on %s ended: %s', hold['head'], reason)
        if heater_off:
            try:
                self.printer.lookup_object('heaters').lookup_heater(hold['heater']).set_temp(0.)
            except Exception:
                logging.exception('Unload hold: could not turn %s off', hold['heater'])

    def cmd_END(self, gcmd):
        if self.hold is not None:
            self.end('done')
            gcmd.respond_info('Heater off.')

    def _status(self, name, now):
        obj = self.printer.lookup_object(name, None)
        return obj.get_status(now) if obj is not None else {}

    def _end_reason(self, now):
        """(reason, turn the heater off) when the hold must end, else None."""
        hold = self.hold
        if now >= hold['deadline']:
            return 'timeout', True
        if (self._status(hold['heater'], now).get('target') or 0.) != hold['target']:
            return 'heater changed', False
        if self._status('print_stats', now).get('state') in ('printing', 'paused') \
                or self._status('pause_resume', now).get('is_paused') is True:
            return 'print', True
        if self.material._attachment(now) != {'state': 'attached', 'head': hold['head']} \
                or (getattr(self.material, 'toolhead_operation', {}) or {}).get('state') in ('pending', 'running'):
            return 'head change', True
        operation = getattr(self.material, 'filament_operation', {}) or {}
        if operation.get('state') in ('pending', 'running') and operation.get('id') != hold['operation']:
            if operation.get('action') == 'load' and operation.get('head') == hold['head']:
                return 'load', False
            return 'other operation', True
        recovery = self._status('wmp_recovery', now)
        if recovery.get('calibration_active') or recovery.get('homing'):
            return 'calibration', True
        if self._status('openace', now).get('operation') is not None:
            return 'openACE operation', True
        return None

    def _watch(self, now):
        # Reactor timer: an error ends the hold with the heater off; never a shutdown.
        if self.hold is None:
            return self.printer.get_reactor().NEVER
        try:
            ending = self._end_reason(now)
        except Exception:
            logging.exception('Unload hold watch failed')
            ending = ('error', True)
        if ending is not None:
            self.end(*ending)
            return self.printer.get_reactor().NEVER
        return now + WATCH_S
