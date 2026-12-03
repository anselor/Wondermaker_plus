# SPDX-License-Identifier: GPL-3.0-or-later
"""Managed print cancellation.

Cancel acts on the print that is open when it is pressed. Progress is kept in
memory for the screen; nothing is saved or restored across a restart.
"""
import copy
import logging
import re
import uuid


class PrintCancellation:
    _CANCEL_STAGES = ("stopping", "draining", "cooling", "invalidating", "cancelling", "clearing_pause")

    def __init__(self, material):
        self.material = material
        self._sd_generation = 0
        self._clearable_cancel = None

    def note_sd_reset(self):
        self._sd_generation += 1
        self._clearable_cancel = None

    def can_clear_cancelled(self):
        record = getattr(self, "_print_cancel", {})
        return (record.get("state") == "complete"
                and self._clearable_cancel == (record.get("id"), self._sd_generation))

    def _handle_clear_cancelled(self, web_request):
        """Close the cancelled file so the print screen returns to idle.

        Request fields are ignored; the live print state decides.
        """
        material = self.material
        printer = material.printer
        try:
            gcode = printer.lookup_object("gcode")
            with gcode.get_mutex():
                now = printer.get_reactor().monotonic()
                sd = printer.lookup_object("virtual_sdcard")
                stats = printer.lookup_object("print_stats")
                pause = printer.lookup_object("pause_resume").get_status(now)
                if stats.state != "cancelled":
                    raise ValueError("No cancelled print is open.")
                if (sd.is_active() or sd.is_cmd_from_sd()
                        or pause.get("is_paused") is not False
                        or material.print_submission.get("state") == "pending"):
                    raise ValueError("Wait for the print to stop before clearing the file.")
                self._clearable_cancel = None
                gcode.run_script_from_command("SDCARD_RESET_FILE")
        except ValueError as error:
            raise web_request.error(str(error))
        web_request.send({"state": "complete"})

    @staticmethod
    def _request_id(web_request):
        """A new id for this cancel; request fields are ignored."""
        return "cancel_" + uuid.uuid4().hex

    def _handle_print_cancel_review(self, web_request):
        """Compatibility echo for screens that still ask before cancelling.

        Nothing is reserved. ``wmp/print/cancel`` acts on the print that is
        open when it is pressed; the returned token is not checked.
        """
        try:
            if web_request.get_str('start', ''):
                return self.material._print_service().review_pending_stop(web_request)
            if self.material.printer.lookup_object('openace', None) is not None:
                return self.material._openace_cancel_port().review(web_request)
            stats = self.material.printer.lookup_object("print_stats")
            request = {"id": self._request_id(web_request),
                       "session": self.material.session_id,
                       "file": web_request.get_str("file", stats.filename),
                       "token": uuid.uuid4().hex}
            web_request.send({"request": request})
        except (OSError, ValueError, KeyError, TypeError, AttributeError) as error:
            raise web_request.error(str(error))

    def _live_binding(self):
        sd = self.material.printer.lookup_object("virtual_sdcard")
        stats = self.material.printer.lookup_object("print_stats")
        return {"session": self.material.session_id, "file": stats.filename, "handle": sd.current_file}

    def _handle_print_cancel(self, web_request):
        """Stop the print that is open now. Identity fields are ignored."""
        try:
            if web_request.get_str('start', ''):
                return self.material._print_service().cancel_pending_stop(web_request)
            if self.material.printer.lookup_object('openace', None) is not None:
                return self.material._openace_cancel_port().cancel(web_request)
            request_id = self._request_id(web_request)
            sd = self.material.printer.lookup_object("virtual_sdcard")
            if sd.current_file is None and not sd.is_active() and not sd.is_cmd_from_sd():
                pending = self.material._print_service().cancel_current_pending_start()
                if pending is not None:
                    return web_request.send(pending)
                return web_request.send(self._idle_cleanup(request_id))
            web_request.send(self._begin_print_cancel(request_id, self._live_binding()))
        except (OSError, ValueError, KeyError, TypeError, AttributeError) as error:
            raise web_request.error(str(error))

    def _live_resolution(self):
        """Choose cleanup for an earlier cancel that did not finish, from live state."""
        sd = self.material.printer.lookup_object("virtual_sdcard")
        if sd.is_active() or sd.is_cmd_from_sd():
            raise ValueError("A print is running; use Stop.")
        binding = self._live_binding()
        if sd.current_file is not None:
            return binding, "finish_cleanup"
        binding["idle_resolution"] = True
        return binding, "finish_idle_cleanup"

    def _handle_print_cancel_resolution_review(self, web_request):
        """Compatibility echo; WMP_RESOLVE_PRINT_CANCEL does not check it."""
        try:
            unused, action = self._live_resolution()
            request = {"id": self._request_id(web_request),
                       "session": web_request.get_str("session", self.material.session_id),
                       "cancel_id": web_request.get_str("cancel_id", self._print_cancel.get("id", "")),
                       "token": uuid.uuid4().hex, "action": action, "job_id": ""}
            messages = {"finish_cleanup": "Finish cancelling the open print",
                        "finish_idle_cleanup": "Turn the heaters off and clear the pause"}
            web_request.send({"request": request, "file": self._print_cancel.get("file", ""),
                              "message": messages[action]})
        except (OSError, ValueError, KeyError, TypeError, AttributeError) as error:
            raise web_request.error(str(error))

    def cmd_RESOLVE_PRINT_CANCEL(self, gcmd):
        """Finish cancel cleanup from the live printer state. REQUEST is ignored."""
        request = {}
        try:
            request = self.material._decode_recovery_json(gcmd.get("REQUEST", ""), limit=4096)
        except (ValueError, KeyError, TypeError):
            request = {}
        if not isinstance(request, dict):
            request = {}
        try:
            binding, action = self._live_resolution()
            self._print_cancel_resolution = dict(request, state="pending", message="Finishing cancel cleanup")
            if not self._print_cancel:
                self._print_cancel = {"version": 2, "id": request.get("cancel_id") or "cancel_" + uuid.uuid4().hex,
                                      "session": self.material.session_id, "file": binding["file"],
                                      "state": "pending", "phase": "stopping", "message": ""}
            self._print_cancel["message"] = "Finishing cancel cleanup"
            self._cancel_print_cleanup(binding, self._print_cancel_stage)
            self._print_cancel.update(state="complete", phase="complete", message="Print cancelled")
            self.material._recovery_release_paused_worker(cancelled=True)
            self._print_cancel_resolution.update(state="complete", message="Print cancelled")
        except Exception as error:
            self._print_cancel.update(state="unknown", message=str(error))
            self._print_cancel_interrupted_stages()
            self._print_cancel_resolution = dict(request, state="unknown", message=str(error))
            raise gcmd.error(str(error))
        gcmd.respond_info("Print cancelled")

    def _idle_cleanup(self, request_id):
        """Cancel with no open print: heaters off and pause cleared."""
        gcode = self.material.printer.lookup_object("gcode")
        with gcode.get_mutex():
            gcode.run_script_from_command("M400\nTURN_OFF_HEATERS\nCLEAR_PAUSE")
        return {"id": request_id, "session": self.material.session_id, "file": "",
                "state": "no_op", "phase": "complete", "message": "Nothing is printing; heaters are off."}

    def _print_cancel_unresolved(self):
        """True only while this process is running cancel cleanup."""
        return getattr(self, "_print_cancel", {}).get("state") == "pending"

    def _print_cancel_active(self):
        return getattr(self, "_print_cancel", {}).get("state") == "pending"

    def _record_print_cancel(self):
        """Cancel progress is kept in memory only."""

    def _print_cancel_stage(self, name, state="running"):
        record = self._print_cancel
        if "stages" not in record:
            record.update(version=max(2, record.get("version", 2)),
                          stages=[{"name": n, "state": "pending"} for n in self._CANCEL_STAGES])
        record["phase"] = name
        for stage in record["stages"]:
            if stage["name"] == name:
                stage["state"] = state
                break

    def _print_cancel_interrupted_stages(self):
        for stage in self._print_cancel.get("stages", []):
            if stage["state"] == "running":
                stage["state"] = "unknown"

    def _restore_print_cancel(self):
        """Nothing is restored after a restart; Klipper's own state is current."""
        self._print_cancel_live_binding = None
        self._print_cancel = {}
        self._print_cancel_resolution = {}


    def _begin_print_cancel(self, request_id, binding):
        """Stop the open print and schedule cleanup once its commands drain.

        A second press while cleanup runs returns the running record.
        """
        if not isinstance(request_id, str) or not re.fullmatch(r"[A-Za-z0-9_-]{1,96}", request_id):
            request_id = "cancel_" + uuid.uuid4().hex
        if self._print_cancel_active():
            return copy.deepcopy(self._print_cancel)
        binding = dict(binding)
        sd_generation = self._sd_generation
        sd = self.material.printer.lookup_object("virtual_sdcard")
        stats = self.material.printer.lookup_object("print_stats")
        reactor = self.material.printer.get_reactor()
        gcode = self.material.printer.lookup_object("gcode")
        current_refusal = ['']
        def current():
            def refuse(reason):
                current_refusal[0] = reason
                return False
            current_refusal[0] = ''
            if self.material.printer.is_shutdown(): return refuse('printer is shut down')
            state = self.material.printer.lookup_object("webhooks").get_status(reactor.monotonic()).get("state")
            if state != "ready": return refuse('webhooks.state=' + repr(state)[:80])
            if self.material.printer.lookup_object("openace", None) is not None: return refuse('openace owner is present')
            if self.material.printer.lookup_object("AFC", None) is not None: return refuse('AFC owner is present')
            if stats.filename != binding["file"]: return refuse('a different print was opened')
            if binding["handle"] is None: return refuse('no print file is open')
            if sd.current_file is not binding["handle"]: return refuse('a different print was opened')
            return True
        if not current() or stats.state not in ("printing", "paused", "error"):
            raise ValueError("Nothing is printing.")
        # In-process stop signal for running loops (homing, print start).
        self._coupling_finish_generation = getattr(self.material, "_command_generation", 0)
        self.material._command_generation = getattr(self.material, "_command_generation", 0) + 1
        self._print_cancel_live_binding = dict(binding, cancel_id=request_id)
        self._print_cancel = {"version": 2, "id": request_id, "session": self.material.session_id,
            "file": binding["file"], "state": "pending", "phase": "stopping",
            "message": "Waiting for current work to stop",
            "stages": [{"name": n, "state": "running" if n == "stopping" else "pending"}
                       for n in self._CANCEL_STAGES]}
        def unknown(error):
            self._print_cancel.update(state="unknown", message=str(error))
            self._print_cancel_interrupted_stages()
        sd.must_pause_work = True
        if (self.material.filament_operation.get("state") == "running"
                and self.material.filament_operation.get("session") == self.material.session_id):
            self.material.filament_operation.update(cancel_requested=True,
                message="Print cancelled; waiting for filament service to stop")
        phase = self._print_cancel_stage
        timer = None
        def retire_timer():
            nonlocal timer
            if timer is not None:
                reactor.unregister_timer(timer)
                timer = None
        def cleanup(eventtime):
            waiting = False
            try:
                if self._print_cancel.get("id") != request_id or self._print_cancel.get("state") != "pending":
                    return reactor.NEVER
                if not current():
                    raise ValueError("Cancel cleanup skipped: " + (current_refusal[0] or "the print changed"))
                if sd.is_active() or sd.is_cmd_from_sd() or gcode.get_mutex().test():
                    waiting = True
                    return eventtime + .05
                with gcode.get_mutex():
                    result = self._cancel_print_cleanup(binding, phase)
                    warnings = result.get("warnings", []) if isinstance(result, dict) else []
                    message = "Print cancelled" + ("; housekeeping warnings: " + "; ".join(warnings)[:384] if warnings else "")
                    self._print_cancel.update(state="complete", phase="complete", message=message)
                    if self._sd_generation == sd_generation:
                        self._clearable_cancel = (request_id, sd_generation)
            except Exception as error:
                unknown(error)
            finally:
                # NEVER stops scheduling but leaves the callback and job binding
                # in the reactor's timer list. Only a live wait owns this timer.
                if not waiting:
                    retire_timer()
            return reactor.NEVER
        try:
            timer = reactor.register_timer(cleanup, reactor.NEVER)
            if timer is None:
                raise ValueError("Print cancellation worker registration failed")
            reactor.update_timer(timer, reactor.NOW)
        except Exception as error:
            try:
                unknown(error)
            finally:
                retire_timer()
            raise
        return copy.deepcopy(self._print_cancel)


    def _cancel_print_cleanup(self, binding, phase=lambda name, state="running": None):
        """Clean up a stopped SD job and lower its homed bed.

        The caller stops SD dispatch and holds the G-code mutex. Every stage
        runs even when an earlier one failed; heaters are always turned off.
        """
        self.material._close_stop_waits()
        sd = self.material.printer.lookup_object("virtual_sdcard")
        stats = self.material.printer.lookup_object("print_stats")
        gcode = self.material.printer.lookup_object("gcode")
        reactor = self.material.printer.get_reactor()
        idle_resolution = binding.get("idle_resolution") is True
        cancelled = [idle_resolution]
        def guard():
            # Cleanup is best effort; it only stops if the printer shut down
            # or another print was started meanwhile.
            if self.material.printer.is_shutdown():
                raise ValueError("Cancel cleanup stopped: the printer is shut down")
            if sd.is_active() or sd.is_cmd_from_sd():
                raise ValueError("Cancel cleanup stopped: a print is running")
            if not idle_resolution and not cancelled[0] and sd.current_file is not binding["handle"]:
                raise ValueError("Cancel cleanup stopped: a different print was opened")
        def run(command):
            guard()
            gcode.run_script_from_command(command)
            guard()
        guard()
        errors, warnings = [], []
        def cleanup_phase(name, state="running"):
            try:
                phase(name, state)
            except Exception as error:
                warnings.append("cleanup progress: " + str(error))
        def attempt(name, callback):
            cleanup_phase(name)
            try:
                guard()
                callback()
                guard()
            except Exception as error:
                errors.append(name + ": " + str(error))
                cleanup_phase(name, "failed")
                return False
            cleanup_phase(name, "complete")
            return True
        cleanup_phase("stopping", "complete")
        def drain():
            run("M400")
            try:
                from .wmp_stop_points import finish_cancelled_toolchange
            except ImportError:
                from wmp_stop_points import finish_cancelled_toolchange
            finish_cancelled_toolchange(self.material.printer, lambda: guard() is None)
        drained = attempt("draining", drain)
        def cool():
            run("TURN_OFF_HEATERS")
            names = self.material.printer.lookup_object("heaters").get_all_heaters()
            if not isinstance(names, (list, tuple)) or not names:
                raise ValueError("Heater inventory is unavailable")
            for name in names:
                target = self.material.printer.lookup_object(name).get_status(reactor.monotonic()).get("target")
                if type(target) not in (int, float) or target != 0:
                    raise ValueError("Heater shutdown is not confirmed for %s" % name)
        attempt("cooling", cool)
        def invalidate():
            run("_WMP_PRINT_CONTEXT_CLEAR RETIRE_CHECKPOINT=1")
            run("SET_GCODE_VARIABLE MACRO=START_PRINT VARIABLE=print_body_ready VALUE=False")
        attempt("invalidating", invalidate)
        def close_file():
            if not idle_resolution:
                try:
                    sd.do_cancel()
                finally:
                    # A handler can throw after closing the file. Recognize the
                    # same file's actual outcome so pause cleanup remains reachable.
                    if sd.current_file is None and binding["handle"].closed:
                        cancelled[0] = True
                # Retiring a running SD command unwinds through note_error().
                # The vendor then clears print_start_time, so its later
                # note_cancel() intentionally leaves that terminal error intact.
                # Confirm the stopped, closed job rather than requiring the
                # historical label to change; preserve its diagnostic message.
                guard()
                if stats.state not in ("cancelled", "error") or not cancelled[0]:
                    raise ValueError("SD cancellation was not confirmed")
        attempt("cancelling", close_file)
        def clear_pause():
            run("CLEAR_PAUSE")
            if self.material.printer.lookup_object("pause_resume").get_status(reactor.monotonic()).get("is_paused") is not False:
                raise ValueError("Native pause cleanup was not confirmed")
            self.material._recovery_release_paused_worker(cancelled=True)
        attempt("clearing_pause", clear_pause)
        # Lower only an actual cancelled job after its queued motion drained.
        # The shared helper clamps physical Z, then parks only with homed axes,
        # actual clearance and confirmed attachment. No home, pickup, E or wipe.
        mesh_cleared = False
        if drained and cancelled[0] and not idle_resolution:
            try:
                run("BED_MESH_CLEAR")
                mesh_cleared = True
                run("_WMP_PRINT_LOWER_BED PARK=1")
                run("M400")
            except Exception as error:
                warnings.append("bed lowering/parking: " + str(error))
        # These independent actions restore stock non-motion housekeeping.
        housekeeping = ["M107"] + ([] if mesh_cleared else ["BED_MESH_CLEAR"]) + ["M220 S100",
            "SET_GCODE_VARIABLE MACRO=START_PRINT VARIABLE=adaptive_mesh VALUE=0",
            "RESET_FLOW_EXTRUDER"]
        # Keep the selected tool mapping and physical Z reference. A cancelled
        # attempt did not acquire ownership of the user's persistent selection.
        try:
            settings = self.material.printer.lookup_object("configfile").get_status(reactor.monotonic())["settings"]
            housekeeping.extend([
                "SET_VELOCITY_LIMIT VELOCITY=%s ACCEL=%s" % (settings["printer"]["max_velocity"], settings["printer"]["max_accel"]),
                "SET_IDLE_TIMEOUT TIMEOUT=%s" % settings["idle_timeout"]["timeout"]])
        except (AttributeError, KeyError, TypeError, ValueError) as error:
            warnings.append("speed/idle-timeout settings unavailable: " + str(error))
        housekeeping.append("_WMP_CASE_LIGHT_PRINT_END")
        for command in housekeeping:
            try:
                run(command)
            except Exception as error:
                warnings.append(command.split()[0] + ": " + str(error))
        if warnings:
            logging.warning("Cancellation housekeeping warnings: %s", "; ".join(warnings))
        if errors:
            raise ValueError("; ".join(errors))
        return {"state": "complete", "file": binding["file"], "message": "Print cancelled",
                "warnings": warnings}


