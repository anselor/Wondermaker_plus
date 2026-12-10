# SPDX-License-Identifier: GPL-3.0-or-later
"""Filament Load/Unload execution and Stop.

The press runs the procedure for the head as it is now. The current result
is kept in memory for the screen; nothing is saved or restored across a
restart. Every failed or stopped procedure turns the heater off.
"""
import hashlib
import copy
import logging
import re
import uuid

try:
    from . import wmp_filament_profiles, wmp_printer_motion
    from .wmp_openace_adapter import openace_local_owner
    from .wmp_filament_types import FilamentCancelled, MATERIALS, GENERIC_NOZZLE_RANGES, material_family, transition_temperature, cross_family_purge, material_transition
except ImportError:
    import wmp_filament_profiles
    import wmp_printer_motion
    from wmp_openace_adapter import openace_local_owner
    from wmp_filament_types import FilamentCancelled, MATERIALS, GENERIC_NOZZLE_RANGES, material_family, transition_temperature, cross_family_purge, material_transition

try:
    from .wmp_filament_planning import service_progress_steps
    from . import wmp_unload_hold
except ImportError:
    from wmp_filament_planning import service_progress_steps
    import wmp_unload_hold


HANDFED_UNLOAD_CLEARANCE_MM = 50.0


class FilamentService:
    def __init__(self, material):
        self.material = material

    def _persist_filament_operation(self):
        """Results are kept in memory only."""

    def _record_filament_result(self):
        """Results are kept in memory only."""

    def _restore_filament_operation(self):
        """Nothing is restored after a restart; the sensors are current."""


    def cmd_FILAMENT_SERVICE(self, gcmd):
        # Console entry point: the same procedure as the screen. T is not
        # accepted: vendor service macros mixed physical ACTIVATE_EXTRUDER
        # selection with logical M109 addressing.
        if set(gcmd.get_command_parameters()) - {"HEAD", "ACTION", "ID"}:
            raise gcmd.error("Use ACTION=load|unload HEAD=0..3 and optional ID; HEAD is physical, not a mapped T tool")
        head = gcmd.get_int("HEAD", minval=0, maxval=3)
        action = gcmd.get("ACTION")
        if action not in ("load", "unload"):
            raise gcmd.error("ACTION must be load or unload")
        sd = self.material.printer.lookup_object("virtual_sdcard", None)
        if sd is None or sd.is_cmd_from_sd():
            raise gcmd.error("Use Filaments for managed service; this asynchronous command cannot run from print G-code")
        request_id = gcmd.get("ID", "service-" + uuid.uuid4().hex)
        command = self.material.printer.lookup_object("gcode").create_gcode_command(
            "WMP_FILAMENT_SEQUENCE", "WMP_FILAMENT_SEQUENCE",
            {"HEAD": str(head), "ACTION": action, "ID": request_id})
        self.cmd_FILAMENT_SEQUENCE(command)
        gcmd.respond_info("Filament operation %s: %s" %
                          (request_id, self.filament_operation.get("state", "unknown")))


    def _current_plan(self, head, action, now, source=None):
        """Build the plan for the head as it is now.

        SOURCE only selects which ACE slot to load from; an unknown source
        falls back to the head's default procedure.
        """
        if action == "load" and self.material.printer.lookup_object("openace", None) is not None:
            plans = self.material._openace_load_plans(head, now)
            plan = next((p for p in plans if source is not None and p.get("source") == source), None)
            if plan is not None:
                if plan.get("refusal"):
                    raise ValueError(plan["refusal"])
                return plan
        return self.material._filament_plan(head, action, now)


    def cmd_FILAMENT_SEQUENCE(self, gcmd):
        """Run Load or Unload for HEAD now.

        ID names the result for the screen. SOURCE picks the ACE slot for an
        openACE load. Other parameters from older screens are ignored.
        """
        request_id = gcmd.get("ID", "")
        if not re.fullmatch(r"[A-Za-z0-9_-]{1,96}", request_id or ""):
            request_id = "filament-" + uuid.uuid4().hex
        head = gcmd.get_int("HEAD", minval=0, maxval=3)
        action = gcmd.get("ACTION")
        if action not in ("load", "unload"):
            raise gcmd.error("ACTION must be load or unload")
        toolhead = getattr(self.material, "toolhead_operation", {})
        if toolhead.get("state") in ("pending", "running"):
            raise gcmd.error("A head change is running. Wait for it to finish.")
        if self.filament_operation.get("state") == "running":
            raise gcmd.error("Load or Unload is already running. Wait for it to finish or press Stop.")
        try:
            now = self.material.printer.get_reactor().monotonic()
            plan = self._current_plan(head, action, now, gcmd.get("SOURCE", None))
            self.material._begin_explicit_physical_action("filament " + action)
        except (ValueError, OSError, KeyError, AttributeError, TypeError) as error:
            self.filament_operation = {"id": request_id, "session": self.material.session_id,
                "head": "h%d" % head, "action": action, "state": "refused",
                "message": str(error)}
            raise gcmd.error(str(error))
        self.material._filament_checks.pop(plan["head"], None)
        self.filament_operation = {"id": request_id, "session": self.material.session_id,
            "head": plan["head"], "action": action, "state": "running"}
        if plan.get("metadata_owner") == "openace":
            self.filament_operation.update(physical_owner="wm", metadata_owner="openace",
                metadata_context=copy.deepcopy(plan["metadata_context"]), openace_cancel_supported=True)
        if plan.get("paused_direct"):
            self.filament_operation["paused_direct"] = True
        if plan.get("pause_origin"):
            self.filament_operation["pause_origin"] = plan["pause_origin"]
        if "service" in plan or plan.get("paused_direct") or plan.get("owner") == "openace":
            # Return the command reply before long waits, so the screen keeps
            # polling preparation and insertion progress.
            accepted_operation = self.filament_operation
            source = gcmd.get("SOURCE", None)
            def execute(now):
                dispatched = False
                try:
                    with self.material.printer.lookup_object("gcode").get_mutex():
                        if (self.filament_operation is not accepted_operation
                                or accepted_operation.get("state") != "running"
                                or accepted_operation.get("dispatched")):
                            return
                        accepted_operation["dispatched"] = True
                        if accepted_operation.get("cancel_requested"):
                            raise ValueError("Stopped before it started.")
                        # The printer may have changed while queued: rebuild
                        # the plan for the head as it is now and run that.
                        now = self.material.printer.get_reactor().monotonic()
                        current = self._current_plan(head, action, now, source)
                        dispatched = True
                        self._execute_filament(gcmd, head, action, current)
                except Exception as error:
                    if self.filament_operation.get("state") == "running":
                        self.filament_operation.update(state="failed" if dispatched else "refused", message=str(error))
            try:
                self.material.printer.get_reactor().register_callback(execute)
            except Exception as error:
                self.filament_operation.update(state="refused", message=str(error))
                raise
            return
        self._execute_filament(gcmd, head, action, plan)


    def _handle_filament_cancel(self, web_request):
        """Stop the filament procedure that is running now.

        Webhooks run on the reactor without the G-code mutex: only intent is
        recorded here and the running procedure turns the heater off. Older
        screens send ``session``, ``id``, ``head`` and ``scope``; all ignored.
        """
        operation = self.filament_operation
        if operation.get("state") not in ("pending", "running"):
            web_request.send({"state": "noop"})
            return
        operation.update(cancel_requested=True, message="Stopping")
        child = operation.get("head_service", {})
        if child.get("state") in ("pending", "running", "unknown"):
            try:
                adapter = self.material._toolhead_adapter()
                if adapter is not None:
                    adapter.stop(child.get("session"), child.get("id"), "Operator stopped filament service")
            except Exception:
                logging.exception("WM+ head stop request failed; the procedure stops at its next step")
        owner = self.material.printer.lookup_object("openace", None)
        binding = getattr(self.material, "_openace_filament_cancel", None)
        if owner is not None and binding is not None and binding.get("active") \
                and not binding.get("abort_dispatched", False):
            reason = "WM+ filament STOP " + str(operation.get("id", ""))
            try:
                if binding.get("scoped_stop"):
                    owner.stop_operation(operation.get("id"), reason)
                else:
                    owner.abort_operation(reason)
                binding["abort_dispatched"] = True
            except Exception:
                logging.exception("openACE stop request failed; the procedure stops at its next step")
        web_request.send({"id": operation.get("id"), "session": self.material.session_id,
                          "state": "requested"})


    def cmd_RECOVER_FILAMENT(self, gcmd):
        """Make sure a head is stopped: drain motion, heater off, read the sensor.

        HEAD is required. SESSION, ID and GENERATION from older screens are
        ignored. Nothing is replayed.
        """
        head = gcmd.get_int("HEAD", minval=0, maxval=3)
        operation = self.filament_operation
        if operation.get("state") == "running":
            raise gcmd.error("Load or Unload is running. Press Stop first.")
        heater = "extruder" if head == 0 else "extruder%d" % head
        if self.material.printer.lookup_object(heater, None) is None:
            raise gcmd.error("Head %d is not installed" % (head + 1))
        run = self.material.printer.lookup_object("gcode").run_script_from_command
        errors = []
        try:
            run("M400")
        except Exception as error:
            errors.append("motion did not stop: " + str(error))
        try:
            run("SET_HEATER_TEMPERATURE HEATER=%s TARGET=0" % heater)
        except Exception as error:
            errors.append("heater off failed: " + str(error))
        now = self.material.printer.get_reactor().monotonic()
        presence = self.material._sensor_filament_status(now, include_identity=False).get(
            "h%d" % head, {}).get("state")
        if operation.get("head") == "h%d" % head and operation.get("state") in ("unknown", "failed"):
            operation.update(state="failed", recovered=True, phase="stopped", recovery_presence=presence)
        if errors:
            raise gcmd.error("Head %d: %s" % (head + 1, "; ".join(errors)))
        message = ("Head %d stopped; heater off. Filament is present." if presence == "loaded"
                   else "Head %d stopped; heater off. Head is empty." if presence == "empty"
                   else "Head %d stopped; heater off.") % (head + 1)
        if operation.get("head") == "h%d" % head:
            operation["message"] = message
        gcmd.respond_info(message)


    def _filament_checkpoint(self, phase):
        self.filament_operation["phase"] = phase
        if self.filament_operation.get("cancel_requested"):
            raise FilamentCancelled("Filament operation cancelled")


    @staticmethod
    def _current_actor():
        from greenlet import getcurrent
        return getcurrent()

    def _scope_owned(self, scope, check_generation=True):
        return scope is not None and self.filament_operation is scope['operation']

    def wait_owner(self):
        scope = getattr(self, '_boundary_scope', None)
        return (self if scope is not None and scope['actor'] is scope['current_actor']()
                and self._scope_owned(scope) and self.filament_operation.get('state') == 'running'
                else None)

    def check_operation_boundary(self, label):
        """Unwind nested homing at a safe boundary after Stop."""
        scope = getattr(self, '_boundary_scope', None)
        if scope is None or scope['actor'] is not scope['current_actor']():
            return
        operation = self.filament_operation
        if operation.get('state') != 'running' or not operation.get('cancel_requested'):
            return
        operation['cancel_phase'] = label[:160]
        error = getattr(self.material.printer, 'command_error', FilamentCancelled)(
            'Filament operation cancelled; stopped ' + label[:160])
        error.wmp_filament_cancel = True
        raise error

    def _execute_filament(self, gcmd, head, action, plan):
        # Reactor callbacks share the OS thread, not the command greenlet.
        # Only this invocation may observe its own nested homing stop points.
        current_actor = self._current_actor
        operation = self.filament_operation
        previous = getattr(self, '_boundary_scope', None)
        self._boundary_scope = dict(operation=operation, actor=current_actor(), current_actor=current_actor)
        try:
            if plan.get("pause_origin"):
                self.material._pause_origin.update(serviced=True, ready=False)
                if self.material._pause_origin.get("kind") == "toolchange":
                    self.material._pause_origin["fault"]["service_required"].add(plan["head"])
            return self._execute_filament_impl(gcmd, head, action, plan)
        finally:
            self._boundary_scope = previous
            binding = getattr(self.material, "_openace_filament_cancel", None)
            if binding is None or binding.get("operation") is operation:
                self.material._openace_filament_cancel = None
            if self.filament_operation is operation:
                self.filament_operation.pop("openace_cancel_supported", None)


    def _execute_filament_impl(self, gcmd, head, action, plan):
        if plan.get("owner") == "openace":
            return self.material._execute_legacy_openace_filament(gcmd, head, action, plan)
        if plan.get("metadata_owner") == "openace":
            return self.material._execute_managed_manual_filament(gcmd, head, action, plan)
        return self.material._execute_manual_filament(gcmd, head, action, plan)


    def _execute_legacy_openace_filament(self, gcmd, head, action, plan):
        """Compatibility dispatch, separate from the WM physical procedure."""
        steps = [{"phase": "feeding", "label": "Load filament via openACE" if action == "load" else "Unload filament via openACE"}]
        steps.append({"phase": "verifying", "label": "Verify filament state"})
        self.material.filament_operation.update(steps=steps, phase=steps[0]["phase"])
        try:
            run = self.material.printer.lookup_object("gcode").run_script_from_command
            owner = self.material.printer.lookup_object("openace")
            owner_operation = "select T%d" % plan["tool"] if action == "load" else "unload " + plan["head"]
            binding = {"owner": owner, "operation": self.material.filament_operation,
                       "plan": plan, "active": False, "owner_operation": owner_operation}
            progress = self.material.printer.lookup_object("openace_progress", None)
            has_progress = progress is not None
            binding["scoped_stop"] = has_progress and callable(getattr(owner, "stop_operation", None))
            if binding["scoped_stop"] or (not has_progress and callable(getattr(owner, "abort_operation", None))):
                self.material._openace_filament_cancel = binding
                self.material.filament_operation["openace_cancel_supported"] = True
            def checkpoint():
                if self.material.filament_operation.get("cancel_requested"):
                    raise FilamentCancelled("openACE filament stop requested")
            def owner_command(command):
                checkpoint()
                binding["active"] = True
                try:
                    run(command)
                finally:
                    binding["active"] = False
                checkpoint()
            command = ("OPENACE_SELECT TOOL=%d" % plan["tool"]) if action == "load" else "OPENACE_UNLOAD HEAD=" + plan["head"]
            if has_progress:
                command += " ID=" + self.material.filament_operation["id"]
            dispatch_error = None
            try:
                owner_command(command)
            except FilamentCancelled:
                raise
            except Exception as error:
                dispatch_error = error
            self.material.filament_operation["phase"] = "verifying"
            now = self.material.printer.get_reactor().monotonic()
            outcome, message = None, ""
            if has_progress:
                publication = progress.get_status(now)
                result = publication.get("operation") if publication.get("schema") == 1 else None
                if isinstance(result, dict) and result.get("id") == self.material.filament_operation["id"]:
                    outcome, message = result.get("result"), result.get("message") or ""
            if outcome in ("failed", "paused", "stopped"):
                self.material.filament_operation.update(
                    state="failed", message=message or "openACE " + action + " " + outcome,
                    stopped=outcome == "stopped")
                gcmd.respond_info(self.material.filament_operation["message"])
                return
            # Otherwise openACE's own record or the head sensor tells what happened.
            presence = self.material._sensor_filament_status(now, include_identity=False).get(
                plan["head"], {}).get("state")
            recorded = (owner.get_status(now).get("loaded", {}).get(plan["head"], {})
                        if callable(getattr(owner, "get_status", None)) else {})
            recorded_done = (recorded.get("state") == "loaded" and recorded.get("verified") is True
                             if action == "load" else recorded.get("state") == "empty")
            done = (outcome == "complete" or recorded_done
                    or presence == ("loaded" if action == "load" else "empty"))
            if not done:
                if dispatch_error is not None:
                    raise dispatch_error
                raise ValueError("Head %d: the %s did not finish; the head sensor %s filament."
                                 % (head + 1, action, "shows no" if presence == "empty" else "still shows"))
        except Exception as error:
            if self.material.filament_operation.get("cancel_requested"):
                self.material._finish_openace_filament_stop(plan, head)
                return
            self.material.filament_operation.update(state="failed", message=str(error))
            raise
        self.material.filament_operation.update(state="complete", message="Filament loaded." if action == "load" else "Filament unloaded.")
        gcmd.respond_info(self.material.filament_operation["message"])
        return


    def _execute_managed_manual_filament(self, gcmd, head, action, plan):
        """WM does the physical work for a hand-fed head, then reports it to openACE."""
        return self._execute_direct_manual_filament(gcmd, head, action, plan)

    def _execute_direct_manual_filament(self, gcmd, head, action, plan):
        operation = self.material.filament_operation
        operation.update(direct_report=True, physical_owner="wm", metadata_owner="openace",
                         action=action, metadata_context=copy.deepcopy(plan["metadata_context"]))
        if plan.get("paused_direct"):
            operation["paused_direct"] = True
        self.material._execute_manual_filament(gcmd, head, action, plan)
        try:
            self._report_direct_manual_completion(operation)
        except Exception as error:
            logging.exception("openACE hand-fed report failed")
            operation.update(metadata_error=str(error),
                             message=operation.get("message", "") + " openACE was not told: " + str(error))
        gcmd.respond_info(operation["message"])

    def _report_direct_manual_completion(self, operation):
        """Tell openACE what the finished procedure did (OPENACE_*_DIRECT)."""
        receipt = operation.get("physical_outcome", {})
        head, action = operation["head"], operation["action"]
        if receipt.get("completed") is not True or receipt.get("action") != action:
            return
        if receipt.get("metadata_reported") is True:
            return
        adapter = getattr(getattr(self.material, "_extruder_service", None), "ace", None)
        if adapter is None or not getattr(adapter, "direct_report_available", False):
            return  # This openACE has no hand-fed report command; nothing to tell.
        adapter.report_direct_completion(head, action)
        receipt["metadata_reported"] = True
        operation.pop("metadata_error", None)

    def _execute_manual_filament(self, gcmd, head, action, plan):
        """WM-owned preparation, heating, insertion, feed/withdrawal and finish.

        The caller admits the operation and supplies the reviewed recipe. This
        procedure does not delegate physical work to a filament manager.
        """
        managed = plan.get("metadata_owner") == "openace"
        if managed:
            self.material.filament_operation.update(physical_owner="wm", metadata_owner="openace",
                metadata_context=copy.deepcopy(plan["metadata_context"]))
        def extrusion(sequence):
            try:
                from .wm_material import run_standalone_extrusion_sequence
            except ImportError:
                from wm_material import run_standalone_extrusion_sequence
            try:
                if managed:
                    result = wmp_printer_motion.run_extrusion_recipe(self.material.printer, sequence)
                else:
                    result = run_standalone_extrusion_sequence(self.material.printer, sequence)
            except Exception as error:
                result = getattr(error, "motion_result", None)
                if isinstance(result, dict):
                    self.material.filament_operation["motion_result"] = copy.deepcopy(result)
                raise
            if isinstance(result, dict):
                self.material.filament_operation["motion_result"] = copy.deepcopy(result)
        def presence(now):
            records = (self.material._sensor_filament_status(now, include_identity=False) if managed
                       else self.material._sensor_filament_status(now))
            return records[plan["head"]]["state"]
        def presence_or_none(now):
            try:
                return presence(now)
            except Exception:
                return None
        heater = "extruder" if head == 0 else "extruder%d" % head
        paused_direct = plan.get("paused_direct", False)
        heat_here = paused_direct
        if plan.get("heat_here"):
            # The in-place recipe heats the nozzle itself unless it is hot already.
            state = self.material.printer.lookup_object(heater).get_status(
                self.material.printer.get_reactor().monotonic())
            temperature = state.get("temperature")
            heat_here = not (state.get("can_extrude") is True and state.get("target") == plan["target"]
                             and isinstance(temperature, (int, float)) and abs(temperature - plan["target"]) <= 5)
        heats_nozzle = "service" in plan or heat_here
        # Hand-fed Load waits for the filament at the head sensor and checks
        # it afterwards; the legacy in-place recipe feeds at once.
        sensed_load = action == "load" and ("service" in plan or paused_direct)
        heater = "extruder" if head == 0 else "extruder%d" % head
        steps = []
        if "service" in plan:
            steps.extend(service_progress_steps(head, plan["service"]))
        if heats_nozzle:
            steps.append(("heating", "Wait for nozzle temperature"))
            if sensed_load:
                steps.append(("inserting", "Insert filament"))
        steps.append(("feeding", "Feed filament" if action == "load" else "Form tip, don't pull yet"))
        if action == "load":
            steps.append(("purging", "Purge nozzle"))
            if "service" in plan:
                steps.append(("wiping", "Wipe nozzle"))
        if plan.get("service", {}).get("return_head") is not None:
            returning = dict(plan["service"], needs_home=False, attachment={"head": "h%d" % head})
            steps.extend(service_progress_steps(plan["service"]["return_head"], returning, "returning"))
        hold = getattr(self.material, "_unload_hold", None)
        holding = hold is not None and hold.eligible(action, plan, heats_nozzle)  # WM-69
        steps.append(("finishing", "Finish" if holding else "Finish and turn heater off"))
        if action == "unload":  # Only once the tip is formed and the tail is clear of the gears.
            steps.append(("removing", "Pull the filament out"))
        self.material.filament_operation["steps"] = [{"phase": phase, "label": label} for phase, label in steps]
        try:
            self.material._filament_checkpoint(steps[0][0])
            if "service" in plan:
                self.material._prepare_service(head, dict(plan["service"], heat_target=plan["target"]))
            if heat_here:
                self.material.printer.lookup_object("gcode").run_script_from_command(
                    "SET_HEATER_TEMPERATURE HEATER=%s TARGET=%g" % (heater, plan["target"]))
            if heats_nozzle:
                self._filament_checkpoint("heating")
                self.filament_operation.update(message="Heating Head %d" % (head + 1))
                reactor = self.material.printer.get_reactor(); heat_deadline = reactor.monotonic() + 300
                while True:
                    self.material._filament_checkpoint("heating")
                    state = self.material.printer.lookup_object(heater).get_status(reactor.monotonic())
                    if state.get("target") != plan["target"]:
                        raise ValueError("Head %d heater target was changed; press %s again to continue."
                                         % (head + 1, action.capitalize()))
                    if abs(state.get("temperature", 0) - plan["target"]) <= 3 and state.get("can_extrude"):
                        break
                    if reactor.monotonic() >= heat_deadline:
                        raise ValueError("Head %d did not reach %d C in 5 minutes. Check the heater, then press %s again."
                                         % (head + 1, plan["target"], action.capitalize()))
                    reactor.pause(reactor.monotonic() + .25)
                if sensed_load:
                    self.material.filament_operation.update(message="Insert filament into Head %d" % (head + 1))
                    reactor = self.material.printer.get_reactor()
                    deadline = reactor.monotonic() + 180
                    while presence(reactor.monotonic()) != "loaded":
                        self.material._filament_checkpoint("inserting")
                        getattr(self.material, "_attention", None) and self.material._attention.in_wait()
                        if reactor.monotonic() >= deadline:
                            self.material.filament_operation.update(reason="insert_timeout", retry={"head": plan["head"], "action": "load", "source": None})
                            raise ValueError("No filament detected at Head %d in 3 minutes. Insert it and press Load again." % (head + 1))
                        reactor.pause(reactor.monotonic() + .25)
                if self.material._attachment(reactor.monotonic()) != {"state": "attached", "head": plan["head"]}:
                    raise ValueError("Head %d is no longer mounted. Mount it and press %s again." % (head + 1, action.capitalize()))
                if self.material.printer.lookup_object("toolhead").get_status(reactor.monotonic()).get("extruder") != heater:
                    raise ValueError("Head %d is no longer the active extruder. Press %s again." % (head + 1, action.capitalize()))
                if self.material.printer.lookup_object(heater).get_status(reactor.monotonic()).get("target") != plan["target"]:
                    raise ValueError("Head %d heater target was changed; press %s again to continue."
                                     % (head + 1, action.capitalize()))
                self.material.filament_operation.update(message="Loading filament" if action == "load" else "Unloading filament")
            self.material._filament_checkpoint("feeding")
            # This procedure handles hand-fed filament. Installing openACE must
            # not activate feeder assistance inside its withdrawal macro.
            if action == "load":
                sequence = "G1 E%g F400" % plan.get("feed_mm", 80.)
            else:
                # Continue past the shaped tip so the tail clears the drive gears.
                sequence = "_TIP_SHAPE_MOVES CLASS=%s ACE_ASSIST=0\nG1 E-%g F400" % (
                    plan["class"], HANDFED_UNLOAD_CLEARANCE_MM)
            if action == "load":
                # Persist uncertainty before dispatch: a partial feed may leave
                # both materials in the hotend even if the command raises.
                self.material._record_hotend_material(plan["head"], plan["identity"], purged=False)
            if action == "unload":
                # Once explicit withdrawal begins, the old loaded confirmation
                # is no longer trustworthy, even if the process dies mid-move.
                # Keep identity; inlet presence alone must never restore it.
                if not managed:
                    self.material._set_filament_loaded(plan["head"], False)
            extrusion(sequence)
            if action == "unload":
                if not managed:
                    self.material._set_filament_loaded(plan["head"], False)
            else:
                if sensed_load and presence(self.material.printer.get_reactor().monotonic()) != "loaded":
                    raise ValueError("Head %d sensor shows no filament after feeding. Check the filament path, then press Load again." % (head + 1))
                # Confirm loaded only after purge/wipe and final checks. A
                # stopped partial Load is present, but not ready for printing.
                self.material._filament_checkpoint("purging")
                self.material.filament_operation.update(message="Purging nozzle")
                extrusion("G1 E%g F400" % plan.get("purge_mm", 50.))
                if plan.get("ramp"):
                    self._cool_down_purge(head, heater, plan, extrusion)
                self.material._record_hotend_material(plan["head"], plan["identity"], purged=True)
                if "service" in plan:
                    self.material._filament_checkpoint("wiping")
                    self.material.filament_operation.update(message="Wiping nozzle")
                    now = self.material.printer.get_reactor().monotonic()
                    th = self.material.printer.lookup_object("toolhead").get_status(now)
                    if (self.material._attachment(now) != {"state": "attached", "head": plan["head"]}
                            or th.get("extruder") != heater
                            or not all(axis in th.get("homed_axes", "") for axis in "xy")):
                        raise ValueError("Head %d moved or lost homing before the nozzle wipe. Wipe it by hand or press Load again." % (head + 1))
                    self.material.printer.lookup_object("gcode").run_script_from_command("WIPE_NOZZLE XY_ONLY=1\nM400")
                    self.material.log_dock_xy("load_wipe_complete", head)
            if plan.get("service", {}).get("return_head") is not None:
                self._filament_checkpoint("return_docking")
                self.material.printer.lookup_object("gcode").run_script_from_command("SET_HEATER_TEMPERATURE HEATER=%s TARGET=0" % heater)
                now = self.material.printer.get_reactor().monotonic()
                return_head = plan["service"]["return_head"]
                returning = self.material._service_context(return_head, now)
                if returning["attachment"] != {"state": "attached", "head": plan["head"]}:
                    raise ValueError("Head %d is no longer mounted. Mount Head %d, then press Resume."
                                     % (head + 1, return_head + 1))
                returning["restore_offset"] = plan["service"]["return_offset"]
                self.material._prepare_service(return_head, returning, phase_name="returning")
            self.material._filament_checkpoint("finishing")
            if heats_nozzle and not holding:
                self.material.printer.lookup_object("gcode").run_script_from_command("SET_HEATER_TEMPERATURE HEATER=%s TARGET=0" % heater)
                if self.material.printer.lookup_object(heater).get_status(self.material.printer.get_reactor().monotonic()).get("target") != 0:
                    raise ValueError("Heater shutdown is not confirmed")
                if sensed_load and presence(self.material.printer.get_reactor().monotonic()) != "loaded":
                    raise ValueError("Head %d sensor shows no filament after loading. Check the filament path, then press Load again." % (head + 1))
            if action == "unload" and wmp_unload_hold.wait_for_removal(
                    self.material, head, presence, self._filament_checkpoint) and holding:
                holding = False  # Stopped while pulling: no hold, heater off.
                self.material.printer.lookup_object("gcode").run_script_from_command("SET_HEATER_TEMPERATURE HEATER=%s TARGET=0" % heater)
            if not managed:
                self.material._set_filament_loaded(plan["head"], action == "load")
            else:
                # This is WM's physical receipt, not a write to openACE's
                # loaded-source bookkeeping or permission to resume a print.
                self.material.filament_operation["physical_outcome"] = {
                    "action": action, "completed": True, "metadata_reported": False}
        except Exception as error:
            cancelled = isinstance(error, FilamentCancelled) or getattr(error, 'wmp_filament_cancel', False) is True
            # A caught exception proves dispatch returned, not that queued moves
            # drained. Drain before reporting, then always turn the heater off.
            state = "unknown"
            try:
                self.material.printer.lookup_object("gcode").run_script_from_command("M400")
                state = "failed"
            except Exception:
                pass
            if cancelled and state == "failed":
                try:
                    from .wmp_stop_points import finish_cancelled_toolchange
                except ImportError:
                    from wmp_stop_points import finish_cancelled_toolchange
                try:
                    self.filament_operation['toolchange_cleanup'] = 'unconfirmed'
                    self.filament_operation['toolchange_cleanup'] = finish_cancelled_toolchange(
                        self.material.printer, lambda: True)
                except Exception as cleanup_error:
                    self.filament_operation['toolchange_cleanup_error'] = str(cleanup_error)
            heater_off = True
            try:
                self.material.printer.lookup_object("gcode").run_script_from_command("SET_HEATER_TEMPERATURE HEATER=%s TARGET=0" % heater)
                if self.material.printer.lookup_object(heater).get_status(self.material.printer.get_reactor().monotonic()).get("target") != 0:
                    heater_off = False
            except Exception:
                heater_off = False
            if not heater_off:
                state = "unknown"
            if self.material.filament_operation.get("motion_result", {}).get("parser") in ("failed", "unknown"):
                state = "unknown"
            now = self.material.printer.get_reactor().monotonic()
            sensor_state = presence_or_none(now)
            sensed = (" Filament is at the head sensor." if sensor_state == "loaded" else
                      " The head sensor shows no filament." if sensor_state == "empty" else "")
            heat = " Heater is off." if heater_off else " Turn the Head %d heater off." % (head + 1)
            self.material.filament_operation.update(state=state, cancelled=cancelled,
                message=(("Stopped." if cancelled else str(error).rstrip(".") + ".") + heat + sensed),
                error=str(error))
            raise
        if plan.get("pause_origin"):
            self.material._pause_origin["ready"] = action == "load"
        message = "Filament loaded." if action == "load" else "Filament unloaded."
        if action == "unload" and presence_or_none(self.material.printer.get_reactor().monotonic()) == "loaded":
            message += " Please remove filament."
        if holding:
            hold.start(plan["head"], heater, plan["target"])
        self.material.filament_operation.update(state="complete", message=message)
        if not managed:
            gcmd.respond_info(self.material.filament_operation["message"])


    def _manual_filament_recipe(self, head, action, identity):
        """WM physical recipe policy; metadata ownership stays with the caller.

        This does not admit or execute an operation. It accepts the selected
        identity without consulting WM's editable filament profile store.
        """
        if action not in ("load", "unload") or type(head) is not int or not 0 <= head <= 3:
            raise ValueError("Invalid filament procedure")
        key = "h%d" % head
        material = identity["material"].upper()
        temperatures = {name.upper(): temp for name, temp in MATERIALS}
        recipe_material = material if material in temperatures else material_family(identity)
        if recipe_material not in temperatures:
            raise ValueError("No supported %s recipe for %s" % (action, identity["material"]))
        # Match the existing shaping classes. Do not derive a physical head
        # from box_modify or use the logical M104/M109 handlers here.
        base = material_family(identity)
        base = {"PCTG": "PETG", "PA6": "PA", "PA12": "PA"}.get(base, base)
        cls = "soft" if base in ("TPU", "TPE") else "petg" if base in ("PETG", "PET") else "abs" if base in ("ABS", "ASA", "HIPS", "WOOD") else "pla"
        # Both directions service the same material. An unrelated unload table
        # can leave PETG too cold despite a higher configured spool temperature.
        target = temperatures[recipe_material]
        if identity.get("nozzle_temp", 0) > 0:
            target = identity["nozzle_temp"]
        previous_material, transition_note, ramp = None, "", None
        if action == "load":
            previous_material = self.material._hotend_material_history().get(key)
            transition = material_transition(identity, previous_material, target)
            target, transition_note, ramp = transition["target"], transition["note"], transition["ramp"]
        minimum, maximum = identity.get("nozzle_temp_min", 0), identity.get("nozzle_temp_max", 0)
        if action == "load" and material in GENERIC_NOZZLE_RANGES:
            minimum, maximum = GENERIC_NOZZLE_RANGES[material]
        if action == "unload":
            # Use the existing shaping class at a spool-supported temperature.
            # Bounds constrain the recipe, not the spool's load target.
            if minimum:
                target = max(target, minimum)
            if maximum:
                target = min(target, maximum)
        # A cool-down purge starts above the new filament's range on purpose
        # (to clear the old residue) and ends at its top temperature.
        finish = ramp["to"] if ramp else target
        if minimum and target < minimum:
            raise ValueError("%s requires %g C; filament minimum is %g C" % (action.capitalize(), target, minimum))
        if maximum and finish > maximum:
            raise ValueError("%s requires %g C; filament maximum is %g C" % (action.capitalize(), finish, maximum))
        if ramp and maximum and ramp["to"] > maximum:
            ramp = dict(ramp, to=maximum)
        result = {"target": target, "class": cls}
        if action == "load":
            result.update(previous_material=copy.deepcopy(previous_material), transition_note=transition_note,
                          temperature_description="Load temperature: %g C." % target)
            if transition_note:
                result["temperature_description"] += " " + transition_note
            normal_purge = getattr(self.material, "load_purge_mm", 50.)
            cross_material = cross_family_purge(identity, previous_material)
            purge = getattr(self.material, "cross_material_purge_mm", normal_purge) if cross_material else normal_purge
            result.update(feed_mm=getattr(self.material, "load_feed_mm", 80.), purge_mm=purge,
                          purge_source="cross_material" if cross_material else "same_family")
            if ramp:
                result.update(ramp=ramp, purge_mm=ramp["hot_mm"])
        return result


    def _cool_down_purge(self, head, heater, plan, extrusion):
        """Cool to the new material while extruding; the extruder never waits.

        M109 would block with the extruder stopped, so the new target is set
        without waiting and small chunks run until the nozzle is near it.
        """
        ramp = plan["ramp"]
        gcode = self.material.printer.lookup_object("gcode")
        gcode.run_script_from_command("SET_HEATER_TEMPERATURE HEATER=%s TARGET=%g" % (heater, ramp["to"]))
        plan["target"] = ramp["to"]
        self.material.filament_operation.update(
            message="Purging Head %d while it cools to %g C" % (head + 1, ramp["to"]))
        reactor = self.material.printer.get_reactor()
        purged = 0.
        while purged + ramp["chunk_mm"] <= ramp["max_mm"]:
            temperature = self.material.printer.lookup_object(heater).get_status(reactor.monotonic()).get("temperature", 0.)
            if abs(temperature - ramp["to"]) <= ramp["within"]:
                break
            self.material._filament_checkpoint("purging")
            extrusion("G1 E%g F%g" % (ramp["chunk_mm"], ramp["feedrate"]))
            purged += ramp["chunk_mm"]
        self.material._filament_checkpoint("purging")
        extrusion("G1 E%g F400" % ramp["final_mm"])

    @staticmethod
    def _handfed_recipe_identity(assignment):
        """Project metadata into the existing WM physical recipe/history schema."""
        identity = {"brand": assignment.get("vendor") or assignment.get("brand") or "Unknown",
                    "material": assignment["material"],
                    "color": wmp_filament_profiles.openace_colour(assignment)}
        for field in ("nozzle_temp", "nozzle_temp_min", "nozzle_temp_max", "bed_temp"):
            if field in assignment:
                identity[field] = assignment[field]
        if "nozzle_temp" not in identity and "temp" in assignment:
            identity["nozzle_temp"] = assignment["temp"]
        wmp_filament_profiles.validate_identity(identity)
        return identity


    def _take_head_for_manual_service(self, head):
        operation = self.material.filament_operation
        physical_head = "h%d" % head
        request_id = "manual-head-" + hashlib.sha256((operation["id"] + ":" + physical_head).encode()).hexdigest()
        local_owner = openace_local_owner(self.material.printer)
        if local_owner is not None:
            # Reuse WM's guarded physical provider. This command owns the
            # filament transaction already, so no second Take request is queued.
            context = dict(session=self.material.session_id,
                           generation=getattr(self.material, "_command_generation", 0),
                           owner=local_owner, kind="manual_filament")
            previous = getattr(self.material, "_head_command_context", None)
            self.material._head_command_context = context
            try:
                self.material._execute_physical_head_change(physical_head, "take", request_id)
            except Exception as error:
                logging.warning("Manual filament mount of %s failed: %s", physical_head, error)
                raise ValueError("Could not mount Head %d. Open Tools and check the head." % (head + 1)) from error
            finally:
                self.material._head_command_context = previous
            return
        try:
            adapter = self.material._toolhead_adapter()
        except ValueError:
            adapter = None
        if adapter is None:
            raise ValueError("Could not mount Head %d. Open Tools and check the head." % (head + 1))
        prepared = adapter.prepare_head(self.material.session_id, request_id, "h%d" % head, "take")
        self.material._filament_checkpoint("preparing")
        operation["head_service"] = dict(session=self.material.session_id, id=request_id, head="h%d" % head,
                                         state="pending")
        def check_cancel():
            if operation.get("cancel_requested"):
                raise FilamentCancelled("Filament operation cancelled")
        self.material._head_command_context = dict(session=self.material.session_id,
            generation=getattr(self.material, "_command_generation", 0),
            owner=self.material.printer.lookup_object("openace", None), kind="manual_filament",
            command_pause_check=check_cancel)
        try:
            operation["head_service"]["state"] = "unknown"
            result = adapter.run_head(prepared)
            operation["head_service"].update(state=result["state"], result=result)
            if result["state"] != "complete":
                raise ValueError(result.get("reason") or "Head change did not complete")
        finally:
            self.material._head_command_context = None

