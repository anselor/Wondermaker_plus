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
    CORNER_NAMES = ('Front right', 'Front left', 'Rear left', 'Rear right')
    # Sets of three probes tried at one screw before the sweep fails.
    POINT_ATTEMPTS = 3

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
        # X=0,Y=0 is the front-left corner viewed from the front. The stock
        # screw names (screw1 at 6,6 is "front_right") are not used.
        # Corner index: 0 front right, 1 front left, 2 rear left, 3 rear right.
        corners = [int(x < mid_x) if y < mid_y else 3 - int(x < mid_x)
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
            raise self.printer.command_error('A bed tramming sweep is already running')
        self.result = {}
        tilt = self.printer.lookup_object('screws_tilt_adjust')
        probe = self.printer.lookup_object('probe')
        gcode = self.printer.lookup_object('gcode')
        toolhead = self.printer.lookup_object('toolhead')
        now = self.printer.get_reactor().monotonic()
        if not all(axis in toolhead.get_status(now)['homed_axes'] for axis in 'xyz'):
            raise self.printer.command_error('Home XYZ before bed tramming')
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
            good = [i for i in range(len(rows)) if i not in failed]
            if any(len(self._contacts[i]) != 3 for i in good):
                raise self.printer.command_error('Incomplete bed tramming samples')
            if any(rows[i]['repeatability'] > tolerance for i in good):
                raise self.printer.command_error('Bed-level readings did not repeat')
            if len(good) < 2:
                raise self.printer.command_error(
                    'Head %d readings did not repeat at %d screws. Clean the nozzle, then measure '
                    'again.' % (ready_head + 1, len(failed)))
            # The stock calculation compares every screw with its first one.
            # A screw without a steady reading is left out; the first steady
            # screw is the reference.
            comparison.screws = [tilt.screws[i] for i in good]
            # The stock config names these screws CW-M3, which the stock
            # calculation reads as "clockwise raises the bed". On the U1 a
            # clockwise turn tightens the screw and lowers the bed, so the
            # opposite hand of the same pitch gives the right direction.
            comparison.thread = tilt.thread ^ 1
            comparison.probe_finalize(offsets, [positions[i] for i in good])
            for index, row in enumerate(rows):
                row['corner'] = corners[index]
                if index in failed:
                    row.update(failed=True, reference=False)
                    continue
                turn = comparison.results['screw%d' % (good.index(index) + 1)]
                row.update(direction=turn['sign'], turns=turn['adjust'], reference=turn['is_base'])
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

        # Each screw gets up to POINT_ATTEMPTS sets of three probes. A set that
        # does not repeat (the stock probe's tolerance error, or a spread over
        # the tolerance) is discarded; the nozzle lifts, the probe re-zeroes
        # at the same screw and probes it again. Other screws are not redone.
        # A screw still unsteady after its last set is recorded with the median
        # of that set so the sweep goes on, and reported without an adjustment.
        run_probe = session.run_probe
        own_run_probe = 'run_probe' in vars(session)
        failed = set()

        def probe_screw(gcmd):
            point = self._point
            name = self.CORNER_NAMES[corners[point]]
            for attempt in range(1, self.POINT_ATTEMPTS + 1):
                guard()
                samples = self._contacts[point]
                del samples[:]
                kept = len(session.results)
                try:
                    run_probe(gcmd)
                    heights = [sample[2] for sample in samples]
                    if len(heights) == 3 and max(heights) - min(heights) <= tolerance:
                        return
                    del session.results[kept:]
                except self.printer.command_error as error:
                    if 'deviation too large' not in str(error):
                        raise
                guard()
                if attempt == self.POINT_ATTEMPTS:
                    heights = sorted(sample[2] for sample in samples)
                    if not heights:
                        raise self.printer.command_error('%s screw: no probe reading' % name)
                    failed.add(point)
                    del session.results[kept:]
                    x, y = points[point]
                    session.results.append([x, y, heights[len(heights) // 2]])
                    gcode.respond_info('Bed tramming: %s readings did not repeat in %d tries; '
                                       'measuring the other screws' % (name, self.POINT_ATTEMPTS))
                    return
                gcode.respond_info('Bed tramming: %s readings did not repeat; probing it again (%d of %d)'
                                   % (name, attempt + 1, self.POINT_ATTEMPTS))
                helper._raise_tool(False)
                toolhead.wait_moves()
                session.mcu_probe.home_zero()

        session.run_probe = probe_screw
        self._active = True
        try:
            try:
                guard()
                helper.start_probe(command)
                guard()
                if candidate is None:
                    raise self.printer.command_error('Bed-level measurements did not finish')
            finally:
                if own_run_probe:
                    session.run_probe = run_probe
                else:
                    del session.run_probe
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
            name = failed_corner(screws, self._last_contact, xy_tolerance=self.XY_TOLERANCE)
            index = next((corners[i] for i, (_, screw) in enumerate(screws) if screw == name), None)
            corner = None if name is None or index is None else self.CORNER_NAMES[index]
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
