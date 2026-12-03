# SPDX-License-Identifier: GPL-3.0-or-later
"""Collect a fresh four-screw sweep using the vendor probe and turn math."""

import copy
from math import isfinite

try:
    from .wmp_bed_level_measurements import completed_sweep, failed_corner
except ImportError:
    from wmp_bed_level_measurements import completed_sweep, failed_corner


class BedLevelSweep:
    # Leave room for the measured coordinate quantization of vendor 1.1.13.
    XY_TOLERANCE = .01

    def __init__(self, printer):
        self.printer = printer
        self._contacts = None
        self._point = None
        self._last_contact = None
        self._active = False
        self.result = {}
        printer.register_event_handler('probe:update_results', self._record_contact)

    def _record_contact(self, sample):
        if self._contacts is not None and self._point is not None:
            self._last_contact = tuple(sample[:3])
            self._contacts[self._point].append(self._last_contact)

    def configured_screws(self):
        tilt = self.printer.lookup_object('screws_tilt_adjust')
        screws = [(tuple(point), name) for point, name in tilt.screws]
        points = [tuple(point) for point in tilt.probe_helper.probe_points]
        try:
            completed_sweep(screws, points, [], None)
        except ValueError as error:
            raise self.printer.command_error(str(error))
        if not all(len(point) == 2 and all(isfinite(v) for v in point) for point in points):
            raise self.printer.command_error('Invalid bed screw coordinates')
        mid_x = (min(p[0] for p in points) + max(p[0] for p in points)) / 2.
        mid_y = (min(p[1] for p in points) + max(p[1] for p in points)) / 2.
        # In stock WM coordinates, X increases toward the left viewed from the front.
        corners = [int(x > mid_x) if y < mid_y else 3 - int(x > mid_x)
                   for x, y in points]
        if len(set(corners)) != 4:
            raise self.printer.command_error('Screw positions do not identify four plate corners')
        return screws, points, corners

    def run(self, *, ready_head, stop_requested, report_progress):
        """Measure an already positioned, homed printer under its caller's lock.

        The caller owns motion, prepares the probe head and refreshes its
        attachment observation. This method owns only its local probe session.
        """
        if self._active:
            raise self.printer.command_error('A bed-leveling sweep is already running')
        self.result = {}
        tilt = self.printer.lookup_object('screws_tilt_adjust')
        probe = self.printer.lookup_object('probe')
        gcode = self.printer.lookup_object('gcode')
        toolhead = self.printer.lookup_object('toolhead')
        now = self.printer.get_reactor().monotonic()
        if not all(axis in toolhead.get_status(now)['homed_axes'] for axis in 'xyz'):
            raise self.printer.command_error('Home XYZ before measuring bed level')
        active = self.printer.lookup_object('save_variables').allVariables.get('current_extruder')
        if type(active) is not int or not 0 <= active < 4 or active != ready_head:
            raise self.printer.command_error('The attached probe head could not be confirmed')
        session = probe.probe_session
        if session.multi_probe_pending:
            raise self.printer.command_error('Finish the current probe session first')
        screws, points, corners = self.configured_screws()
        command = gcode.create_gcode_command(
            '_WMP_BED_LEVEL', '_WMP_BED_LEVEL', {
                'SAMPLES': '3', 'SAMPLES_TOLERANCE_RETRIES': '0'})
        params = probe.get_probe_params(command)
        tolerance = float(params['samples_tolerance'])
        if not isfinite(tolerance) or tolerance < 0.:
            raise self.printer.command_error('Invalid sample tolerance')
        # The stock finalize method writes a new result dictionary into its
        # receiver. Use a private copy to preserve the console command state.
        comparison = copy.copy(tilt)
        comparison.max_diff = comparison.direction = None
        candidate = None
        self._contacts = [[] for _ in screws]
        self._last_contact = None

        def guard():
            if stop_requested() or getattr(self.printer, 'quick_stop_flag', False):
                raise self.printer.command_error('Bed-level measurement stopped')

        def finish(offsets, positions):
            nonlocal candidate
            guard()
            rows = completed_sweep(screws, points, self._contacts, positions,
                                   xy_tolerance=self.XY_TOLERANCE)
            if any(len(samples) != 3 for samples in self._contacts):
                raise self.printer.command_error('Incomplete bed-level samples')
            if any(row['repeatability'] > tolerance for row in rows):
                raise self.printer.command_error('Bed-level readings did not repeat')
            comparison.probe_finalize(offsets, positions)
            for index, row in enumerate(rows, 1):
                turn = comparison.results['screw%d' % index]
                row.update(direction=turn['sign'], turns=turn['adjust'],
                           reference=turn['is_base'], corner=corners[index - 1])
            candidate = rows

        # Create an independent helper so stock SCREWS_TILT_CALCULATE retains
        # its callbacks, points, and previous results across a failed wizard.
        helper = type(tilt.probe_helper)(tilt.config, finish, default_points=points)
        move_next = helper._move_next

        def advance(index):
            guard()
            report_progress(index + 1, len(points))
            move_next(index)
            guard()
            self._point = index

        helper._move_next = advance
        self._active = True
        try:
            try:
                guard()
                helper.start_probe(command)
                guard()
                if candidate is None:
                    raise self.printer.command_error('Bed-level measurements did not finish')
            finally:
                self._point = None
                # A command error can unwind the stock loop before its normal
                # cleanup. It was idle on entry and is owned while we hold the
                # caller's G-code lock.
                try:
                    toolhead.wait_moves()
                finally:
                    if session.multi_probe_pending:
                        session.end_probe_session()
            guard()
            self.result = {'state': 'complete', 'rows': candidate}
        except (self.printer.command_error, ValueError) as error:
            corner = failed_corner(screws, self._last_contact, xy_tolerance=self.XY_TOLERANCE)
            self.result = {'state': 'stopped' if stop_requested() else 'failed',
                           'error': str(error), 'corner': corner,
                           'contacts': [list(samples) for samples in self._contacts]}
            if self.result['state'] == 'failed':
                unstable = []
                for point, index, samples in zip(points, corners, self._contacts):
                    if len(samples) < 2 or any(
                            len(sample) != 3 or not all(isfinite(v) for v in sample)
                            or any(abs(actual - expected) > self.XY_TOLERANCE
                                   for actual, expected in zip(sample[:2], point))
                            for sample in samples):
                        continue
                    heights = [sample[2] for sample in samples]
                    spread = max(heights) - min(heights)
                    if spread > tolerance:
                        unstable.append({'corner': index, 'repeatability': spread})
                if unstable:
                    self.result['unstable'] = unstable
        finally:
            self._contacts = None
            self._active = False
        return self.result
