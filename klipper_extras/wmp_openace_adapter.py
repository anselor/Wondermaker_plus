# SPDX-License-Identifier: GPL-3.0-or-later
"""Public openACE API translation. No coordinator, driver or private-state access."""
import copy
import re
try:
    from .wmp_observation import copy_status
except ImportError:
    from wmp_observation import copy_status


def openace_local_owner(printer):
    """Find the rebuild that uses local bounded printer services."""
    owner = printer.lookup_object('openace', None)
    if (owner is not None and getattr(owner, 'printer_services', None) is None
            and hasattr(owner, 'operation') and type(getattr(owner, 'job_active', None)) is bool):
        return owner
    return None


def foreign_motion_owner(printer):
    """AFC, or an openACE that is not the local rebuild, owns motion and saves."""
    return (printer.lookup_object('AFC', None) is not None
            or (printer.lookup_object('openace', None) is not None
                and openace_local_owner(printer) is None))


def openace_status(printer, eventtime=None, *, publication=False, read_only=False):
    """Reuse public telemetry only in an explicitly opted-in WM publication.

    Command admission uses the default fresh path, even during a publication.
    The material publisher owns the cache lifetime; no time-based cache exists.
    Owner identity fences replacement. Read-only consumers borrow the producer
    tree and must copy any mutable fields they retain or expose.
    """
    host = printer.lookup_object('openace')
    material = printer.lookup_object('wm_material', None) if publication else None
    cache = getattr(material, '_status_observation_cache', None)
    key = ('openace_public_status', read_only)
    if cache is not None:
        observed = cache.get(key)
        if observed is not None and observed[0] is host:
            return observed[1] if read_only else copy_status(observed[1])
    if eventtime is None:
        eventtime = printer.get_reactor().monotonic()
    raw = host.get_status(eventtime)
    if printer.lookup_object('openace', None) is not host:
        raise ValueError('openACE changed during status observation')
    if cache is not None:
        if read_only:
            cache[key] = (host, raw)
            return raw
        cache[key] = (host, copy_status(raw))
        return copy_status(cache[key][1])
    return raw


def openace_screen_context(printer, *, idle_status=False):
    """Optional cheap publication context; never use for action admission.

    Missing compact objects means an older producer. Malformed or replaced
    compact objects must fail instead of falling back to an old full report.
    """
    ui = printer.lookup_object('openace_ui', None)
    if ui is not None:
        names = ('openace_ui',)
        objects = (ui,)
    else:
        names = ('openace_live', 'openace_material_state')
        objects = tuple(printer.lookup_object(name, None) for name in names)
        if any(obj is None for obj in objects):
            return None
    host = printer.lookup_object('openace')
    cache_owner = printer.lookup_object('wm_material', None)
    cache = getattr(cache_owner, '_status_observation_cache', None)
    key = ('openace_screen_context',)
    cached = cache.get(key) if cache is not None else None
    identities = (host,) + objects
    if cached is not None and len(cached[0]) == len(identities) and all(a is b for a, b in zip(cached[0], identities)):
        return copy_status(cached[2 if idle_status else 1])
    now = printer.get_reactor().monotonic()
    if ui is not None:
        state = ui.get_status(now)
        if not isinstance(state, dict):
            raise ValueError('Invalid openACE screen context')
        # openace_ui moves its revision whenever its content changes, so the
        # derived context is reused across publications for the same objects.
        revision = state.get('revision')
        memo = getattr(cache_owner, '_openace_context_memo', None) if type(revision) is int else None
        if (memo is not None and memo[1] == revision and len(memo[0]) == len(identities)
                and all(a is b for a, b in zip(memo[0], identities))):
            registration, idle = memo[2], memo[3]
            memo = None  # already stored
        else:
            registration, idle = _derive_ui_context(state)
            memo = (identities, revision) if type(revision) is int else ()
    else:
        a, b = (obj.get_status(now) for obj in objects)
        if (not isinstance(a, dict) or not isinstance(b, dict)
                or not isinstance(a.get('session_id'), str) or not a['session_id']
                or b.get('session_id') != a['session_id']
                or type(b.get('legacy_session_id')) is not int
                or type(a.get('config_revision')) is not int or a['config_revision'] < 0
                or not isinstance(a.get('connected'), dict) or len(a['connected']) > 128
                or any(not isinstance(unit, str) or not unit or len(unit) > 64
                       or type(connected) is not bool for unit, connected in a['connected'].items())):
            raise ValueError('Invalid openACE screen context')
        registration = dict(session=b['legacy_session_id'], lifetime=a['session_id'],
                            config_revision=a['config_revision'], units=list(a['connected']))
        idle = dict(session_id=b['legacy_session_id'], config_revision=a['config_revision'])
        if 'operation' in a:
            idle['operation'] = copy_status(a['operation'])
        if 'job' in b:
            idle['job'] = copy_status(b['job'])
    if any(printer.lookup_object(name, None) is not obj for name, obj in
           zip(('openace',) + names, identities)):
        raise ValueError('openACE changed during screen observation')
    if ui is not None and memo is not None and cache_owner is not None:
        # Remember the derived pair until openace_ui moves its revision; a
        # status without a revision is derived on every call.
        cache_owner._openace_context_memo = memo + (registration, idle) if memo else None
    if ui is not None:
        # The memo and the observation cache share these objects and never
        # hand them out; each caller gets its own copy to enrich.
        if cache is not None:
            cache[key] = (identities, registration, idle)
        return copy_status(idle if idle_status else registration)
    if cache is not None:
        # Both display projections describe the same pair of producer reads.
        # Keep independent copies since some callers enrich their results.
        cache[key] = (identities, copy_status(registration), copy_status(idle))
    return idle if idle_status else registration


def _derive_ui_context(state):
    """Validate one openace_ui status and project the registration and idle views."""
    session, revision = state.get('session'), state.get('config_revision')
    units, job = state.get('units'), state.get('job')
    if (state.get('schema') != 1 or not isinstance(session, str) or not session
            or len(session) > 19 or any(ch not in '0123456789' for ch in session)
            or type(revision) is not int or revision < 0
            or not isinstance(units, list) or len(units) > 128
            or any(not isinstance(unit, dict) or not isinstance(unit.get('id'), str)
                   or not unit['id'] or len(unit['id']) > 64 for unit in units)
            or 'busy' not in state or state['busy'] is not None and not isinstance(state['busy'], dict)
            or not isinstance(job, dict) or type(job.get('active')) is not bool):
        raise ValueError('Invalid openACE screen context')
    registration = dict(session=int(session), lifetime=session, config_revision=revision,
                        units=[unit['id'] for unit in units])
    idle = dict(session_id=int(session), config_revision=revision,
                operation=copy_status(state['busy']), job=dict(active=job['active']))
    return registration, idle


def pre_admission_filament_refusal(result):
    """Narrow public execute refusal: no selected operation or work evidence.

    Only the synchronous execute response may correlate this shape to the
    requested source. Lookup/status/cancel/continue keep selected-source checks.
    """
    progress = result.get('progress')
    if not isinstance(progress, dict) or progress.get('steps', ()) not in ((), []):
        return False
    progress = {key: value for key, value in progress.items() if key != 'steps'}
    return (result.get('state') == 'refused'
            and result.get('waiting') is None and result.get('last_continuation') is None
            and progress == dict(phase='', temperature_c=None, target_c=None,
                                              ready_min_c=None, ready_max_c=None)
            and result.get('facts') == dict(loaded=None, withdrawal='unknown', removal_pending=None,
                motion_settled=None, assist_cleanup='unknown', parser='unknown', empty=None))


class OpenAceAdapter:
    def __init__(self, printer, motion, *, head_change=None, head_attachment=None, head_change_paused=False, withdrawal=None):
        self.printer = printer
        self.motion = motion
        self._head_change = head_change
        self._head_attachment = head_attachment
        self._head_change_paused = head_change_paused
        self._registered_api = None
        self._withdrawal = withdrawal

    @property
    def present(self):
        return self.printer.lookup_object('openace', None) is not None

    def _api(self):
        api = getattr(self.printer.lookup_object('openace', None), 'printer_services', None)
        if api is None or api is not self._registered_api:
            raise ValueError('openACE printer service is unavailable')
        return api

    def register(self):
        api = getattr(self.printer.lookup_object('openace', None), 'printer_services', None)
        if api is not None and api is not self._registered_api:
            api.register_provider(self)
            self._registered_api = api
        return api is not None

    def _manual_metadata_api(self):
        api = getattr(self.printer.lookup_object('openace', None), 'manual_filament', None)
        if api is None or not all(callable(getattr(api, name, None)) for name in ('begin', 'finish', 'lookup')):
            raise ValueError('openACE manual filament metadata service is unavailable')
        return api

    @property
    def manual_metadata_available(self):
        try:
            self._manual_metadata_api()
            return True
        except ValueError:
            return False

    _DIRECT_REPORT_COMMANDS = {"load": "OPENACE_LOADED_DIRECT",
                               "unload": "OPENACE_UNLOADED_DIRECT"}

    @property
    def direct_report_available(self):
        gcode = self.printer.lookup_object("gcode", None)
        handlers = getattr(gcode, "ready_gcode_handlers", {})
        return self.present and all(name in handlers for name in self._DIRECT_REPORT_COMMANDS.values())

    def report_direct_completion(self, head, action):
        if (head not in ("h0", "h1", "h2", "h3")
                or action not in self._DIRECT_REPORT_COMMANDS
                or not self.direct_report_available):
            raise ValueError("openACE hand-fed reporting is unavailable")
        command = self._DIRECT_REPORT_COMMANDS[action]
        self.printer.lookup_object("gcode").run_script_from_command("%s HEAD=%s" % (command, head))

    @property
    def jog_available(self):
        gcode = self.printer.lookup_object("gcode", None)
        return self.present and "OPENACE_JOG" in getattr(gcode, "ready_gcode_handlers", {})

    def jog(self, head, mm):
        if not self.jog_available:
            raise ValueError("This openACE version does not support assisted jogging")
        self.printer.lookup_object("gcode").run_script_from_command(
            "OPENACE_JOG HEAD=%s MM=%.17g SPEED=5" % (head, mm))

    @staticmethod
    def _manual_metadata_record(raw, request_id, head, role, handle=None):
        if (not isinstance(raw, dict) or raw.get('request_id') != request_id
                or raw.get('head') != head or raw.get('role') != role
                or not isinstance(raw.get('handle'), str) or not raw['handle']
                or handle is not None and raw['handle'] != handle
                or raw.get('state') not in ('pending', 'complete', 'failed', 'cancelled', 'unknown')
                or raw.get('metadata') not in ('loaded', 'empty', 'unknown')
                or not isinstance(raw.get('reason'), str)):
            raise ValueError('Uncorrelated manual filament metadata result')
        return copy.deepcopy(raw)

    def begin_manual_metadata(self, request_id, head, role):
        result = self._manual_metadata_api().begin(request_id=request_id, head=head, role=role)
        return self._manual_metadata_record(result, request_id, head, role)

    def finish_manual_metadata(self, observation, outcome):
        if outcome not in ('complete', 'failed', 'cancelled', 'unknown'):
            raise ValueError('Invalid manual filament outcome')
        result = self._manual_metadata_api().finish(observation['handle'], outcome=outcome)
        result = self._manual_metadata_record(result, observation['request_id'], observation['head'],
                                              observation['role'], observation['handle'])
        if result['state'] != outcome:
            raise ValueError('Manual filament metadata outcome differs from the reported result')
        return result

    def lookup_manual_metadata(self, request_id, head, role, handle=None):
        result = self._manual_metadata_api().lookup(request_id)
        if result is None:
            return None
        return self._manual_metadata_record(result, request_id, head, role, handle)

    @property
    def ready(self):
        try:
            self._api()
            return True
        except ValueError:
            return False

    @property
    def head_services_available(self):
        if not self.ready:
            return False
        try:
            from openace.interfaces.printer_service import HeadServiceRequest
            return callable(HeadServiceRequest) and callable(self._head_change)
        except ImportError:
            return False

    @property
    def head_paused_available(self):
        return self.head_services_available and self._head_change_paused

    # Only this adapter imports the optional public API types.
    def capabilities(self, head):
        from openace.interfaces.printer_service import BoundedECapabilities
        if head not in ('h0', 'h1', 'h2', 'h3'):
            raise ValueError('Unknown physical head')
        return BoundedECapabilities(1., 50., (300.,), forward=True, reverse=True, step_mm=1.)

    def execute(self, request):
        from openace.interfaces.printer_service import BoundedEResult
        problem = self.capabilities(request.head).problem(request)
        if problem:
            raise ValueError(problem)
        try:
            return BoundedEResult(**self.motion.move(request.head, request.distance_mm,
                                                   request.feed_mm_min, request.execution_id))
        except Exception as error:
            receipt = getattr(error, 'bounded_e_result', None)
            if isinstance(receipt, dict):
                error.bounded_e_result = BoundedEResult(**receipt)
            raise

    def head_change_capabilities(self, head, action):
        from openace.interfaces.printer_service import HeadChangeCapabilities
        supported = (head in ('h0', 'h1', 'h2', 'h3') and action in ('take', 'dock')
                     and callable(self._head_change) and callable(self._head_attachment))
        return HeadChangeCapabilities(supported=supported, idle=supported,
                                      paused=supported and self._head_change_paused, version=1)

    def head_attachment(self):
        from openace.interfaces.printer_service import HeadAttachment
        if not callable(self._head_attachment):
            return HeadAttachment('unknown')
        raw = self._head_attachment(self.printer.get_reactor().monotonic())
        if raw.get('state') == 'attached' and raw.get('head') in ('h0', 'h1', 'h2', 'h3'):
            return HeadAttachment('attached', raw['head'])
        if raw.get('state') == 'empty' and raw.get('head') in ('', None):
            return HeadAttachment('empty')
        return HeadAttachment('unknown')

    def execute_head_change(self, request):
        from openace.interfaces.printer_service import HeadAttachment, HeadChangeResult
        if not self.head_change_capabilities(request.head, request.action).supported:
            raise ValueError('Physical head service is unavailable')

        def translate(raw):
            if (raw.get('execution_id') != request.execution_id
                    or raw.get('head') != request.head or raw.get('action') != request.action):
                raise ValueError('Uncorrelated physical head result')
            fields = dict(raw)
            fields['attachment'] = HeadAttachment(**fields['attachment'])
            return HeadChangeResult(**fields)

        try:
            return translate(self._head_change(request.head, request.action, request.execution_id))
        except Exception as error:
            receipt = getattr(error, 'head_change_result', None)
            if isinstance(receipt, dict):
                # Keep WM+'s receipt for local recovery without inspecting the
                # public backend's request/result tracking.
                error.head_motion_result = receipt
                try:
                    error.head_change_result = translate(receipt)
                except (ValueError, TypeError, KeyError):
                    del error.head_change_result
            raise

    def manual_withdrawal_plan(self, head, material, min_temp_c=None, max_temp_c=None, target_c=None):
        from openace.interfaces.printer_service import ManualWithdrawalPlan
        if self._withdrawal is None:
            return ManualWithdrawalPlan(False, False, None, 'Physical withdrawal provider is unavailable')
        return ManualWithdrawalPlan(**self._withdrawal.plan(head, material, min_temp_c, max_temp_c, target_c))

    def execute_manual_withdrawal(self, request, checkpoint):
        from openace.interfaces.printer_service import ManualWithdrawalRequest, ManualWithdrawalResult
        if self._withdrawal is None or not isinstance(request, ManualWithdrawalRequest) or not callable(checkpoint):
            raise ValueError('Physical withdrawal requires a typed request and scoped checkpoint')
        api = self._api()
        def check():
            if self._api() is not api:
                raise ValueError('Withdrawal owner changed')
            checkpoint()
        def translate(raw):
            result = ManualWithdrawalResult(**raw)
            problem = result.correlation_problem(request)
            if problem:
                raise ValueError(problem)
            return result
        try:
            return translate(self._withdrawal.execute(request.head, request.execution_id, request.material,
                request.target_c, request.min_temp_c, request.max_temp_c, check))
        except Exception as error:
            raw = getattr(error, 'manual_withdrawal_result', None)
            if isinstance(raw, dict):
                try:
                    error.manual_withdrawal_result = translate(raw)
                except (ValueError, TypeError, KeyError):
                    del error.manual_withdrawal_result
            raise

    def _filament_api(self):
        host = self.printer.lookup_object('openace', None)
        api = getattr(host, 'filament_services', None)
        if api is None or any(not callable(getattr(api, method, None)) for method in
                              ('plan', 'execute', 'lookup', 'status', 'cancel', 'continue_operation')):
            raise ValueError('openACE Load/Unload service is unavailable')
        return host, api

    @property
    def filament_services_available(self):
        # Checked once per openACE host: on every status call the failing
        # package import alone cost about 1.5 ms on the board (WM-75).
        host = self.printer.lookup_object('openace', None)
        cached = getattr(self, '_filament_services_checked', None)
        if cached is not None and cached[0] is host:
            return cached[1]
        try:
            from openace.interfaces.filament_service import FilamentServicePlan, FilamentServiceResult
            self._filament_api()
            available = callable(FilamentServicePlan) and callable(FilamentServiceResult)
        except (ImportError, ValueError):
            available = False
        self._filament_services_checked = (host, available)
        return available

    def _check_filament_api(self, binding):
        """Kept for callers; the live owner is used as found."""

    def prepare_filament(self, session, request_id, head, action, source=None):
        """Return ephemeral binding plus a public reviewed plan; no physical work."""
        from openace.interfaces.filament_service import FilamentServiceRequest, FilamentServicePlan
        request = FilamentServiceRequest(session, request_id, head, action, source)
        binding = self._filament_api()
        raw = binding[1].plan(request)
        plan = FilamentServicePlan.from_status(raw.status() if isinstance(raw, FilamentServicePlan) else raw)
        # Refused/ambiguous plans retain their public choices for the UI. Only
        # run_filament admits execution, and it requires the reviewed allowed plan.
        return binding, request, plan.status()

    @staticmethod
    def _filament_result(raw, session, request_id, head, action, source,
                         backend_session=None, operation_id=None):
        from openace.interfaces.filament_service import FilamentServiceResult
        result = FilamentServiceResult.from_status(raw.status() if isinstance(raw, FilamentServiceResult) else raw)
        return copy.deepcopy(result.status())

    def run_filament(self, prepared):
        from openace.interfaces.filament_service import FilamentServicePlan
        binding, request, reviewed = prepared
        plan = FilamentServicePlan.from_status(reviewed)
        if not plan.supported or not plan.allowed:
            raise ValueError(plan.reason or 'openACE cannot run this Load or Unload now.')
        self._check_filament_api(binding)
        raw = binding[1].execute(request, plan.context)
        self._check_filament_api(binding)
        # Even an already-empty no-op is executed by the owner, which rechecks
        # current empty evidence. Never invent completion from a plan alone.
        from openace.interfaces.filament_service import FilamentServiceResult
        parsed = FilamentServiceResult.from_status(
            raw.status() if isinstance(raw, FilamentServiceResult) else raw).status()
        source = (request.source if pre_admission_filament_refusal(parsed)
                  and parsed['source'] == request.source else plan.selected_source)
        return self._filament_result(parsed, request.client_session, request.request_id,
            request.head, request.action, source, plan.backend_session)

    def lookup_filament(self, session, request_id, head, action, source,
                        backend_session=None, operation_id=None):
        binding = self._filament_api()
        raw = binding[1].lookup(session, request_id)
        self._check_filament_api(binding)
        if raw is None:
            return None  # An unavailable receipt never authorizes replay.
        return self._filament_result(raw, session, request_id, head, action, source,
                                     backend_session, operation_id)

    def _observe_filament(self, record, method):
        from openace.interfaces.filament_service import FilamentServiceResult
        previous = FilamentServiceResult.from_status(record)
        binding = self._filament_api()
        raw = getattr(binding[1], method)(previous.operation_id, previous.backend_session)
        self._check_filament_api(binding)
        return self._filament_result(raw, previous.client_session, previous.request_id,
            previous.head, previous.action, previous.source, previous.backend_session, previous.operation_id)

    def status_filament(self, record):
        return self._observe_filament(record, 'status')

    def assess_interrupted_filament(self, review, record):
        binding = self._filament_api()
        assess = getattr(binding[1], 'assess_interrupted', None)
        if assess is None:
            raise ValueError('Installed openACE cannot assess an earlier interrupted operation')
        result = assess(review, record)
        self._check_filament_api(binding)
        return copy.deepcopy(result)

    def cancel_filament(self, record):
        return self._observe_filament(record, 'cancel')

    def continue_filament(self, record, request_id):
        from openace.interfaces.filament_service import FilamentServiceResult, FilamentContinuationRequest
        previous = FilamentServiceResult.from_status(record)
        if previous.state != 'waiting' or previous.waiting is None:
            raise ValueError('No Load/Unload continuation is currently offered')
        offer = previous.waiting
        request = FilamentContinuationRequest(previous.operation_id, previous.backend_session,
                                              offer.continuation, offer.context, request_id)
        binding = self._filament_api()
        raw = binding[1].continue_operation(request.operation_id, request.backend_session,
                                            request.continuation, request.context, request.request_id)
        self._check_filament_api(binding)
        result = self._filament_result(raw, previous.client_session, previous.request_id,
            previous.head, previous.action, previous.source, previous.backend_session, previous.operation_id)
        return result

    def prepare(self, session, request_id, head, mm):
        from openace.interfaces.printer_service import ServiceRequest
        api = self._api()
        request = ServiceRequest(session, request_id, head, mm, 300.,
                                 kind='bounded_e' if mm < 0 else 'forward_e')
        plan = api.plan(request)
        if not plan.get('supported') or not plan.get('allowed'):
            raise ValueError(plan.get('reason') or 'Printer service refused')
        return request, plan['context']

    def prepare_head(self, session, request_id, head, action):
        from openace.interfaces.printer_service import HeadServiceRequest
        request = HeadServiceRequest(session, request_id, head, action)
        plan = self._api().plan(request)
        if plan.get('supported') is not True or plan.get('allowed') is not True:
            raise ValueError(plan.get('reason') or 'Head service refused')
        return request, plan['context']

    @staticmethod
    def _head_result(raw, session, request_id, head, action):
        if (not isinstance(raw, dict) or raw.get('version') != 1
                or raw.get('client_session') != session or raw.get('request_id') != request_id
                or raw.get('head') != head or raw.get('action') != action
                or raw.get('state') not in ('running', 'refused', 'complete', 'interrupted', 'unknown')):
            raise ValueError('Uncorrelated head service result')
        result = {key: copy.deepcopy(raw[key]) for key in (
            'state', 'reason', 'attachment', 'dispatch', 'barrier', 'parser',
            'motion_settled', 'assist_cleanup', 'operation_id', 'backend_session') if key in raw}
        if raw['state'] in ('complete', 'interrupted'):
            settled = (raw.get('motion_settled') is True
                       and raw.get('assist_cleanup') in ('confirmed', 'not_needed'))
            if (raw.get('parser') in ('failed', 'unknown')
                    or isinstance(raw.get('attachment'), dict) and raw['attachment'].get('state') == 'unknown'):
                settled = False
            # A failed provider barrier can be settled independently by the
            # backend's target barrier. Preserve that interrupted outcome;
            # it is still not successful execution or permission to replay.
            if raw['state'] == 'complete':
                desired = dict(state='attached', head=head) if action == 'take' else dict(state='empty', head=None)
                physical = (raw.get('dispatch'), raw.get('barrier'), raw.get('parser'))
                settled = (settled and raw.get('attachment') == desired and physical in (
                    ('completed', 'settled', 'restored'),
                    ('not_submitted', 'not_needed', 'not_needed')))
            if not settled:
                result.update(state='unknown', reason=raw.get('reason') or 'Head service completion is unconfirmed')
        return result

    def run_head(self, prepared):
        request, context = prepared
        return self._head_result(self._api().execute(request, context), request.client_session,
                                 request.request_id, request.head, request.action)

    def lookup_head(self, session, request_id, head, action):
        return self._head_result(self._api().lookup(session, request_id), session, request_id, head, action)

    def reverse_plan(self, session, head):
        """Observe current signed-service support; never persist or execute.

        Older public types may reject bounded_e, and current source conditions
        can make support unavailable. Neither result is cached permanently.
        """
        try:
            from openace.interfaces.printer_service import ServiceRequest
            request = ServiceRequest(session, 'wmp-reverse-capability', head, -1., 300., kind='bounded_e')
            plan = self._api().plan(request)
            return dict(supported=plan.get('supported') is True,
                        allowed=plan.get('allowed') is True,
                        reason=str(plan.get('reason') or ''))
        except Exception as error:
            return dict(supported=False, allowed=False, reason=str(error))

    @staticmethod
    def _result(raw, session, request_id, head, mm):
        if (not isinstance(raw, dict) or raw.get('client_session') != session
                or raw.get('request_id') != request_id or raw.get('head') != head
                or raw.get('requested_mm') != mm
                or raw.get('state') not in ('running', 'refused', 'complete', 'interrupted', 'unknown')):
            raise ValueError('Uncorrelated printer service result')
        # Public DTO translation ends here. Helper identity and private state
        # cannot be overwritten by fields added to a backend response.
        result = {key: raw[key] for key in ('state', 'reason', 'settled_mm',
                'motion_settled', 'assist_cleanup', 'operation_id', 'backend_session') if key in raw}
        if raw['state'] in ('complete', 'interrupted') and (
                raw.get('motion_settled') is not True
                or raw.get('assist_cleanup') not in ('confirmed', 'not_needed')
                or (raw['state'] == 'complete' and raw.get('settled_mm') != mm)):
            result.update(state='unknown', reason=raw.get('reason') or 'Filament movement cleanup is unconfirmed')
        return result

    def run(self, prepared):
        request, context = prepared
        raw = self._api().execute(request, context)
        return self._result(raw, request.client_session, request.request_id,
                            request.head, request.distance_mm)

    def lookup(self, session, request_id, head, mm):
        raw = self._api().lookup(session, request_id)
        return self._result(raw, session, request_id, head, mm)

    def stop(self, session, request_id, reason='Operator stopped filament movement'):
        api = self._api()
        result = api.lookup(session, request_id)
        if not result.get('operation_id') or not result.get('backend_session'):
            return {'state': 'unknown', 'reason': 'Operation result is unavailable'}
        return api.cancel(result['operation_id'], result['backend_session'], reason)

    @property
    def tool_maps_available(self):
        host = self.printer.lookup_object('openace', None)
        return callable(getattr(getattr(host, 'tool_maps', None), 'apply', None))

    @property
    def slot_assignments_available(self):
        host = self.printer.lookup_object('openace', None)
        return callable(getattr(getattr(host, 'tool_maps', None), 'assign_slots', None))

    @property
    def unit_adoption_available(self):
        host = self.printer.lookup_object('openace', None)
        return callable(getattr(getattr(host, 'tool_maps', None), 'adopt_unit', None))

    def tool_map_snapshot(self, *, publication=False):
        """Read only public status; no observation changes the backend table."""
        host = self.printer.lookup_object('openace', None)
        if host is None:
            raise ValueError('openACE is not installed')
        raw = openace_status(self.printer, publication=publication, read_only=True)
        revision = raw.get('config_revision')
        session = raw.get('session_id')
        table = raw.get('default_tool_map')
        if (type(revision) is not int or revision < 0
                or type(session) is not int or not isinstance(table, dict)):
            raise ValueError('openACE tool map status is unavailable')
        return copy.deepcopy(dict(session=session, config_revision=revision,
                                  table=table))

    def physical_assignment_snapshot(self, unit, registration):
        """Read the compact producer inventory without borrowing a UI cache."""
        ui = self.printer.lookup_object('openace_ui', None)
        if ui is None:
            return None
        state = ui.get_status(self.printer.get_reactor().monotonic())
        if (self.printer.lookup_object('openace_ui', None) is not ui
                or not isinstance(state, dict) or state.get('schema') != 1):
            return None
        editor = self.printer.lookup_object('openace_editor', None)
        if editor is None:
            return None
        metadata = editor.get_status(self.printer.get_reactor().monotonic())
        if self.printer.lookup_object('openace_editor', None) is not editor:
            return None
        try:
            session = int(state['session'])
            revision = state['config_revision']
            registered = metadata['units'][unit]
            if (metadata['session'] != state['session']
                    or metadata['revision'] != state['editor_revision']
                    or registered.get('replacement')
                    or registered.get(registration['field']) != registration['value']):
                return None
            row, = (row for row in state['units'] if row['id'] == unit)
            assignments = {}
            for slot in row['slots']:
                index, head = slot['index'], slot['head']
                key = '%s:%d' % (unit, index)
                if (type(index) is not int or not 0 <= index < 4 or key in assignments
                        or head not in (None, 'h0', 'h1', 'h2', 'h3')):
                    return None
                assignments[key] = head
            if type(revision) is not int or not assignments:
                return None
        except (KeyError, TypeError, ValueError):
            return None
        return session, revision, assignments

    def apply_tool_map(self, session, expected_revision, changes):
        """Called under the G-code mutex by WM+ command dispatch.

        The caller owns request persistence and result presentation. In
        particular, an unknown result must never be automatically resubmitted.
        Mapping support is independent of bounded-E provider registration.
        """
        return self._apply_mapping('apply', session, expected_revision, changes)

    def apply_slot_assignments(self, session, expected_revision, changes):
        """Submit one slot-to-head edit, leaving tool IDs to openACE."""
        return self._apply_mapping('assign_slots', session, expected_revision, changes)

    def adopt_unit(self, session, expected_revision, candidate):
        """Commit the unit name and physical assignments in one producer call."""
        return self._apply_mapping('adopt_unit', session, expected_revision, candidate)

    def _apply_mapping(self, method, session, expected_revision, changes):
        host = self.printer.lookup_object('openace', None)
        apply = getattr(getattr(host, 'tool_maps', None), method, None)
        if not callable(apply):
            raise ValueError('openACE atomic mapping is unavailable')
        if type(session) is not int or type(expected_revision) is not int:
            raise ValueError('Invalid tool map context')
        snapshot = self.tool_map_snapshot()
        if snapshot['session'] != session or snapshot['config_revision'] != expected_revision:
            raise ValueError('Tool map changed; refresh and review assignments')
        adopting = method == 'adopt_unit'
        if not isinstance(changes, dict if adopting else list) or not changes:
            raise ValueError('No tool map changes supplied')
        try:
            raw = apply(expected_revision, copy.deepcopy(changes))
        except Exception as error:
            # An in-process exception may be storage/runtime uncertainty.
            # It is not positive evidence of transport reply loss, even when
            # RAM appears to contain the requested table. Never repeat Apply.
            return dict(state='unknown', reason=str(error), config_revision=None,
                        reply_received=True)
        if (not isinstance(raw, dict)
                or raw.get('state') not in ('committed', 'refused', 'unknown')
                or type(raw.get('ok')) is not bool
                or raw['ok'] != (raw['state'] == 'committed')
                or type(raw.get('config_revision')) is not int
                or raw['config_revision'] < 0
                or (raw['state'] == 'committed' and raw['config_revision'] <= expected_revision)
                or not isinstance(raw.get('reason'), str)
                or (adopting and raw['state'] == 'committed'
                    and (not isinstance(raw.get('unit'), str)
                         or not re.fullmatch(r'[A-Za-z0-9_-]{1,64}', raw['unit'])))):
            return dict(state='unknown', reason='Invalid tool map response', config_revision=None,
                        reply_received=True)
        result = {key: raw[key] for key in ('state', 'reason', 'config_revision')}
        if adopting and raw['state'] == 'committed':
            result['unit'] = raw['unit']
            detail = raw.get('detail')
            if isinstance(detail, str):
                result['detail'] = detail[:1024]
        if raw['state'] == 'refused' and raw.get('code') in ('stale_revision', 'busy', 'refused'):
            result['code'] = raw['code']
        # Explicit backend uncertainty differs from a missing response: live
        # table readback cannot prove storage durability for the former.
        result['reply_received'] = True
        return result
