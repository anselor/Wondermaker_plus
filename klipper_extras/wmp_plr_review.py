# SPDX-License-Identifier: GPL-3.0-or-later
"""Power Loss Recovery: Continue, Discard and the saved-evidence readers."""
import copy
import json
import math
import os
import re
import uuid

try:
    from .wmp_plr_records import RecoveryAttempt, recovery_clearance
except ImportError:
    from wmp_plr_records import RecoveryAttempt, recovery_clearance

try:
    from .wmp_openace_adapter import openace_status
except ImportError:
    from wmp_openace_adapter import openace_status

class RecoveryReview:
    def __init__(self, material):
        self.material = material

    def cmd_RECOVERY_DIAGNOSTIC(self, gcmd):
        printer = self.material.printer
        now = printer.get_reactor().monotonic()

        def status(name):
            obj = printer.lookup_object(name, None)
            return obj.get_status(now) if obj is not None else {}

        stats = status("print_stats")
        toolhead = status("toolhead")
        saved = status("save_variables").get("variables", {})
        attachment = self.material._attachment(now)
        attempt = self.material._recovery_attempt_status()
        snapshot = {
            "print_state": stats.get("state"),
            "file": stats.get("filename"),
            "homed_axes": toolhead.get("homed_axes"),
            "z_reference_valid": status("wmp_recovery").get("z_reference_valid"),
            "active_extruder": toolhead.get("extruder"),
            "recorded_head": saved.get("current_extruder"),
            "attachment": {"state": attachment.get("state"), "head": attachment.get("head")},
            "mesh_profile": status("bed_mesh").get("profile_name"),
            "recovery_attempt": {key: attempt[key] for key in ("state", "stage", "file") if key in attempt},
            "checkpoint": "Continue checks the saved print when pressed.",
        }
        gcmd.respond_info("WM+ recovery diagnostic: " + json.dumps(snapshot, sort_keys=True))

    def _checkpoint_discard_offer(self):
        """Return the saved print name, "" for an unreadable record, None for none."""
        path = self.material._recovery_runtime_path("wmp_recovery_checkpoint.json", for_write=True)
        try:
            payload = self.material._recovery_read_bytes(path, 65536)
        except FileNotFoundError:
            return None
        try:
            filename = json.loads(payload)["file"]["path"]
            if isinstance(filename, str) and 0 < len(filename) < 4096:
                return filename
        except (ValueError, KeyError, TypeError):
            pass
        return ""  # An unreadable checkpoint can still be discarded.

    def _discard_refusal(self):
        """A real reason not to delete the saved print now, or None."""
        material = self.material
        now = material.printer.get_reactor().monotonic()
        sd = material.printer.lookup_object("virtual_sdcard")
        pause = material.printer.lookup_object("pause_resume").get_status(now)
        stats = material.printer.lookup_object("print_stats").get_status(now)
        if (sd.is_active() or pause.get("is_paused")
                or stats.get("state") in ("printing", "paused")):
            return "Finish or cancel the current print before discarding the saved print."
        if material._recovery_attempt_active():
            return "Stop the running Continue before discarding the saved print."
        return None

    def _handle_recovery_retirement_review(self, web_request):
        # SESSION and ID are optional and only echoed back to older screens.
        try:
            session = web_request.get_str("session", self.material.session_id)
            request_id = web_request.get_str("id", uuid.uuid4().hex)
            checkpoint = self._checkpoint_discard_offer()
            if checkpoint is None:
                raise ValueError("There is no saved print to discard.")
            web_request.send({"file": checkpoint or None, "request": {
                "version": 2, "id": request_id, "session": session, "file": checkpoint}})
        except Exception as error:
            raise web_request.error(str(error))


    def cmd_RETIRE_RECOVERY(self, gcmd):
        """Delete the saved print. REQUEST is optional; its fields are echoed only."""
        request = {}
        try:
            encoded = gcmd.get("REQUEST", None)
            if encoded:
                try:
                    decoded = self._decode_recovery_json(encoded, 16384)
                    if isinstance(decoded, dict):
                        request = decoded
                except ValueError:
                    pass
            result = self._discard_single_checkpoint(request)
            gcmd.respond_info(json.dumps(result, sort_keys=True))
        except ValueError as error:
            self._recovery_retirement_result = {
                "kind": "checkpoint", "id": str(request.get("id", ""))[:64],
                "session": request.get("session", self.material.session_id),
                "state": "refused", "message": str(error)[:512]}
            raise gcmd.error(str(error))


    def _discard_single_checkpoint(self, request):
        refusal = self._discard_refusal()
        if refusal:
            raise ValueError(refusal)
        self.material._recovery_storage()._retire_power_loss_checkpoint()
        self.material._configuration_save().clear_print_mesh()
        result = {"kind": "checkpoint", "session": request.get("session", self.material.session_id),
                  "id": str(request.get("id", ""))[:64], "state": "complete"}
        self._recovery_retirement_result = result
        return result

    def _handle_recovery_retirement_result(self, web_request):
        try:
            session = web_request.get_str("session", self.material.session_id)
            request_id = web_request.get_str("id", "")
            current = dict(getattr(self, "_recovery_retirement_result", {}) or {})
            if not current:
                current = {"kind": "checkpoint", "id": request_id, "session": session,
                           "state": "unknown" if self._checkpoint_discard_offer() is not None else "complete"}
            current.setdefault("kind", "checkpoint")
            current["session"] = session
            web_request.send({"session": session, "result": current})
        except Exception as error:
            raise web_request.error(str(error))


    def _recovery_machine_state(self, session, values=None, allow_invalid_recovery=False,
                                owner="standalone", single_checkpoint=False):
        """Read current prerequisites; caller still must serialize preparation."""
        if session != self.material.session_id or not isinstance(session, str):
            raise ValueError("Recovery printer session changed")
        now = self.material.printer.get_reactor().monotonic()
        if (self.material.printer.is_shutdown()
                or self.material.printer.lookup_object("webhooks").get_status(now).get("state") != "ready"):
            raise ValueError("Printer is not ready for recovery")
        ace_present = self.material.printer.lookup_object("openace", None) is not None
        if ((owner == "openace") != ace_present
                or self.material.printer.lookup_object("AFC", None) is not None):
            raise ValueError("Another filament manager owns recovery")
        if ace_present:
            ace = openace_status(self.material.printer, now, read_only=True)
            job = ace.get("job")
            if (ace.get("operation", True) is not None or not isinstance(job, dict)
                    or job.get("active") is True or "current_tool" not in job):
                raise ValueError("openACE is busy or does not support saved-print Continue")
        if single_checkpoint:
            self._check_checkpoint_idle(now)
        elif not self.material._idle_for_filament_settings(now, allow_invalid_recovery=allow_invalid_recovery):
            raise ValueError("Another print, pause or identification context owns the printer: " + getattr(self.material, "_idle_settings_refusal", "idle admission was not confirmed"))
        for name in ("filament_operation", "toolhead_operation"):
            operation = getattr(self.material, name, {})
            if self.material._material_operation_active(name):
                raise ValueError("Resolve the material or tool operation before recovery: %s.state=%s" % ("filament_operation" if operation is self.material.filament_operation else "toolhead_operation", str(operation.get("state"))[:80]))
        variables = self.material.printer.lookup_object("save_variables").get_status(now)["variables"]
        if any(type(variables.get(key)) is not int or variables[key] != 0
               for key in ("is_nozzle_setting",)):
            raise ValueError("Inspect the head, then retry Head identification to clear interrupted setup before recovery: " + next(key + "=" + repr(variables.get(key))[:80] + "; expected integer 0" for key in ("is_nozzle_setting",) if type(variables.get(key)) is not int or variables[key] != 0))
        recovery = self.material.printer.lookup_object("wmp_recovery").get_status(now)
        if (recovery.get("homing") is not False or recovery.get("calibration_active") is not False
                or recovery.get("identification", {}).get("state") != "idle"):
            raise ValueError("Homing, calibration or identification prevents recovery: " +
                             ("homing=" + repr(recovery.get("homing"))[:80] if recovery.get("homing") is not False else
                              "calibration_active=" + repr(recovery.get("calibration_active"))[:80] if recovery.get("calibration_active") is not False else
                              "identification.state=" + repr(recovery.get("identification", {}).get("state"))[:80]))
        if self.material.printer.lookup_object("gcode_macro _WMP_RECOVERY_BEGIN").get_status(now).get("active") is not False:
            raise ValueError("Recovery preparation is already active")
        attachment = self.material._attachment(now)
        if attachment.get("state") not in ("attached", "empty"):
            raise ValueError("Head attachment sensors disagree; inspect coupling before recovery")
        if values is not None:
            targets = [("extruder" if i == 0 else "extruder%d" % i,
                        values["last_extruder%d_target" % i]) for i in range(4)]
            targets.append(("heater_bed", values["last_heater_bed_target"]))
            self._recovery_heater_state(now, targets)
        # Historical results are visible to review consistency, not permission
        # gates. A change during the read still invalidates that review.
        return {"session": session, "attachment": attachment,
                "fault_history": variables.get("fail_flag"),
                "calibration_history": recovery.get("calibration_failed")}


    def _check_checkpoint_idle(self, now):
        printer = self.material.printer
        sd = printer.lookup_object("virtual_sdcard")
        stats = printer.lookup_object("print_stats").get_status(now)
        pause = printer.lookup_object("pause_resume").get_status(now)
        if (sd.is_active() is not False or sd.is_cmd_from_sd() is not False
                or pause.get("is_paused") is not False
                or stats.get("state") not in ("standby", "cancelled", "complete", "error")):
            raise ValueError("Finish or cancel the current print before continuing the saved print")
        if (self.material._print_cancel_active()
                or getattr(getattr(self.material, "_recovery_attempt", None), "busy", False)):
            raise ValueError("Wait for the current printer operation to finish")


    def _recovery_heater_state(self, now, targets):
        settings = self.material.printer.lookup_object("configfile").get_status(now)["settings"]
        for name, target in targets:
            heater = self.material.printer.lookup_object(name, None)
            if heater is None:
                if target != 0:
                    raise ValueError("Recovery heater is not installed: " + name)
                continue
            limits = settings.get(name, {})
            minimum, maximum = limits.get("min_temp"), limits.get("max_temp")
            if (any(type(v) not in (int, float) or not math.isfinite(v) for v in (minimum, maximum))
                    or minimum >= maximum or (target != 0 and not minimum <= target <= maximum)):
                raise ValueError("Recovery target is outside configured heater limits: " + name)
            temperature = heater.get_status(now).get("temperature")
            if (type(temperature) not in (int, float) or not math.isfinite(temperature)
                    or not minimum <= temperature <= maximum):
                raise ValueError("Recovery heater temperature is unavailable or invalid: " + name)


    @staticmethod
    def _decode_recovery_json(encoded, limit=16384):
        """Decode bounded JSON without duplicate fields, I/O or side effects."""
        if (not isinstance(encoded, str) or not 0 < len(encoded) <= limit
                or len(encoded) % 2 or not re.fullmatch(r"[0-9a-fA-F]+", encoded)):
            raise ValueError("Invalid encoded recovery request")
        def unique_fields(pairs):
            result = {}
            for key, value in pairs:
                if key in result:
                    raise ValueError("Duplicate recovery request field")
                result[key] = value
            return result
        return json.loads(bytes.fromhex(encoded).decode("utf-8"), object_pairs_hook=unique_fields)


    def _handle_recovery_review(self, web_request):
        """Show what Continue will use: the saved print as it is on disk.

        The fields older screens send (id, session, file, checkpoint, hashes,
        ticket_protocol) are optional and only echoed back.
        """
        try:
            offer = self._checkpoint_discard_offer()
            if offer is None:
                raise ValueError("There is no saved print to continue.")
            if not offer:
                raise ValueError("The saved print cannot be read. Discard it and start the print again.")
            request = {"version": 1, "id": web_request.get_str("id", uuid.uuid4().hex),
                       "session": web_request.get_str("session", self.material.session_id),
                       "file": offer}
            encoded = json.dumps(request, sort_keys=True, separators=(",", ":")).encode("utf-8").hex()
            web_request.send({"selected_file": offer, "request": request, "encoded": encoded})
        except Exception as error:
            raise web_request.error(str(error))


    def _handle_recovery_resolution_review(self, web_request):
        """Older screens ask to reconcile or abandon a finished attempt.

        Nothing needs resolving: an attempt that stopped holds nothing. The
        request is echoed so WMP_RECOVERY_RESOLVE can clear the shown result.
        """
        try:
            request = {"version": 1}
            for key in ("id", "attempt_id", "session", "action"):
                request[key] = web_request.get_str(key, "")
            web_request.send({"request": request})
        except Exception as error:
            raise web_request.error(str(error))


    def cmd_RECOVERY_RESOLVE(self, gcmd):
        """Clear a finished Continue result. REQUEST fields are optional."""
        request = {}
        encoded = gcmd.get("REQUEST", None)
        if encoded:
            try:
                decoded = self._decode_recovery_json(encoded, 4096)
                if isinstance(decoded, dict):
                    request = decoded
            except ValueError:
                pass
        runner = self.material._recovery_attempt
        if runner.busy:
            raise gcmd.error("Continue is still running. Stop it first.")
        runner.record = None
        self._recovery_resolution = {"request": copy.deepcopy(request), "state": "complete",
                                     "message": "Recovery result cleared"}
        gcmd.respond_info(json.dumps({"state": "complete"}, sort_keys=True))


    def _handle_recovery_stop(self, web_request):
        """Stop whatever recovery preparation is running.

        Request fields are ignored. Reactor intent only; never acquires the
        G-code mutex.
        """
        submission = getattr(self, '_recovery_submission', None) or {}
        if getattr(self, '_recovery_command_active', False) and isinstance(submission.get('request'), dict):
            self._recovery_stop_request = copy.deepcopy(submission['request'])
            return web_request.send({'state': 'requested'})
        web_request.send({'state': 'idle', 'message': 'Recovery is not running.'})

    def cmd_RECOVERY_CONTINUE(self, gcmd):
        """Continue the saved print as it is.

        FILE_HEX, REQUEST, ID and TICKET from older screens are optional; the
        saved checkpoint on disk decides what is continued.
        """
        return self._continue_single_checkpoint(gcmd)


    def _continue_single_checkpoint(self, gcmd):
        """Run the ordinary recovery stages for the saved print."""
        gcode = self.material.printer.lookup_object("gcode")
        if getattr(self, "_recovery_command_active", False) or not gcode.get_mutex().test():
            raise gcmd.error("Continue is already running.")
        self._recovery_command_active = True
        self._recovery_stop_request = None
        submission = None
        try:
            request_id = gcmd.get("ID", None)
            if request_id is None or not re.fullmatch(r"[A-Za-z0-9_-]{1,64}", request_id):
                request_id = uuid.uuid4().hex
            review = self._read_single_checkpoint_review()
            request = {"id": request_id, "session": self.material.session_id,
                       "file": review["execution"]["file"]["path"]}
            RecoveryAttempt._validate_request(request)
            submission = {"request": request, "state": "reviewing", "message": "Checking saved print"}
            self._recovery_submission = submission
            self.material._begin_explicit_physical_action("recovery continue")
            cancelled = lambda: self._recovery_stop_request == request
            stages = self.material._recovery_initial_stages(review, cancelled, continue_print=True)
            result = self.material._run_recovery_stages(request, review, stages, cancelled)
            submission["state"] = "attempted"
            gcmd.respond_info(json.dumps(result, sort_keys=True))
            return result
        except (OSError, ValueError, KeyError, TypeError, AttributeError) as error:
            if submission is not None:
                submission.update(state="refused", message=str(error)[:512])
            raise gcmd.error(str(error))
        finally:
            self._recovery_command_active = False
            self._recovery_stop_request = None

    def _read_single_checkpoint_review(self):
        """Check the saved point against the current printer without moving it."""
        material = self.material
        record = material._recovery_storage()._read_power_loss_checkpoint()
        machine = self._recovery_machine_state(material.session_id, owner=record["route"]["owner"],
                                               single_checkpoint=True)
        now = material.printer.get_reactor().monotonic()
        state = record["state"]
        self._recovery_heater_state(now, state["heater_targets"].items())
        toolhead = material.printer.lookup_object("toolhead").get_status(now)
        self._check_recovery_endpoint(toolhead, state["machine_position"])
        saved = material.printer.lookup_object("save_variables").get_status(now)["variables"]
        offsets = material._recovery_offsets([saved.get("t%d_offset" % i) for i in range(4)])
        height_offsets = [row[2] for row in offsets]
        clearance = recovery_clearance(
            record["clearance_z"], material._recovery_bottom_reference(toolhead),
            getattr(material, "recovery_clearance_mm", 10.), max(height_offsets) - min(height_offsets))
        execution = dict(state, file=record["file"], file_position=record["file_position"], mesh=record["mesh"])
        route = record["route"]
        if route["owner"] == "openace":
            execution.update(openace_tool=route["tool"], openace_map=route["map"])
        else:
            filament = material._sensor_filament_status(now, include_identity=False)
            if filament.get(state["head"], {}).get("state") == "empty":
                raise ValueError("Load filament in the saved print head before continuing")
            execution["mapping"] = route["mapping"]
        return {"checkpoint": record, "execution": execution, "machine": machine,
                "clearance": clearance, "offsets": offsets}

    @staticmethod
    def _check_recovery_endpoint(toolhead, endpoint):
        minimum, maximum = toolhead.get("axis_minimum"), toolhead.get("axis_maximum")
        if (not isinstance(minimum, (list, tuple)) or not isinstance(maximum, (list, tuple))
                or len(minimum) < 3 or len(maximum) < 3):
            raise ValueError("Recovery machine travel limits are unavailable")
        for axis in range(3):
            low, high = minimum[axis], maximum[axis]
            if (any(type(v) not in (int, float) or not math.isfinite(v) for v in (low, high))
                    or low >= high or not low <= endpoint[axis] <= high):
                raise ValueError("Recovery endpoint exceeds current machine travel limits")
