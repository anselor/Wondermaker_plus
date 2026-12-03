"""Head identification: observe each head's UUID and save it to its slot file.

The workflow must confirm each physical pickup and final docking before commit.
The recovery extra exposes its command adapter; the native setup worker must
explicitly invoke it instead of the vendor identification sequence.
"""
import os
from pathlib import Path
import re
import stat
import tempfile
import uuid

try:
    from .wmp_openace_adapter import openace_local_owner
except ImportError:
    from wmp_openace_adapter import openace_local_owner


UUID_LINE = re.compile(rb'(?m)^([ \t]*canbus_uuid[ \t]*:[ \t]*)([0-9a-fA-F]{12})([ \t]*(?:[#;][^\r\n]*)?)(\r?\n|$)')


def atomic_write(path, content):
    previous = path.stat() if path.exists() else None
    fd, temporary = tempfile.mkstemp(prefix='.wmp-uuid-', dir=str(path.parent))
    try:
        with os.fdopen(fd, 'wb') as stream:
            stream.write(content)
            os.fchmod(stream.fileno(), stat.S_IMODE(previous.st_mode) if previous else 0o600)
            if previous:
                os.fchown(stream.fileno(), previous.st_uid, previous.st_gid)
            stream.flush()
            os.fsync(stream.fileno())
        os.replace(temporary, str(path))
        directory = os.open(str(path.parent), os.O_RDONLY)
        try:
            os.fsync(directory)
        finally:
            os.close(directory)
    finally:
        if os.path.exists(temporary):
            os.unlink(temporary)


class MappingTransaction:
    """Write the observed head UUIDs into wm_zru_thr<N>.cfg.

    Only the canbus_uuid line changes. Calibration, nozzle and filament
    settings stay with their head slot; nothing is remapped.
    """
    def __init__(self, directory, count):
        if type(count) is not int or not 1 <= count <= 4:
            raise ValueError('Identification requires one to four heads')
        self.directory = Path(directory).resolve()
        self.original = {}
        self.original_ids = set()
        self.staged = {}
        self.failure = ''
        self.committed = False
        self.changed = False
        for head in range(count):
            name = 'wm_zru_thr%d.cfg' % head
            content = self._read(name)
            identity = self._identity(name, content)
            if identity in self.original_ids:
                raise ValueError('Two head configuration files use the same canbus_uuid')
            self.original_ids.add(identity)
            self.original[name] = content

    @staticmethod
    def _identity(name, content):
        matches = list(UUID_LINE.finditer(content))
        if len(matches) != 1 or len(re.findall(rb'(?m)^[ \t]*canbus_uuid[ \t]*:', content)) != 1:
            raise ValueError(name + ' needs exactly one canbus_uuid line')
        return matches[0].group(2).decode().lower()

    def _read(self, name):
        path = self.directory / name
        if path.is_symlink() or not path.is_file():
            raise ValueError('Head configuration file is missing: ' + name)
        return path.read_bytes()

    def fail(self, message):
        # A later stage cannot clear an earlier failure.
        if not self.failure:
            self.failure = str(message) or 'Identification failed'

    def stage(self, head, identity):
        if self.failure or self.committed:
            raise ValueError(self.failure or 'Identification already saved')
        if type(head) is not int or not 0 <= head < len(self.original):
            self.fail('Invalid physical head index')
            raise ValueError(self.failure)
        if not isinstance(identity, str) or not re.fullmatch(r'[0-9a-fA-F]{12}', identity):
            self.fail('Head %d did not report a valid UUID' % (head + 1))
            raise ValueError(self.failure)
        identity = identity.lower()
        if identity not in self.original_ids:
            self.fail('Head %d reports a UUID that is not in the head configuration' % (head + 1))
        elif any(other != head and value == identity for other, value in self.staged.items()):
            self.fail('Two heads report the same UUID')
        if self.failure:
            raise ValueError(self.failure)
        self.staged[head] = identity

    def commit(self, final_dock_confirmed=False):
        """Write changed files, read each back, and report whether any changed."""
        if self.failure or self.committed:
            raise ValueError(self.failure or 'Identification already saved')
        if final_dock_confirmed is not True or len(self.staged) != len(self.original):
            self.fail('Every head must be picked up and docked before saving')
            raise ValueError(self.failure)
        written = []
        current = {}
        try:
            for head, name in enumerate(self.original):
                current[name] = content = self._read(name)
                self._identity(name, content)
                replacement = UUID_LINE.sub(
                    lambda m: m.group(1) + self.staged[head].encode() + m.group(3) + m.group(4), content)
                if replacement == content:
                    continue
                written.append(name)
                atomic_write(self.directory / name, replacement)
                if self._read(name) != replacement:
                    raise ValueError('Saving ' + name + ' did not read back')
        except Exception as error:
            self.fail(str(error))
            for name in reversed(written):
                try:
                    atomic_write(self.directory / name, current[name])
                except OSError:
                    pass
            raise
        self.committed = True
        self.changed = bool(written)
        return written


class IdentificationCancelled(ValueError):
    """Expected unwind at a safe boundary, never inside a coupling stroke."""


def _identification_cancelled(error):
    return (isinstance(error, IdentificationCancelled)
            or getattr(error, 'wmp_identification_cancel', False) is True)


class IdentificationCommands:
    """Explicit attempts with queryable results and no automatic replay."""
    def __init__(self, printer, gcode, calibration):
        self.printer, self.gcode, self.calibration = printer, gcode, calibration
        self.operation = None
        self.failure = ''
        self.request_result = None
        self._request_scope = None

    @staticmethod
    def _current_actor():
        from greenlet import getcurrent
        return getcurrent()

    def _scope_owned(self, scope):
        # The command generation is the Stop fence: a print Stop or emergency
        # stop moves it on, and the running identification ends.
        return (self._request_scope is scope
                and getattr(scope['material'], '_command_generation', 0) == scope['generation']
                and (scope['operation'] is None or self.operation is scope['operation']))

    def handle_cancel(self, request):
        """Stop the head identification that is running now.

        Reactor intent only: no G-code mutex, hardware or publication.
        Request fields are ignored.
        """
        scope = self._request_scope
        if scope is None:
            request.send({'state': 'noop', 'message': 'Head identification is not running.'})
            return
        if scope['publishing']:
            request.send({'state': 'noop', 'message': 'Head assignments are being saved.'})
            return
        scope['cancel_requested'] = True
        if scope['operation'] is not None:
            scope['operation'].cancel_requested = True
        request.send({'state': 'requested', 'target_request': scope['request']})

    def check_operation_boundary(self, label):
        scope = self._request_scope
        if scope is None or scope['actor'] is not self._current_actor():
            return
        command_error = getattr(self.gcode, 'error', getattr(self.printer, 'command_error', ValueError))
        if not self._scope_owned(scope):
            raise command_error('Identification command ownership changed; inspect before recovery')
        operation = scope['operation']
        if operation is None or operation.state != 'running' or operation.cancel_cleanup or scope['publishing']:
            return
        # Real readiness, owner and machine faults take precedence over Cancel.
        try:
            operation._check()
        except ValueError as error:
            raise command_error(str(error)) from error
        if not self._scope_owned(scope):
            raise command_error('Identification command ownership changed; inspect before recovery')
        if scope['cancel_requested']:
            scope['cancel_phase'] = operation.cancel_phase = label[:160]
            # This exception crosses nested real G-code dispatchers. A plain
            # ValueError is an internal error there and shuts the printer down.
            error = command_error('Identification cancelled; stopped ' + label[:160])
            error.wmp_identification_cancel = True
            raise error

    def _begin_publication(self):
        self.check_operation_boundary('before saving head mapping')
        self._request_scope['publishing'] = True
        self.operation.publication_started = True

    def _openace_identification_hold(self):
        owner = openace_local_owner(self.printer)
        if owner is not None and (owner.operation is not None or owner.job_active):
            return 'Wait for openACE to finish before identifying heads'
        return ''

    def _migration_admission(self, material, session=None, fresh_action=False):
        """Live checks only; keeps the first failed reason for the caller."""
        self.migration_refusal = ''
        def refuse(reason):
            self.migration_refusal = reason[:256]
            return False
        try:
            now = self.printer.get_reactor().monotonic()
            if self.printer.is_shutdown(): return refuse('the printer is shut down')
            if getattr(self.printer, 'quick_stop_flag', False): return refuse('the printer was stopped')
            if self.calibration.active: return refuse('a calibration is running')
            if self.calibration.probe_editor.busy() is not False: return refuse('the probe editor is open')
            hold = self._openace_identification_hold()
            if hold: return refuse(hold)
            if self.printer.lookup_object('AFC', None) is not None: return refuse('AFC controls the heads')
            status = lambda name: self.printer.lookup_object(name).get_status(now)
            sd = self.printer.lookup_object('virtual_sdcard')
            if (status('print_stats').get('state') in ('printing', 'paused')
                    or status('pause_resume').get('is_paused') or sd.is_active()):
                return refuse('a print is running')
            if material._print_cancel_active(): return refuse('a print is being cancelled')
            if material._recovery_attempt_active(): return refuse('Continue is running')
            for name in ('filament_operation', 'toolhead_operation'):
                if getattr(material, name).get('state') in ('pending', 'running'):
                    return refuse('a filament or head change is running')
            variables = status('save_variables').get('variables', {})
            if not fresh_action and variables.get('fail_flag') != 0:
                return refuse('a head pickup failed')
            return True
        except (AttributeError, KeyError, TypeError, ValueError, OSError) as error:
            return refuse('printer state is unavailable: ' + str(error)[:160])

    def check_startup(self):
        """Report a head identification mode left set by an interrupted run."""
        try:
            now = self.printer.get_reactor().monotonic()
            saved = self.printer.lookup_object('save_variables').get_status(now)['variables']
            if saved.get('is_nozzle_setting') != 0:
                self.failure = ('Head identification was interrupted. Run Head identification '
                                'again to restore normal sensor checks.')
        except (OSError, ValueError, KeyError, TypeError, AttributeError) as error:
            self.failure = str(error)

    def get_status(self):
        result = self.operation.status() if self.operation else {
            'state': 'failed' if self.failure else 'idle', 'steps': [], 'failure': self.failure}
        result['protocol'] = 2
        result['cancel_protocol'] = 1
        result['openace_supported'] = openace_local_owner(self.printer) is not None
        scope = self._request_scope
        result['cancel_requested'] = bool(scope['cancel_requested'] if scope else getattr(self.operation, 'cancel_requested', False))
        result['cancel_phase'] = scope['cancel_phase'] if scope else getattr(self.operation, 'cancel_phase', '')
        result['publication_started'] = bool(scope['publishing'] if scope else getattr(self.operation, 'publication_started', False))
        if self.request_result is not None:
            result['request_result'] = dict(self.request_result)
        result['restart_required'] = bool(getattr(self.calibration, 'identification_blocked', False))
        return result

    def dispatch(self, gcmd):
        """SESSION and REQUEST are optional; REQUEST only labels the result."""
        session, request = gcmd.get('SESSION', ''), gcmd.get('REQUEST', '')
        result = dict(session=session, request=request, state='pending', error='')
        self.request_result = result
        try:
            self.run(gcmd)
        except Exception as error:
            result.update(state='failed' if self.operation is not None or self.failure else 'refused',
                          error=str(error)[:512])
            raise
        result['state'] = 'cancelled' if self.operation is not None and self.operation.state == 'cancelled' else 'complete'
        if result['state'] == 'cancelled':
            result['error'] = self.operation.failure

    def run(self, gcmd):
        if self._request_scope is not None:
            raise gcmd.error('Head identification command is already running')
        material = self.printer.lookup_object('wm_material', None)
        scope = {'request': gcmd.get('REQUEST', ''), 'actor': self._current_actor(),
                 'material': material, 'generation': getattr(material, '_command_generation', 0),
                 'operation': None, 'cancel_requested': False, 'cancel_phase': '', 'publishing': False}
        self._request_scope = scope
        try:
            return self._run(gcmd, scope)
        finally:
            if self._request_scope is scope:
                self._request_scope = None

    def _run(self, gcmd, scope):
        """Identify each head, write the observed UUIDs, and ask for a restart if any changed.

        MODE, CONFIRM_UNMOVED_SLOT_SETTINGS, SESSION and REQUEST from older
        screens are accepted and ignored.
        """
        if self.operation is not None and self.operation.state in ('pending', 'running'):
            raise gcmd.error('Head identification is already running.')
        if getattr(self.calibration, 'identification_blocked', False):
            raise gcmd.error('Restart Klipper so the new head IDs take effect, then identify again.')
        self.operation, self.failure = None, ''
        operation = None
        material = self.printer.lookup_object('wm_material', None)
        if material is not None and not self._migration_admission(material, fresh_action=True):
            raise gcmd.error('Head identification cannot start: ' + self.migration_refusal + '.')
        try:
            if material is not None:
                material._begin_explicit_physical_action('head identification')
            self.calibration.failure = ''
            now = self.printer.get_reactor().monotonic()
            saved = self.printer.lookup_object('save_variables').get_status(now)['variables']
            count = saved.get('thr_number')
            if type(count) is not int or not 1 <= count <= 4:
                raise ValueError('The configured head count (thr_number) is missing or invalid')
            directory = Path(self.printer.get_start_args()['config_file']).resolve().parent
            if material is None:
                raise ValueError('Head identification needs the WM+ filament module')
            def owned():
                return self._scope_owned(scope) and (operation is None or self.operation is operation)
            def admitted():
                if not owned():
                    self.migration_refusal = 'the printer was stopped'
                    return False
                return self._migration_admission(material)
            transaction = MappingTransaction(directory, count)
            def execute_owned(command):
                # Also fence M400 and failure cleanup after a Stop.
                if not owned():
                    raise ValueError('Head identification was stopped')
                self.gcode.run_script_from_command(command)
            def drain_owned():
                self.printer.lookup_object('toolhead').wait_moves()
                if not owned() or self.operation is not operation:
                    raise ValueError('Head identification was stopped')
                try:
                    from .wmp_stop_points import finish_cancelled_toolchange
                except ImportError:
                    from wmp_stop_points import finish_cancelled_toolchange
                operation.toolchange_cleanup = 'unconfirmed'
                operation.toolchange_cleanup = finish_cancelled_toolchange(
                    self.printer, lambda: owned() and self.operation is operation)
            operation = IdentificationSession(
                transaction, KlipperObservation(
                    self.printer, count, self.calibration,
                    admitted, lambda: self.migration_refusal),
                execute_owned, self.printer.invoke_shutdown,
                cleanup_owned=lambda: owned() and self.operation is operation,
                boundary=self.check_operation_boundary,
                begin_publication=self._begin_publication,
                drain=drain_owned)
            scope['operation'] = self.operation = operation
            operation.run()
            if transaction.changed:
                self.calibration.identification_blocked = True
                message = 'Head identification saved new head IDs. Restart Klipper to apply them.'
                if openace_local_owner(self.printer) is not None:
                    message += ' Check which filament each head holds after restarting.'
            else:
                message = 'Head identification complete. The head IDs did not change.'
            gcmd.respond_info(message)
        except Exception as error:
            if _identification_cancelled(error):
                if operation is not None and self.operation is operation and self._scope_owned(scope):
                    self.failure = operation.failure
                return
            message = str(error) or 'Head identification failed'
            if operation is not None and self.operation is operation:
                self.failure = message
            raise gcmd.error(message)


class KlipperObservation:
    """Read the setup preconditions without motion or inferred sensor defaults."""
    def __init__(self, printer, count, calibration, admit=None, refusal_reason=None):
        self.printer, self.count, self.calibration = printer, count, calibration
        self.admit = admit
        self.refusal_reason = refusal_reason

    def __call__(self):
        now = self.printer.get_reactor().monotonic()

        def status(name):
            obj = self.printer.lookup_object(name, None)
            return obj.get_status(now) if obj is not None else {}

        saved = status('save_variables').get('variables', {})
        docks = [status('filament_switch_sensor docked%d' % n).get('filament_detected')
                 for n in range(self.count)]
        hall = status('custom_hall').get('Raw')
        lock = status('filament_switch_sensor sensor_b').get('filament_detected')
        mounted = None
        if type(hall) in (int, float) and 3450 <= hall <= 6000:
            if hall < 4700 and lock is True:
                mounted = True
            elif hall >= 4700 and lock is False:
                mounted = False
        material = self.printer.lookup_object('wm_material', None)
        busy_reason = ''
        for name in ('filament_operation', 'toolhead_operation'):
            operation_state = getattr(material, name, {}).get('state')
            if operation_state in ('pending', 'running'):
                busy_reason = 'a filament or head change is running'
                break
        busy = bool(busy_reason)
        if not busy and self.printer.lookup_object('openace', None) is not None:
            ace = openace_local_owner(self.printer)
            if ace is not None and (ace.operation is not None or ace.job_active):
                busy, busy_reason = True, 'openACE is busy'
        sd = self.printer.lookup_object('virtual_sdcard', None)
        try:
            sd_reason = ('virtual_sdcard.is_active is not False' if sd.is_active() is not False else
                         'virtual_sdcard.is_cmd_from_sd is not False' if sd.is_cmd_from_sd() is not False else '')
            sd_idle = not sd_reason
        except (AttributeError, TypeError, ValueError) as error:
            sd_idle = False
            sd_reason = 'virtual_sdcard evidence unavailable: ' + type(error).__name__
        mode = saved.get('is_nozzle_setting')
        idle_reason = []
        def idle():
            state = status('print_stats').get('state')
            if state not in ('standby', 'complete', 'cancelled', 'error') or not sd_idle:
                idle_reason.append('a print is running')
            elif busy:
                idle_reason.append(busy_reason)
            elif self.calibration.active:
                idle_reason.append('a calibration is running')
            elif self.admit is not None and self.admit() is not True:
                idle_reason.append(str(self.refusal_reason())[:160] if self.refusal_reason else 'the printer is busy')
            return not idle_reason
        return dict(
            ready=not self.printer.is_shutdown(),
            idle=idle(), idle_reason=idle_reason[0] if idle_reason else '',
            paused=status('pause_resume').get('is_paused'),
            fault=saved.get('fail_flag'),
            recovery_ready=status('gcode_macro Z_HOMING').get('z_raise') == 1,
            docked=docks, mounted=mounted,
            homed_axes=status('toolhead').get('homed_axes', ''),
            identifying=(mode == 1) if type(mode) in (int, float) and mode in (0, 1) else None,
            # FINISH consumes the return-only success flag before this readback.
            # Its separate completion result is invalidated by the next BEGIN.
            toolchange_success=status('gcode_macro _WMP_TOOL_RETURN_BEGIN').get('completed_success') == 1)


class IdentificationSession:
    """Setup sequence with explicit sensor postconditions and sticky failure.

    observe() supplies fresh backend state; execute() must synchronously run the
    command or raise. The Klipper/UI adapter is separate. shutdown() is required
    when the identification-mode flag cannot be cleared after a failed stage.
    """
    def __init__(self, transaction, observe, execute, shutdown, cleanup_owned=None,
                 boundary=None, begin_publication=None, drain=None):
        self.transaction = transaction
        self.observe = observe
        self.execute = execute
        self.shutdown = shutdown
        self.cleanup_owned = cleanup_owned
        self.boundary = boundary or (lambda label: None)
        self.begin_publication = begin_publication or (lambda: None)
        self.drain = drain or (lambda: None)
        self.mode_cleanup = 'not_needed'
        self.toolchange_cleanup = 'not_needed'
        self.cancel_requested, self.cancel_phase, self.publication_started = False, '', False
        self.cancel_cleanup = False
        self.count = len(transaction.original)
        self.identities = [UUID_LINE.search(content).group(2).decode().lower()
                           for content in transaction.original.values()]
        self.steps = ['Prepare printer'] + ['Identify Head %d' % (n + 1) for n in range(self.count)] + ['Dock head', 'Save head mapping']
        self.completed = 0
        self.state = 'pending'
        self.failure = ''
        self.mode_may_be_set = False

    def status(self):
        return {'state': self.state, 'failure': self.failure,
                'mode_cleanup': self.mode_cleanup,
                'toolchange_cleanup': self.toolchange_cleanup,
                'steps': [{'number': n + 1, 'label': label,
                           'state': 'complete' if n < self.completed else
                           (self.state if self.state in ('failed', 'cancelled') else 'active') if n == self.completed and self.state != 'pending' else 'pending'}
                          for n, label in enumerate(self.steps)]}

    def _check(self):
        state = self.observe()
        if state.get('ready') is not True or state.get('idle') is not True or state.get('paused') is not False:
            raise ValueError('Head identification stopped: ' + (
                'the printer is not ready' if state.get('ready') is not True else
                str(state.get('idle_reason', 'the printer is busy'))[:160] if state.get('idle') is not True else
                'a print is paused'))
        if state.get('fault') != 0 or state.get('recovery_ready') is not True:
            raise ValueError('Resolve the toolhead fault or print recovery before identification: ' + ('fail_flag=' + repr(state.get('fault'))[:80] if state.get('fault') != 0 else 'Z_HOMING.z_raise is not 1'))
        docked = state.get('docked')
        if not isinstance(docked, list) or len(docked) != self.count or any(type(value) is not bool for value in docked):
            raise ValueError('Head dock sensor state is unavailable')
        if type(state.get('mounted')) is not bool:
            raise ValueError('Carriage attachment state is unavailable')
        return state

    def _owns_cleanup(self):
        # Callers without an ownership adapter retain the original behavior.
        # The managed adapter always supplies current request authority.
        if self.cleanup_owned is None:
            return True
        try:
            return self.cleanup_owned() is True
        except Exception:
            return False

    def _clear_failed_mode(self):
        if not self._owns_cleanup():
            self.mode_cleanup = 'unconfirmed'
            self.failure += '; unable to clear identification mode: owner changed; inspect identification mode before retrying'
            return
        try:
            # Non-motion cleanup only. Its command fence and post-readback
            # ownership checks must not clear or stop a replacement owner.
            self.execute('SAVE_VARIABLE VARIABLE=is_nozzle_setting VALUE=0')
            if not self._owns_cleanup():
                raise ValueError('owner changed during identification-mode cleanup')
            observed = self.observe()
            if not self._owns_cleanup():
                raise ValueError('owner changed during identification-mode readback')
            if observed.get('identifying') is not False:
                raise ValueError('Identification mode is still active or unknown')
            self.mode_may_be_set = False
            self.mode_cleanup = 'cleared'
        except Exception as cleanup_error:
            self.failure += '; unable to clear identification mode: ' + str(cleanup_error)
            owned = self._owns_cleanup()
            self.mode_cleanup = 'failed' if owned else 'unconfirmed'
            if owned:
                # Preserve existing shutdown for a genuine failure to clear
                # this request's mode, never as an old owner's fallback.
                self.shutdown(self.failure)

    def _command(self, command):
        self._check()
        self.boundary('before ' + command)
        self.execute(command)
        self.execute('M400')
        state = self._check()
        self.boundary('after ' + command)
        return state

    def _docked(self, state):
        if state['mounted'] or not all(state['docked']):
            raise ValueError('All heads must be seated and the carriage released')

    def _cancel(self, error):
        self.failure = str(error)
        self.cancel_cleanup = True
        self.transaction.fail(self.failure)
        if not self._owns_cleanup():
            self.state = 'failed'
            if self.mode_may_be_set:
                self.mode_cleanup = 'unconfirmed'
            self.failure += '; owner changed; cleanup unconfirmed'
            raise ValueError(self.failure)
        try:
            self.drain()
            if not self._owns_cleanup():
                raise ValueError('owner changed during cancellation drain')
            if self.mode_may_be_set:
                self._clear_failed_mode()
            if self.mode_may_be_set or not self._owns_cleanup():
                raise ValueError('identification mode cleanup was not confirmed')
            self.state = 'cancelled'
        except Exception as cleanup_error:
            self.state = 'failed'
            if self.mode_may_be_set and self.mode_cleanup == 'not_needed':
                self.mode_cleanup = 'unconfirmed'
            self.failure += '; ' + str(cleanup_error)
            raise ValueError(self.failure) from cleanup_error

    def run(self):
        if self.state != 'pending':
            raise ValueError('Identification cannot be resumed or repeated')
        self.state = 'running'
        try:
            state = self._check()
            if state.get('identifying') is not False:
                raise ValueError('Previous identification mode is unresolved')
            self._docked(state)
            if not set('xyz').issubset(state.get('homed_axes', '')):
                state = self._command('G28')
                if not set('xyz').issubset(state.get('homed_axes', '')):
                    raise ValueError('Homing completion was not confirmed')
            self._docked(self._command('PARK_CURRENT_TOOL'))
            # Set before dispatch so a lost/failed command reply still cleans up.
            self.mode_may_be_set = True
            if self._command('SAVE_VARIABLE VARIABLE=is_nozzle_setting VALUE=1').get('identifying') is not True:
                raise ValueError('Identification mode was not confirmed')
            self.completed += 1
            for physical in range(self.count):
                state = self._command('_CHANGE_TOOL T=%d' % physical)
                missing = [n for n, present in enumerate(state['docked']) if not present]
                if not state['mounted'] or len(missing) != 1 or state.get('toolchange_success') is not True:
                    raise ValueError('Pickup of Head %d was not confirmed' % (physical + 1))
                self.transaction.stage(physical, self.identities[missing[0]])
                self.completed += 1
            self._docked(self._command('PARK_CURRENT_TOOL'))
            if self._command('SAVE_VARIABLE VARIABLE=is_nozzle_setting VALUE=0').get('identifying') is not False:
                raise ValueError('Identification mode did not clear')
            self.mode_may_be_set = False
            self.completed += 1
            self._docked(self._check())
            self.begin_publication()
            written = self.transaction.commit(final_dock_confirmed=True)
            self.completed += 1
            self.state = 'complete'
            return written
        except Exception as error:
            if _identification_cancelled(error):
                self._cancel(error)
                raise
            self.failure = str(error) or 'Identification failed'
            self.state = 'failed'
            self.transaction.fail(self.failure)
            if self.mode_may_be_set:
                self._clear_failed_mode()
            raise
