# SPDX-License-Identifier: GPL-3.0-or-later
"""Power Loss Recovery attempt lifecycle, interruption and cleanup."""
import copy

try:
    from .wmp_plr_records import RecoveryAttempt
except ImportError:
    from wmp_plr_records import RecoveryAttempt

class RecoveryLifecycle:
    def __init__(self, material):
        self.material = material
        self._execution_scope = None

    @staticmethod
    def _current_actor():
        from greenlet import getcurrent
        return getcurrent()

    def _scope_owned(self, scope):
        record = scope['record']
        pending = getattr(self.material, '_recovery_pending_worker', None)
        return (self._execution_scope is scope
                and getattr(self.material, '_plr_lifecycle_component', None) is self
                and self.material.session_id == scope['request']['session']
                and getattr(self.material, '_command_generation', 0) == scope['generation']
                and self._recovery_attempt is scope['runner']
                and (record is None or scope['runner'].record is record
                     and record.get('request') == scope['request'])
                and (pending is None or pending.get('session') == scope['request']['session']
                     and pending.get('request') == scope['request'])
                and getattr(self.material, '_plr_review_component', None) is scope['review_owner']
                and getattr(scope['review_owner'], '_recovery_submission', None) is scope['submission']
                and getattr(scope['review_owner'], '_recovery_stop_request', None) in (None, scope['request'])
                and all(self.material.printer.lookup_object(name, None) is owner
                        for name, owner in scope['owners']))

    def _require_scope(self, scope):
        if not self._scope_owned(scope):
            raise ValueError('Recovery preparation ownership changed')

    def run_boundary_stage(self, guard, execute):
        scope = self._execution_scope
        if scope is None:
            return execute()  # Private stage-only validation keeps its semantics.
        if scope['actor'] is not self._current_actor():
            raise ValueError('Recovery stage command owner changed')
        self._require_scope(scope)
        previous, scope['guard'] = scope['guard'], guard
        try:
            return execute()
        finally:
            if self._execution_scope is scope and scope['guard'] is guard:
                scope['guard'] = previous

    def check_operation_boundary(self, label):
        scope = self._execution_scope
        if scope is None or scope['actor'] is not self._current_actor():
            return
        self._require_scope(scope)
        if scope['cleanup']:
            return
        printer = self.material.printer
        now = printer.get_reactor().monotonic()
        saved = printer.lookup_object('save_variables').get_status(now)['variables']
        if (printer.is_shutdown() or getattr(printer, 'quick_stop_flag', False)
                or printer.lookup_object('webhooks').get_status(now).get('state') != 'ready'
                or any(type(saved.get(key)) is not int or saved[key] != 0
                       for key in ('fail_flag', 'is_nozzle_setting'))):
            raise ValueError('Recovery interrupted by a printer fault')
        stopping = scope['cancelled']()
        self._require_scope(scope)
        if stopping:
            if scope['guard'] is not None:
                scope['guard']()  # Full stage/frame evidence before acknowledging Stop.
            self._require_scope(scope)
            scope['cancel_phase'] = label[:160]
            raise ValueError('Recovery preparation stopped ' + label[:160])

    def _restore_recovery_attempt(self):
        """Continue attempts live in memory; a restart leaves nothing to resolve."""
        self._recovery_restore_error = ''
        self.material._recovery_retirement_result = {}
        self._recovery_attempt = RecoveryAttempt(lambda value: None)


    def _recovery_attempt_status(self):
        runner = getattr(self, "_recovery_attempt", None)
        result = copy.deepcopy(runner.record) if runner is not None and runner.record is not None else {}
        scope = self._execution_scope
        if (scope is not None and scope["record"] is runner.record
                and scope.get("managed")):
            result["owner"] = "openace"
        hold = getattr(self.material._recovery_worker(), "_recovery_tool_hold", None)
        if hold is not None and result.get("continuation", {}).get("state") == "paused":
            result["retry_saved_tool"] = True
        return result


    def _recovery_attempt_unresolved(self):
        runner = getattr(self, "_recovery_attempt", None)
        return bool(runner is not None and (runner.busy or
                    runner.record is not None and runner.record["state"] in ("pending", "running")))


    def _recovery_attempt_active(self):
        if self.material.printer.lookup_object("AFC", None) is not None:
            return self._recovery_attempt_unresolved()
        runner = getattr(self, "_recovery_attempt", None)
        return bool((runner is not None and runner.busy)
                    or getattr(self.material, "_recovery_pending_worker", None) is not None)


    def _require_no_recovery_attempt(self):
        if self.material._filament_service_unresolved():
            raise ValueError('Wait for the openACE Load or Unload to finish.')
        if self.material._print_cancel_active():
            raise ValueError("Print cancellation is running; wait for it to stop")
        if self._recovery_attempt_active():
            raise ValueError("A saved print is being continued. Stop it before doing anything else.")


    def _stop_recovery_heaters(self, review, owner=None):
        """Best-effort heater-only cleanup; never moves or resolves the attempt."""
        names = sorted(review["execution"]["heater_targets"])
        allowed = {"extruder", "extruder1", "extruder2", "extruder3", "heater_bed"}
        if set(names) - allowed:
            raise ValueError("Invalid recovery cleanup heater")
        gcode = self.material.printer.lookup_object("gcode")
        result = {"state": "complete", "heaters": {}, "error": ""}
        errors = []
        for name in names:
            try:
                if (owner is not None and owner() is not True
                        or self.material.session_id != review["machine"]["session"] or not gcode.get_mutex().test()
                        or self.material.printer.is_shutdown()
                        or (self.material.printer.lookup_object("openace", None) is not None) != ("openace_tool" in review["execution"])
                        or self.material.printer.lookup_object("AFC", None) is not None):
                    raise ValueError("Recovery cleanup command ownership is unavailable")
                gcode.run_script_from_command("SET_HEATER_TEMPERATURE HEATER=%s TARGET=0" % name)
                if owner is not None and owner() is not True:
                    raise ValueError("Recovery cleanup owner changed after heater command")
                target = self.material.printer.lookup_object(name).get_status(self.material.printer.get_reactor().monotonic()).get("target")
                if owner is not None and owner() is not True:
                    raise ValueError("Recovery cleanup owner changed during readback")
                if type(target) not in (int, float) or target != 0:
                    raise ValueError("Heater-off target was not confirmed")
                result["heaters"][name] = True
            except Exception as error:
                result["heaters"][name] = False
                errors.append(name + ": " + str(error))
        if errors:
            result.update(state="unknown", error="; ".join(errors))
        if owner is None or owner() is True:
            self._recovery_temperatures = {}
        return result


    def _run_recovery_stages(self, request, review, stages, cancelled=lambda: False):
        if self._execution_scope is not None:
            raise ValueError('Recovery preparation is already executing')
        printer = self.material.printer
        if printer.lookup_object('wm_material', None) is not self.material:
            raise ValueError('Recovery material owner changed')
        scope = {'actor': self._current_actor(), 'request': copy.deepcopy(request),
                 'runner': self._recovery_attempt, 'record': None,
                 'generation': getattr(self.material, '_command_generation', 0),
                 'managed': 'openace_tool' in review['execution'],
                 'review_owner': getattr(self.material, '_plr_review_component', None),
                 'submission': getattr(getattr(self.material, '_plr_review_component', None), '_recovery_submission', None),
                 'owners': tuple((name, printer.lookup_object(name, None)) for name in
                                 ('wm_material', 'gcode', 'virtual_sdcard', 'wmp_recovery', 'AFC')),
                 'guard': None, 'cancelled': cancelled, 'cancel_phase': '', 'cleanup': False}
        self._execution_scope = scope
        try:
            return self._run_owned_stages(request, review, stages, cancelled, scope)
        finally:
            if self._execution_scope is scope:
                self._execution_scope = None

    def _run_owned_stages(self, request, review, stages, cancelled, scope):
        """Run an admitted chain under the caller's command mutex, with cleanup."""
        review = copy.deepcopy(review)
        RecoveryAttempt._validate_request(request)
        if (request["session"] != review["machine"]["session"]
                or request["file"] != review["execution"]["file"]["path"]):
            raise ValueError("Recovery request differs from its admitted evidence")
        runner = self._recovery_attempt
        previous = runner.record
        def owned():
            return self._scope_owned(scope)
        def started(record):
            self._require_scope(scope)
            if record is not runner.record or record['request'] != scope['request']:
                raise ValueError('Recovery attempt request changed before dispatch')
            scope['record'] = record
        def cleanup():
            self._require_scope(scope)
            scope['cleanup'] = True
            if runner.record is previous or runner.record is None or runner.record["state"] == "complete":
                return
            if runner.record.get("continuation", {}).get("state") == "scheduled":
                runner.record["continuation"].update(state="unknown", error=runner.record["error"])
                runner.record["state"] = "unknown"
            disarm_error = ""
            try:
                self._require_scope(scope)
                self.material._recovery_disarm_worker()
                self._require_scope(scope)
            except Exception as error:
                disarm_error = str(error)
            self._require_scope(scope)
            context_error = ""
            if any(stage["name"] == "context" and stage["state"] != "pending"
                   for stage in runner.record["stages"]):
                try:
                    printer = self.material.printer
                    begin = printer.lookup_object("gcode_macro _WMP_RECOVERY_BEGIN")
                    now = printer.get_reactor().monotonic()
                    if begin.get_status(now).get("active") is True:
                        self._require_scope(scope)
                        printer.lookup_object("gcode").run_script_from_command(
                            "SET_GCODE_VARIABLE MACRO=_WMP_RECOVERY_BEGIN VARIABLE=active VALUE=False")
                        self._require_scope(scope)
                        if begin.get_status(printer.get_reactor().monotonic()).get("active") is not False:
                            raise ValueError("Recovery preparation flag did not clear")
                except Exception as error:
                    context_error = str(error)
            accounting_error = ""
            if any(stage["name"] == "accounting" and stage["state"] != "pending"
                   for stage in runner.record["stages"]):
                try:
                    sd = self.material.printer.lookup_object("virtual_sdcard")
                    stats = self.material.printer.lookup_object("print_stats")
                    gcode = self.material.printer.lookup_object("gcode")
                    execution = review["execution"]
                    identity = {key: execution["file"][key] for key in ("path", "size", "modified")}
                    if (self.material.session_id != request["session"] or not gcode.get_mutex().test()
                            or (self.material.printer.lookup_object("openace", None) is not None) != ("openace_tool" in execution)
                            or self.material.printer.lookup_object("AFC", None) is not None
                            or sd.is_active() or sd.is_cmd_from_sd()
                            or stats.filename != execution["file"]["path"]
                            or sd.file_position != execution["file_position"]
                            or self.material._recovery_active_file(sd, identity) != self.material._print_file(sd, identity)):
                        raise ValueError("Recovery accounting cleanup lost ownership")
                    self._require_scope(scope)
                    if stats.state == "printing":
                        stats.note_cancel()
                    self._require_scope(scope)
                    if stats.state not in ("standby", "cancelled"):
                        raise ValueError("Recovery accounting stop was not confirmed")
                except Exception as error:
                    accounting_error = str(error)
            self._require_scope(scope)
            touched = any(stage["name"] == "heater_targets" and stage["state"] != "pending"
                          for stage in runner.record["stages"])
            result = self._stop_recovery_heaters(review, owner=owned) if touched else {"state": "complete", "heaters": {}, "error": ""}
            self._require_scope(scope)
            transient_error = ""
            if scope['cancel_phase']:
                try:
                    try:
                        from .wmp_stop_points import finish_cancelled_toolchange
                    except ImportError:
                        from wmp_stop_points import finish_cancelled_toolchange
                    transient = finish_cancelled_toolchange(self.material.printer, owned)
                    if transient != 'not_needed':
                        result['toolchange'] = transient
                except Exception as error:
                    result['toolchange'] = 'unconfirmed'
                    transient_error = str(error)
            self._require_scope(scope)
            if disarm_error or context_error or accounting_error or transient_error:
                result.update(state="unknown", error="; ".join(filter(None,
                    (result.get("error", ""), disarm_error, context_error, accounting_error, transient_error))))
            if result["state"] != "complete":
                runner.record["state"] = "unknown"
            try:
                runner._save(cleanup=result)
                self._require_scope(scope)
            except Exception:
                if owned():
                    runner.record["state"] = "unknown"
                raise
        try:
            runner.run(request, stages, cancelled, owner=owned, started=started)
            self._require_scope(scope)
            if runner.record["state"] == "complete":
                try:
                    if getattr(self.material, "_recovery_pending_worker", None) is not None and cancelled():
                        raise ValueError("Recovery stopped before worker activation")
                    self._require_scope(scope)
                    self.material._recovery_activate_worker(request)
                    self._require_scope(scope)
                except Exception as error:
                    if owned():
                        runner.record.update(state="unknown", error=str(error))
                    raise
        except Exception:
            try:
                cleanup()
            except Exception:
                pass  # Preserve the original failure; retained outcome is unknown.
            raise
        self._require_scope(scope)
        if runner.record["state"] != "complete":
            cleanup()
        return copy.deepcopy(runner.record)


