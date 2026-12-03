# SPDX-License-Identifier: GPL-3.0-or-later
"""Physical printer execution only; no UI, persistence or filament-manager API."""
import math
import uuid
import copy


def pause_recipe(printer, now):
    """Printer-owned resume settings, separate from any manager's job state."""
    variables = printer.lookup_object('save_variables').get_status(now)['variables']
    mapping = [variables['box_modify_t%d_backup' % index] for index in range(4)]
    if any(type(head) is not int or not 0 <= head < 4 for head in mapping):
        raise ValueError('Paused tool mapping is invalid')
    resume = printer.lookup_object('gcode_macro RESUME').get_status(now)
    keys = ['resume_temperature%d' % index for index in range(4)] + ['resume_bed', 'zhop', 'fan', 'afan', 'airfan']
    recipe = {key: resume[key] for key in keys}
    if any(type(value) not in (int, float) or not math.isfinite(value) for value in recipe.values()):
        raise ValueError('Paused resume settings are invalid')
    return dict(mapping=mapping, resume=recipe)


class PausedHeadState:
    """Observe and fence paused printer intent; never restore a superseded job."""
    def __init__(self, printer):
        self.printer = printer
        self.file, self.snapshot = self._snapshot()

    def _snapshot(self):
        try:
            return self._read()
        except (AttributeError, KeyError, TypeError) as error:
            raise ValueError('Paused printer return state is unavailable') from error

    def _read(self):
        now = self.printer.get_reactor().monotonic()
        status = lambda name: self.printer.lookup_object(name).get_status(now)
        sd = self.printer.lookup_object('virtual_sdcard')
        if (status('print_stats').get('state') != 'paused'
                or status('pause_resume').get('is_paused') is not True
                or sd.is_active() or sd.is_cmd_from_sd()):
            raise ValueError('Wait for the print file to finish pausing')
        stream = getattr(sd, 'current_file', None)
        position = getattr(sd, 'file_position', None)
        if stream is None or stream.closed or type(position) is not int or position < 0:
            raise ValueError('Paused print file position is unavailable')
        if (not all(axis in status('toolhead').get('homed_axes', '') for axis in 'xyz')
                or status('wmp_recovery').get('z_reference_valid') is not True):
            raise ValueError('Paused head changes require a known XYZ frame; homing is not permitted')
        saved = self.printer.lookup_object('gcode_move').saved_states
        states = {}
        for name in ('PAUSE', 'PAUSEPARK', 'PAUSE_STATE'):
            state = saved.get(name)
            if (not isinstance(state, dict)
                    or any(type(state.get(key)) is not bool for key in ('absolute_coord', 'absolute_extrude'))
                    or any(type(state.get(key)) not in (int, float) or not math.isfinite(state[key]) or state[key] <= 0
                           for key in ('speed', 'speed_factor', 'extrude_factor'))):
                raise ValueError('Paused return state is unavailable')
            for key in ('base_position', 'last_position', 'homing_position'):
                values = state.get(key)
                if (not isinstance(values, (list, tuple)) or len(values) != 4
                        or any(type(value) not in (int, float) or not math.isfinite(value) for value in values)):
                    raise ValueError('Paused return coordinates are unavailable')
            states[name] = copy.deepcopy(state)
        return stream, dict(position=position, states=states, recipe=pause_recipe(self.printer, now))

    def check(self):
        stream, snapshot = self._snapshot()
        if stream is not self.file or snapshot != self.snapshot:
            raise ValueError('Paused print context changed during head service')


def _execute_e(printer, sequence, receipt, *, normalize_overrides=False, activate=None):
    """Shared physical execution for prevalidated internal E-only programs."""
    old_e = None
    if normalize_overrides:
        move = printer.lookup_object('gcode_move')
        old_e = float(move.get_status(printer.get_reactor().monotonic())['gcode_position'][3])
        if not math.isfinite(old_e):
            raise ValueError('Invalid extrusion coordinate')
    gcode = printer.lookup_object('gcode')
    name = ('WMP_FILAMENT_' if normalize_overrides else 'WMP_STEP_') + uuid.uuid4().hex
    saved, primary = False, None
    try:
        if activate is not None:
            gcode.run_script_from_command('ACTIVATE_EXTRUDER EXTRUDER=' + activate)
        gcode.run_script_from_command('SAVE_GCODE_STATE NAME=' + name)
        saved = True
        receipt['parser'] = 'unknown'
        gcode.run_script_from_command('M221 S100\nM220 S100\nM83' if normalize_overrides else 'M83')
        receipt.update(dispatch='submitted', barrier='unknown')
        gcode.run_script_from_command(sequence)
        gcode.run_script_from_command('M400')
        receipt.update(dispatch='completed', barrier='settled', settled_mm=receipt.get('requested_mm'))
    except Exception as error:
        primary = error
        receipt['reason'] = str(error)
    finally:
        # An exception after dispatch does not prove the queue is empty.
        if receipt['dispatch'] == 'submitted':
            try:
                gcode.run_script_from_command('M400')
                receipt['barrier'] = 'settled'
            except Exception as error:
                receipt['barrier'] = 'failed'
                if primary is None:
                    primary = error
        if saved:
            try:
                gcode.run_script_from_command('RESTORE_GCODE_STATE NAME=' + name + ' MOVE=0')
                if normalize_overrides:
                    # Vendor RESTORE omits base_position: restore logical E
                    # after restoring the saved flow factor. Never move E.
                    gcode.run_script_from_command('G92 E%.17g' % old_e)
                receipt['parser'] = 'restored'
            except Exception as error:
                receipt['parser'] = 'failed'
                if primary is None:
                    primary = error
            finally:
                printer.lookup_object('gcode_move').saved_states.pop(name, None)
    if primary is not None:
        receipt['reason'] = str(primary)
        primary.motion_result = receipt
        if 'execution_id' in receipt:
            primary.bounded_e_result = receipt
        raise primary.with_traceback(primary.__traceback__)
    return receipt


def run_extrusion_recipe(printer, sequence):
    """Execute a trusted recipe; its caller owns admission and material policy.

    Unlike a manual step, a recipe normalizes overrides and may contain G92.
    Its distances/rates are recipe policy, not the manual button's 50 mm limit.
    This does not restore physical filament position or select an ACE source.
    """
    receipt = dict(dispatch='not_submitted', settled_mm=None,
                   barrier='not_needed', parser='not_needed', reason='')
    return _execute_e(printer, sequence, receipt, normalize_overrides=True)


def withdrawal_evidence(motion, report, invocation, recipe):
    """Interpret this recipe invocation's completed phases, never inlet/grip.

    A command returning (or a later drain succeeding) cannot establish which
    recipe phases ran. Only matching post-barrier reports supply those facts.
    Cleanup failure does not erase an already proven completed phase.
    """
    if motion.get('dispatch') == 'not_submitted':
        return 'not_started'
    if motion.get('dispatch') not in ('submitted', 'completed'):
        return 'unknown'
    if (not isinstance(report, dict) or report.get('version') != 1
            or type(report.get('version')) is not int
            or not isinstance(invocation, str) or not invocation
            or report.get('invocation') != invocation or report.get('recipe') != recipe
            or recipe not in ('pla', 'abs', 'petg', 'soft')
            or report.get('prefix_barrier_ok') is not True):
        return 'unknown'
    forward, reverse, net = (report.get(key) for key in
                            ('completed_forward_mm', 'completed_reverse_mm', 'completed_e_mm'))
    if (any(type(value) not in (int, float) or not math.isfinite(value)
            for value in (forward, reverse, net)) or forward < 0 or reverse < 0
            or not math.isclose(net, forward - reverse, rel_tol=0., abs_tol=1e-6)):
        return 'unknown'
    sequence = report.get('sequence')
    if type(sequence) is not int:
        return 'unknown'
    if (sequence == 2 and report.get('phase') == 'done'
            and report.get('pending_suffix') is False and reverse > forward):
        return 'complete'
    if (sequence == 1 and report.get('phase') == 'before_final_pull'
            and report.get('pending_suffix') is True and forward > 0):
        return 'partial'
    return 'unknown'


class PrinterWithdrawal:
    """Prepared-head direct withdrawal, with caller-owned scope and cancellation."""
    def __init__(self, printer, attachment, plan, recipe, presence=None):
        self.printer, self.attachment = printer, attachment
        self.plan, self.recipe = plan, recipe
        self.presence = presence
        self.active = None
        printer.lookup_object('gcode').register_command('_WMP_WITHDRAWAL_CHECKPOINT', self.checkpoint_command)

    def checkpoint_command(self, gcmd):
        context = self.active
        if context is None or gcmd.get('ID') != context['invocation']:
            raise gcmd.error('Withdrawal checkpoint is outside its active invocation')
        if context['error'] is not None:
            raise context['error']
        try:
            context['check']()
        except Exception as error:
            # Some vendor macro dispatch paths swallow the raised exception.
            # Keep it for the synchronous provider to rethrow after cleanup.
            context['error'] = error
            raise

    def execute(self, head, execution_id, material, target_c, min_temp_c, max_temp_c, checkpoint):
        motion = dict(dispatch='not_submitted', barrier='not_needed', parser='not_needed', reason='')
        result = dict(execution_id=execution_id, head=head, dispatch='not_submitted',
                      withdrawal='not_started', barrier='not_needed', parser='not_needed', inlet='unknown', reason='')
        invocation = uuid.uuid4().hex
        context = dict(invocation=invocation, error=None)
        primary, recipe = None, None
        entered = False
        try:
            if self.active is not None or not callable(checkpoint):
                raise ValueError('Withdrawal needs an exclusive scoped checkpoint')
            if not isinstance(execution_id, str) or not execution_id:
                raise ValueError('Withdrawal execution identity is required')
            plan = self.plan(head, material, min_temp_c, max_temp_c, target_c)
            if plan.get('allowed') is not True or plan.get('required_target_c') != target_c:
                raise ValueError(plan.get('reason') or 'Withdrawal temperature was not prepared')
            recipe = self.recipe(material, min_temp_c, max_temp_c, target_c)['class']
            now = self.printer.get_reactor().monotonic()
            initial_state = self.printer.lookup_object('print_stats').get_status(now).get('state')
            paused = PausedHeadState(self.printer) if initial_state == 'paused' else None
            heater = 'extruder' if head == 'h0' else 'extruder' + head[1]
            def check():
                checkpoint()
                now = self.printer.get_reactor().monotonic()
                gcode = self.printer.lookup_object('gcode')
                sd = self.printer.lookup_object('virtual_sdcard')
                state = self.printer.lookup_object('print_stats').get_status(now).get('state')
                if (self.printer.is_shutdown() or getattr(self.printer, 'quick_stop_flag', False)
                        or not gcode.get_mutex().test() or sd.is_active() or sd.is_cmd_from_sd()
                        or state != initial_state or state not in ('standby', 'complete', 'cancelled', 'paused')):
                    raise ValueError('Withdrawal lost prepared printer context')
                if paused is not None:
                    paused.check()
                current = self.plan(head, material, min_temp_c, max_temp_c, target_c)
                if current.get('allowed') is not True or current.get('required_target_c') != target_c:
                    raise ValueError(current.get('reason') or 'Withdrawal recipe changed')
                if (self.attachment(now) != {'state': 'attached', 'head': head}
                        or self.printer.lookup_object('toolhead').get_status(now).get('extruder') != heater):
                    raise ValueError('Withdrawal requires the prepared head mounted and active')
                thermal = self.printer.lookup_object(heater).get_status(now)
                actual = thermal.get('temperature')
                if (thermal.get('target') != target_c or thermal.get('can_extrude') is not True
                        or type(actual) not in (int, float) or not math.isfinite(actual)
                        or abs(actual - target_c) > 3):
                    raise ValueError('Withdrawal requires the reviewed nozzle temperature')
            context['check'] = check
            self.active, entered = context, True
            check()
            _execute_e(self.printer,
                       '_TIP_SHAPE_MOVES CLASS=%s ACE_ASSIST=0 REPORT_ID=%s CHECKPOINT_ID=%s'
                       % (recipe, invocation, invocation), motion, normalize_overrides=True)
            if context['error'] is not None:
                raise context['error']
            check()
        except Exception as error:
            primary = context['error'] or error
        finally:
            if entered:
                self.active = None
            report = None
            if recipe is not None:
                try:
                    report = self.printer.lookup_object('gcode_macro _TIP_SHAPE_RETRACT').get_status(
                        self.printer.get_reactor().monotonic()).get('openace_phase_report')
                except Exception:
                    pass
            result.update(dispatch=motion['dispatch'], barrier=motion['barrier'], parser=motion['parser'],
                          withdrawal=withdrawal_evidence(motion, report, invocation, recipe))
            try:
                observed = self.presence(head, self.printer.get_reactor().monotonic()) if self.presence else 'unknown'
                result['inlet'] = {'loaded': 'present', 'empty': 'clear'}.get(observed, 'unknown')
            except Exception:
                pass
        if primary is None and result['withdrawal'] != 'complete':
            primary = ValueError('Withdrawal completion report is unavailable')
        if primary is not None:
            result['reason'] = str(primary)
            primary.manual_withdrawal_result = result
            raise primary.with_traceback(primary.__traceback__)
        return result


class PrinterMotion:
    def __init__(self, printer, attachment):
        self.printer = printer
        self.attachment = attachment

    @staticmethod
    def validate_move(head, mm, feed):
        if head not in ('h0', 'h1', 'h2', 'h3'):
            raise ValueError('Select an installed physical head')
        if (type(mm) not in (int, float) or not math.isfinite(mm) or mm == 0
                or not -50 <= mm <= 50 or type(feed) not in (int, float) or feed != 300):
            raise ValueError('Extrusion requires a nonzero distance within +/-50 mm at 300 mm/min')
    def check_move(self, head, mm, feed):
        self.validate_move(head, mm, feed)
        now = self.printer.get_reactor().monotonic()
        if self.attachment(now) != {'state': 'attached', 'head': head}:
            raise ValueError('Selected head attachment is not confirmed')
        physical = 'extruder' + (head[1] if head != 'h0' else '')
        extruder = self.printer.lookup_object(physical, None)
        if extruder is None or extruder.get_status(now).get('can_extrude') is not True:
            raise ValueError('Heat the selected nozzle before extruding or retracting')
        active = self.printer.lookup_object('toolhead').get_status(now).get('extruder')
        state = self.printer.lookup_object('print_stats').get_status(now).get('state')
        if state == 'paused' and active != physical:
            raise ValueError('Active extruder differs from mounted head during paused print')
        status = self.printer.lookup_object('gcode_move').get_status(now)
        flow, speed = status['extrude_factor'], status['speed_factor']
        if not all(type(v) in (int, float) and math.isfinite(v) and 0 < v <= 10 for v in (flow, speed)):
            raise ValueError('Invalid speed or extrusion override')
        return physical, active, flow, speed

    def move(self, head, mm, feed, execution_id):
        physical, active, flow, speed = self.check_move(head, mm, feed)
        receipt = dict(execution_id=execution_id, head=head, requested_mm=mm,
                       dispatch='not_submitted', settled_mm=None,
                       barrier='not_needed', parser='not_needed', reason='')
        return _execute_e(self.printer, 'G1 E%.17g F%.17g' % (mm / flow, feed / speed),
                          receipt, activate=physical if active != physical else None)


class PrinterHeadMotion:
    """Physical Take/Dock only; admission/coordination and journals are callers'.

    Pickup intentionally changes head offsets, flow calibration and active
    extruder. Restore caller modes/feed/limits, not the previous head's full
    coordinate or extrusion state. Paused execution additionally fences the
    original printer file/return intent; it never resumes the file.
    """
    def __init__(self, printer, attachment, guard=None, *, allow_paused=False):
        self.printer, self.attachment = printer, attachment
        self.guard = guard or (lambda: None)
        self.allow_paused = allow_paused
        self._paused_context = None

    def check_pause(self):
        if self._paused_context is not None:
            self._paused_context.check()

    def observe(self):
        observed = self.attachment(self.printer.get_reactor().monotonic())
        state, head = observed.get('state'), observed.get('head')
        if state == 'attached' and head in ('h0', 'h1', 'h2', 'h3'):
            return dict(state='attached', head=head)
        if state == 'empty' and head in ('', None):
            return dict(state='empty', head=None)
        return dict(state='unknown', head=None)

    def check(self, head, action):
        self.guard()
        if head not in ('h0', 'h1', 'h2', 'h3') or action not in ('take', 'dock'):
            raise ValueError('Invalid physical head action')
        now = self.printer.get_reactor().monotonic()
        state = self.printer.lookup_object('print_stats').get_status(now).get('state')
        if state == 'paused' and self.allow_paused:
            PausedHeadState(self.printer)
        elif state not in ('standby', 'complete', 'cancelled', 'error'):
            raise ValueError('Physical head changes currently require an idle printer')
        elif state == 'error' and self.printer.lookup_object('pause_resume').get_status(now).get('is_paused') is not False:
            raise ValueError('Physical head changes currently require an idle printer')
        sd = self.printer.lookup_object('virtual_sdcard', None)
        if (state == 'error' and (sd is None or getattr(sd, 'current_file', None) is not None)
                or sd is not None and (sd.is_active() or sd.is_cmd_from_sd())):
            raise ValueError('Wait for the print file to stop before changing heads')
        observed = self.observe()
        if observed['state'] == 'unknown':
            raise ValueError('Head attachment sensors disagree')
        if action == 'dock' and observed['state'] == 'attached' and observed['head'] != head:
            raise ValueError('Selected head is not mounted')
        macro = '_CHANGE_TOOL' if action == 'take' else 'PARK_CURRENT_TOOL'
        if self.printer.lookup_object('gcode_macro ' + macro, None) is None:
            raise ValueError('WM toolchange macro is unavailable')
        saved = self.printer.lookup_object('save_variables').get_status(now).get('variables', {})
        # A fault saved by an earlier change is not a refusal; the sensors decide.
        if saved.get('is_nozzle_setting', 0) != 0:
            raise ValueError('Head setup mode is on. Run Head identification to finish it.')
        return observed

    def _parser_state(self):
        now = self.printer.get_reactor().monotonic()
        gm = self.printer.lookup_object('gcode_move').get_status(now)
        state = dict(absolute=gm.get('absolute_coordinates'), absolute_e=gm.get('absolute_extrude'),
                     feed=gm.get('speed'), override=gm.get('speed_factor'),
                     acceleration=self.printer.lookup_object('toolhead').get_status(now).get('max_accel'))
        if (type(state['absolute']) is not bool or type(state['absolute_e']) is not bool
                or any(type(state[key]) not in (int, float) or not math.isfinite(state[key])
                       for key in ('feed', 'override', 'acceleration'))
                or state['feed'] <= 0 or not 0 < state['override'] <= 10 or state['acceleration'] <= 0):
            raise ValueError('Physical head parser state is unavailable')
        return state

    def move(self, head, action, execution_id):
        self._paused_context = None
        receipt = dict(execution_id=execution_id, head=head, action=action,
                       dispatch='not_submitted', barrier='not_needed', parser='not_needed',
                       attachment=dict(state='unknown', head=None), reason='')
        try:
            observed = self.check(head, action)
            receipt['attachment'] = observed
            now = self.printer.get_reactor().monotonic()
            self._paused_context = (PausedHeadState(self.printer)
                if self.printer.lookup_object('print_stats').get_status(now).get('state') == 'paused' else None)
            # Empty Dock is a truthful no-motion result. Same-head Take still
            # performs the existing activation/calibration procedure.
            if action == 'dock' and observed['state'] == 'empty':
                return receipt
            parser = self._parser_state()
        except Exception as error:
            receipt['reason'] = str(error)
            error.head_change_result = receipt
            raise
        dispatch = self.printer.lookup_object('gcode').run_script_from_command
        def run(command):
            self.guard()
            self.check_pause()
            dispatch(command)
        primary = None
        try:
            current = int(observed['head'][1]) if observed['state'] == 'attached' else 99
            run('SAVE_VARIABLE VARIABLE=current_extruder VALUE=%d' % current)
            receipt.update(dispatch='submitted', barrier='unknown', parser='unknown')
            run('_CHANGE_TOOL T=%d' % int(head[1]) if action == 'take' else 'PARK_CURRENT_TOOL')
            run('M400')
            receipt.update(dispatch='completed', barrier='settled')
        except Exception as error:
            primary = error
        finally:
            if receipt['dispatch'] == 'submitted':
                try:
                    run('M400')
                    receipt['barrier'] = 'settled'
                except Exception as error:
                    receipt['barrier'] = 'failed'
                    if primary is None:
                        primary = error
            if receipt['dispatch'] != 'not_submitted':
                receipt['parser'] = 'restored'
                for command in (
                        'SET_VELOCITY_LIMIT ACCEL=%.17g' % parser['acceleration'],
                        'M220 S%.17g' % (parser['override'] * 100),
                        'G1 F%.17g' % parser['feed'],
                        'G90' if parser['absolute'] else 'G91',
                        'M82' if parser['absolute_e'] else 'M83'):
                    try:
                        run(command)
                    except Exception as error:
                        # Failure to restore one field must not skip the others.
                        receipt['parser'] = 'failed'
                        if primary is None:
                            primary = error
        receipt['attachment'] = dict(state='unknown', head=None)
        try:
            self.guard()
            self.check_pause()
            receipt['attachment'] = self.observe()
            desired = dict(state='attached', head=head) if action == 'take' else dict(state='empty', head=None)
            saved = self.printer.lookup_object('save_variables').get_status(self.printer.get_reactor().monotonic()).get('variables', {})
            if receipt['attachment'] != desired or saved.get('fail_flag', 0) != 0:
                raise ValueError('Toolhead sensors did not confirm completion')
        except Exception as error:
            if primary is None:
                primary = error
        if primary is not None:
            receipt['reason'] = str(primary)
            primary.head_change_result = receipt
            raise primary.with_traceback(primary.__traceback__)
        return receipt
