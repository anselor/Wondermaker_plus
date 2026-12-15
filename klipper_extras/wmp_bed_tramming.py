# SPDX-License-Identifier: GPL-3.0-or-later
"""Bed tramming stages around the screw sweep: nozzle cleaning and bed access.

The cleaning stage heats the probing head and brings it to the front for a
brass brush. Its heater stays on until the next measurement ends, or until
CLEAN_TIMEOUT passes without one. After a measurement that asks for any screw
turn, the bed is lowered 50 mm with the head over its centre, so the plate
can be removed and the nuts under the bed stay reachable.
"""
import logging
import re

CLEAN_TIMEOUT = 600.
# Plate removal: lower the bed this far below the probing height, with
# the head over the bed centre.
LOWER_BY = 50.
CENTRE = (150., 150.)


def heater_name(head):
    return 'extruder' if head == 0 else 'extruder%d' % head


MIN_TURN_MINUTES = 5


def needs_adjustment(rows):
    """A non-reference screw needs at least 5 clock minutes (30 degrees).

    Smaller turns are below what a person can make by hand; keep this in
    step with kMinTurnMinutes in stock_bed_level.hpp.
    """
    for row in rows or ():
        if row.get('reference') or row.get('failed'):
            continue
        match = re.fullmatch(r'(\d+):(\d+)', str(row.get('turns', '')))
        if match is None or int(match.group(1)) * 60 + int(match.group(2)) >= MIN_TURN_MINUTES:
            return True
    return False


class BedTrammingStages:
    def __init__(self, printer, gcode, scrub):
        self.printer, self.gcode, self.scrub = printer, gcode, scrub
        self.heater = None  # Heater the cleaning stage turned on.
        self._timer = None
        self.expired = None  # Called after the unattended timeout cooled the head.

    def _run(self, script):
        self.gcode.run_script_from_command(script)

    @staticmethod
    def _format(value):
        return ('%f' % value).rstrip('0').rstrip('.')

    def clean(self, head, check_cancel):
        """Heat head and move it to the front scrub position; leave it hot."""
        self.cool()
        name = heater_name(head)
        temp = self._format(self.scrub.temp)
        self.heater = name  # Recorded first: a partial failure must still cool it.
        try:
            self._run('SET_HEATER_TEMPERATURE HEATER=%s TARGET=%s' % (name, temp))
            check_cancel('before cleaning position')
            self._run('G90')
            self._run('G1 Z%s F1800' % self._format(self.scrub.z))
            self._run('_WMP_XY_TRAVEL X=%s Y=%s HOT=1' % (self._format(self.scrub.x), self._format(self.scrub.y)))
            self._run('M400')
            check_cancel('before cleaning heat-up')
            self._run('TEMPERATURE_WAIT SENSOR=%s MINIMUM=%s' % (name, self._format(self.scrub.temp - 5.)))
        except Exception:
            self.cool()
            raise
        reactor = self.printer.get_reactor()
        self._timer = reactor.register_timer(self._expire, reactor.monotonic() + CLEAN_TIMEOUT)
        return self._format(self.scrub.temp)

    def _expire(self, eventtime):
        logging.info('Bed tramming: cleaning heater turned off after %d s unattended', CLEAN_TIMEOUT)
        self._timer = None
        self.cool()
        if callable(self.expired):
            self.expired()
        return self.printer.get_reactor().NEVER

    def ready_to_measure(self, head):
        """Keep a cleaned probing head at temperature; cool any other."""
        self._cancel_timer()
        if self.heater is None:
            return
        if self.heater != heater_name(head):
            self.cool()
            return
        self._run('TEMPERATURE_WAIT SENSOR=%s MINIMUM=%s' % (self.heater, self._format(self.scrub.temp - 5.)))

    def _cancel_timer(self):
        if self._timer is not None:
            self.printer.get_reactor().unregister_timer(self._timer)
            self._timer = None

    def cool(self):
        """Turn off the cleaning heater; never raises."""
        self._cancel_timer()
        name, self.heater = self.heater, None
        if name is None:
            return
        try:
            heaters = self.printer.lookup_object('heaters')
            heaters.lookup_heater(name).set_temp(0.)
        except Exception:
            logging.exception('Bed tramming: unable to turn off %s', name)

    def lower_bed(self):
        """Lower the bed LOWER_BY mm (Z grows downward) and centre the head.

        Room to lift the plate off while the screw nuts under the bed stay
        reachable; the bottom of travel would hide them.
        """
        toolhead = self.printer.lookup_object('toolhead')
        now = self.printer.get_reactor().monotonic()
        status = toolhead.get_status(now)
        z = min(status['position'][2] + LOWER_BY, status['axis_maximum'][2])
        self._run('G90')
        self._run('G1 Z%s F1800' % self._format(z))
        self._run('_WMP_XY_TRAVEL X=%s Y=%s' % (self._format(CENTRE[0]), self._format(CENTRE[1])))
        self._run('M400')
