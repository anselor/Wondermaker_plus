# SPDX-License-Identifier: GPL-3.0-or-later
"""Establish Y at a repeatable X position, without moving Z or changing tools."""
import logging
try:
    from .wmp_stop_points import check_operation_boundary
except ImportError:
    from wmp_stop_points import check_operation_boundary


class XYHoming:
    CORNER_DISTANCE = 10.
    BACKOFF = 5.
    REPEAT_TOLERANCE = .25
    UNTIMED_REPEATS = 2
    # The first fixed-X tap travels about BACKOFF (4.84-4.99 mm in every home
    # logged 2026-12-07..09). Farther off, Y moved between the preliminary Y
    # home and the check: steps lost during the X home (WM-75).
    SHIFT_TOLERANCE = 1.
    # X homing is multi-MCU (endstop on EX_T): the host relays the trigger, so
    # host delay becomes travel past the switch. Warn above this.
    X_OVERSHOOT_WARN_MM = 1.

    def __init__(self, printer):
        self.printer = printer
        self.gcode = printer.lookup_object('gcode')
        self.gcode.register_command('_WMP_HOME_XY', self.cmd_home,
                                    desc='Home Y, then X, then verify Y at a fixed X position')
        register = getattr(printer, 'register_event_handler', None)
        if register is not None:
            register('homing:homing_move_end', self.note_homing_move)

    def note_homing_move(self, hmove):
        """Log trigger and halt of every X homing move; never fails homing."""
        try:
            positions = [sp for sp in hmove.stepper_positions if sp.endstop_name == 'x']
            if not positions:
                return
            over = {sp.stepper_name: (sp.halt_pos - sp.trig_pos) * sp.stepper.get_step_dist() for sp in positions}
            # CoreXY: X is the mean of the two motors.
            overshoot = abs(sum(over.values()) / len(over))
            level = logging.WARNING if overshoot > self.X_OVERSHOOT_WARN_MM else logging.INFO
            logging.log(level, 'X homing move: overshoot %.3f mm past the trigger%s; steps %s', overshoot,
                        ' (the X endstop is on another MCU; host delay adds travel past the switch)'
                        if level == logging.WARNING else '',
                        {sp.stepper_name: dict(start=sp.start_pos, trigger=sp.trig_pos, halt=sp.halt_pos)
                         for sp in positions})
        except Exception:
            logging.exception('X homing move: positions not readable')

    def cmd_home(self, gcmd, extra_guard=None):
        try:
            from .homing import Homing, HomingMove
        except ImportError:
            from homing import Homing, HomingMove
        return self._home(gcmd, Homing, HomingMove, extra_guard)

    def _home(self, gcmd, Homing, HomingMove, extra_guard=None):
        printer = self.printer
        toolhead = printer.lookup_object('toolhead')
        kin = toolhead.get_kinematics()
        xrail, yrail = kin.rails[:2]
        xhi, yhi = xrail.get_homing_info(), yrail.get_homing_info()
        if (xrail.get_name() != 'stepper_x' or yrail.get_name() != 'stepper_y'
                or not xhi.positive_dir or yhi.positive_dir):
            raise gcmd.error('Fixed-corner homing requires the WM X-positive/Y-negative configuration')
        material = printer.lookup_object('wm_material', None)
        generation = getattr(material, '_command_generation', None)
        sd = printer.lookup_object('virtual_sdcard', None)
        stats = printer.lookup_object('print_stats', None)
        print_handle = getattr(sd, 'current_file', None)
        print_file = getattr(stats, 'filename', None)
        print_session = getattr(material, 'session_id', None)
        is_cmd_from_sd = getattr(sd, 'is_cmd_from_sd', None)
        from_sd = callable(is_cmd_from_sd) and is_cmd_from_sd()

        def record_print_stop(label):
            # An ordinary Stop retires command generations immediately. It
            # must still name the completed axis, without admitting any more
            # movement. Never borrow a replacement job's cancellation.
            if (not from_sd or print_handle is None or material is None
                    or type(generation) is not int or not print_session or not print_file
                    or any(printer.lookup_object(owner, None) is not None
                           for owner in ('openace', 'AFC'))
                    or printer.lookup_object('virtual_sdcard', None) is not sd
                    or printer.lookup_object('print_stats', None) is not stats
                    or sd.current_file is not print_handle
                    or stats.filename != print_file
                    or getattr(material, 'session_id', None) != print_session
                    or getattr(material, '_command_generation', None) != generation + 1):
                return
            cancellation = material._cancellation()
            if (getattr(cancellation, '_coupling_finish_generation', None) == generation
                    and getattr(cancellation, '_print_cancel', {}).get('phase') == 'stopping'
                    and material._print_cancel_active()
                    and material.stop_requested() is not None):
                material.check_stop_point('xy_homing', label,
                    'XY homing stopped; Y reference unverified; Z unchanged')

        def guard(label="between XY homing moves"):
            if extra_guard is not None:
                extra_guard()
            if (printer.is_shutdown() or getattr(printer, 'quick_stop_flag', False)
                    or printer.lookup_object('wm_material', None) is not material):
                raise gcmd.error('XY homing interrupted')
            if getattr(material, '_command_generation', None) != generation:
                record_print_stop(label)
                raise gcmd.error('XY homing interrupted')
            check_operation_boundary(printer, label, 'xy_homing',
                                     'XY homing interrupted; Y reference unverified; Z unchanged')

        def native_home(axis):
            guard('before ' + axis + ' homing')
            command = self.gcode.create_gcode_command('G28', 'G28 ' + axis, {axis: ''})
            # Call the native homing implementation, not the macro override:
            # this routine owns XY only and must never trigger Z or tool pickup.
            printer.lookup_object('homing').cmd_G28(command)
            toolhead.wait_moves()
            guard('after ' + axis + ' homing')

        def move_to(**axes):
            guard()
            pos = list(toolhead.get_position())
            for axis, value in axes.items():
                pos['xyz'.index(axis)] = value
            toolhead.move(pos, yhi.retract_speed)
            toolhead.wait_moves()
            guard()

        try:
            # Only establishes front clearance for X homing. Its Y result is
            # replaced below; no dock travel may consume it as the final datum.
            gcmd.respond_info('XY homing: preliminary Y home, then X home')
            native_home('Y')
            native_home('X')
            reference_x = xhi.position_endstop - self.CORNER_DISTANCE
            if not xrail.get_range()[0] <= reference_x <= xrail.get_range()[1]:
                raise gcmd.error('Fixed X homing reference is outside travel limits')
            move_to(x=reference_x)
            state = Homing(printer)
            state.set_axes([1])
            endstops = yrail.get_endstops()
            printer.send_event('homing:home_rails_begin', state, [yrail])
            travels = []
            # The first contact replaces the preliminary Y datum; its travel
            # must NOT be compared with that discarded datum. Two subsequent
            # contacts verify the new reference at the same fixed X position.
            # Every approach is bounded to 10 mm at the stock slower speed.
            # The vendor MCU can report a contact time later than the steps it
            # ran, so the trigger maps beyond the halt. Such a tap stopped at
            # the switch but has no usable travel: repeat it, never use halt.
            untimed = 0
            tap = 0
            rehomed = False
            while tap < 3:
                move_to(y=toolhead.get_position()[1] + self.BACKOFF)
                toolhead.dwell(1.)
                toolhead.wait_moves()
                guard()
                when = toolhead.get_last_move_time()
                if any(es.query_endstop(when) for es, _ in endstops):
                    raise gcmd.error('Y homing failed: sensor remained triggered after 5 mm backoff')
                start = list(toolhead.get_position())
                start[1] = yhi.position_endstop + 2. * self.BACKOFF
                toolhead.set_position(start, homing_axes=[1])
                target = list(start)
                target[1] = yhi.position_endstop
                hmove = HomingMove(printer, endstops)
                hmove.homing_move(target, yhi.second_homing_speed)
                toolhead.wait_moves()
                guard()
                motor_positions = {sp.stepper_name: dict(
                    start=sp.start_pos, trigger=sp.trig_pos,
                    halt=getattr(sp, 'halt_pos', None), step_dist_mm=sp.stepper.get_step_dist())
                    for sp in hmove.stepper_positions}
                delta = {name: (p['trigger'] - p['start']) * p['step_dist_mm']
                         for name, p in motor_positions.items()}
                travel = abs((delta['stepper_x'] - delta['stepper_y']) * .5)
                halt_delta = {name: (p['halt'] - p['start']) * p['step_dist_mm']
                              for name, p in motor_positions.items() if p['halt'] is not None}
                halt_y_delta = ((halt_delta['stepper_x'] - halt_delta['stepper_y']) * .5
                                if 'stepper_x' in halt_delta and 'stepper_y' in halt_delta else None)
                logging.info('Fixed-X Y home x=%.5f tap=%d travel=%.6f motor_delta=%s '
                             'motor_positions_steps=%s trigger_y_delta_mm=%.6f halt_y_delta_mm=%s',
                             reference_x, tap + 1, travel, delta, motor_positions,
                             (delta['stepper_x'] - delta['stepper_y']) * .5, halt_y_delta)
                if any(p['halt'] is not None and abs(p['halt'] - p['start']) < abs(p['trigger'] - p['start'])
                       for p in motor_positions.values()):
                    untimed += 1
                    logging.warning('Fixed-X Y home tap=%d contact could not be timed (trigger beyond halt); '
                                    'repeat %d of %d: %s', tap + 1, untimed, self.UNTIMED_REPEATS, motor_positions)
                    if untimed > self.UNTIMED_REPEATS:
                        raise gcmd.error('Y homing failed: the Y endstop contact could not be timed. Home again.')
                    continue
                if hmove.check_no_movement() is not None or not .01 <= travel < 10.:
                    raise gcmd.error('Y homing failed: no valid movement before reference contact (%.5f mm)' % travel)
                if tap == 0 and abs(travel - self.BACKOFF) > self.SHIFT_TOLERANCE:
                    shift = abs(travel - self.BACKOFF)
                    if rehomed:
                        raise gcmd.error('Y homing failed: Y moved %.2f mm again after X was homed again. Check '
                                         'that nothing blocks the carriage and the belts, then home again.' % shift)
                    logging.warning('Fixed-X Y home: Y moved %.2f mm between the first Y home and the fixed-X '
                                    'check (steps lost during the X home); homing X again and repeating the check',
                                    shift)
                    gcmd.respond_info('Y moved %.2f mm during X homing; homing X again.' % shift)
                    rehomed = True
                    native_home('X')
                    move_to(x=reference_x)
                    continue
                if tap and not 4. <= travel <= 6.:
                    raise gcmd.error('Y homing failed: confirmation travelled %.5f mm; expected about 5 mm' % travel)
                travels.append(travel)
                if tap == 2 and abs(travels[2] - travels[1]) > self.REPEAT_TOLERANCE:
                    raise gcmd.error('Y homing failed: repeat contacts differ by %.5f mm' % abs(travels[2] - travels[1]))
                tap += 1
            state.trigger_mcu_pos = {sp.stepper_name: sp.trig_pos for sp in hmove.stepper_positions}
            state.adjust_pos = {}
            printer.send_event('homing:home_rails_end', state, [yrail])
            gcmd.respond_info('Y home verified at X=%.3f: first reference travel %.5f mm; repeat travel %.5f / %.5f mm' %
                              (reference_x, travels[0], travels[1], travels[2]))
        except Exception:
            # An interrupted/failed attempt has no trustworthy Y reference.
            # No persisted fault flag: a new explicit home can try again.
            kin.limits[1] = (1., -1.)
            raise
