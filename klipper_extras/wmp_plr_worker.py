# SPDX-License-Identifier: GPL-3.0-or-later
"""Power Loss Recovery continuation worker and SD/parser handoff."""
import copy
import hashlib
import json
import logging
import math
import os


try:
    from .wmp_plr_jobs import validate_openace_recovery_map
    from .wmp_openace_adapter import openace_status
except ImportError:
    from wmp_plr_jobs import validate_openace_recovery_map
    from wmp_openace_adapter import openace_status


class RecoveryToolSelectionError(ValueError):
    pass


class RecoveryWorker:
    def __init__(self, material):
        self.material = material

    def _recovery_disarm_worker(self):
        pending = getattr(self, "_recovery_pending_worker", None)
        if pending is None:
            return
        pending["armed"] = False
        sd = pending["sd"]
        timer = pending.get("timer")
        try:
            if timer is not None:
                self.material.printer.get_reactor().unregister_timer(timer)
        finally:
            if self._recovery_pending_worker is pending:
                if timer is not None and sd.work_timer is timer:
                    sd.work_timer = None
                self._recovery_pending_worker = None


    def _restore_openace_route(self, execution, guard, retry=False, prelude=None):
        """Restore the job's tool selection without advancing the SD cursor."""
        if "openace_tool" not in execution:
            return
        saved_map = execution["openace_map"]
        route = validate_openace_recovery_map(saved_map["source"], saved_map["pairs"])
        command = 'OPENACE_JOB_MAP MAP="%s"' % json.dumps(route["pairs"], separators=(",", ":"))
        tool = execution["openace_tool"]
        if type(tool) is not int or not 0 <= tool < 256:
            raise ValueError("Saved openACE tool is invalid")
        printer = self.material.printer
        gcode = printer.lookup_object("gcode")
        sd = printer.lookup_object("virtual_sdcard")
        stats = printer.lookup_object("print_stats")
        prelude = {} if prelude is None else prelude

        def check():
            guard()
            if (printer.lookup_object("openace", None) is None
                    or not gcode.get_mutex().test() or sd.is_active() or sd.is_cmd_from_sd()
                    or stats.state != ("paused" if retry else "printing")
                    or stats.filename != execution["file"]["path"] or sd.file_position != execution["file_position"]):
                raise ValueError("openACE recovery lost its printer or SD handoff")

        check()
        try:
            if not prelude.get("map_ready"):
                try:
                    gcode.run_script_from_command(command)
                except printer.command_error as error:
                    if not retry:
                        raise
                    if "already established" not in str(error).lower():
                        try:
                            job = openace_status(printer, read_only=True).get("job") or {}
                        except (OSError, ValueError, KeyError, TypeError, AttributeError, printer.command_error):
                            job = {}
                        if job.get("state") != "established":
                            raise error
                prelude["map_ready"] = True
            check()
            gcode.run_script_from_command("T%d" % tool)
        except printer.command_error as error:
            raise RecoveryToolSelectionError(str(error)) from error
        check()

    def _recovery_queue_worker(self, execution, guard, return_to_print=None, checkpoint=None):
        if checkpoint is None:
            raise ValueError("Continue needs the saved checkpoint")
        """Register an inert SD worker; only durable completion can activate it.

        Caller must finish context/accounting restoration first. No public entry
        invokes this helper yet. Timer registration itself is not continuation.
        """
        guard()
        reactor = self.material.printer.get_reactor()
        sd = self.material.printer.lookup_object("virtual_sdcard")
        gcode = self.material.printer.lookup_object("gcode")
        stats = self.material.printer.lookup_object("print_stats")
        runner = self.material._recovery_attempt
        if (not gcode.get_mutex().test() or not runner.busy or runner.record["state"] != "running"
                or getattr(self, "_recovery_pending_worker", None) is not None
                or sd.is_active() or sd.is_cmd_from_sd()
                or stats.state != "printing" or stats.filename != execution["file"]["path"]
                or sd.file_position != execution["file_position"]):
            raise ValueError("Recovery worker handoff is not owned or ready")
        self.material._execution_evidence()._restore_checkpoint_clearance(checkpoint)
        prelude_error = ""
        prelude = {}
        try:
            self._restore_openace_route(execution, guard, prelude=prelude)
        except RecoveryToolSelectionError as error:
            prelude_error = str(error)
        if not prelude_error and return_to_print is not None:
            return_to_print()
        token = {"armed": False, "timer": None, "sd": sd, "return_to_print": return_to_print,
                 "session": self.material.session_id, "request": copy.deepcopy(runner.record["request"]),
                 "managed": "openace_tool" in execution, "prelude": prelude}
        envelope = getattr(self.material, "_deposition_envelope", None)
        envelope_record = copy.deepcopy(envelope.record) if envelope is not None else None
        self._recovery_pending_worker = token
        continuation = {"state": "scheduled", "file_position": execution["file_position"], "error": ""}
        self.material._execution_evidence()._arm_checkpoint_continuation(sd, checkpoint)
        runner._save(continuation=continuation)
        def verify_observer():
            if envelope is not None:
                self.material._verify_deposition_observer(envelope, envelope_record)
        def work(eventtime):
            if (not token["armed"] or self.material.session_id != token["session"]
                    or runner.record["state"] != "complete" or runner.record["request"] != token["request"]):
                return reactor.NEVER
            # Never dispatch an SD body while the handoff still holds command
            # ownership, even if a reactor implementation invokes us immediately.
            if gcode.get_mutex().test():
                return eventtime + .001
            if prelude_error and not token.get("tool_ready", False):
                self._hold_recovery_tool(sd, stats, runner, token, execution, work, prelude_error)
                return reactor.NEVER
            token["armed"] = False  # A delivered callback is never replayable.
            self._recovery_pending_worker = None
            result = self._recovery_dispatch_sd_worker(
                sd, runner, token, execution["file"]["path"], sd.work_handler,
                verify_observer, eventtime)
            if runner.record.get("continuation", {}).get("state") == "paused":
                self._recovery_bind_paused_worker(sd, runner, token, execution)
            return result
        sd.must_pause_work = False
        token["timer"] = reactor.register_timer(work, reactor.NEVER)
        if token["timer"] is None:
            raise ValueError("Recovery worker registration was not acknowledged")
        sd.work_timer = token["timer"]
        return True


    def _hold_recovery_tool(self, sd, stats, runner, token, execution, work, error):
        """Leave the selected job paused with no worker able to read its file."""
        reactor = self.material.printer.get_reactor()
        token["armed"] = False
        if sd.work_timer is token["timer"]:
            sd.work_timer = None
        token["timer"] = None
        sd.must_pause_work = True
        stats.note_pause()
        self._recovery_tool_hold = {
            "token": token, "execution": execution, "work": work,
            "file": sd.current_file, "original": sd.work_handler,
        }

        def held_worker(eventtime):
            sd.must_pause_work = True
            if sd.work_timer is not None:
                reactor.unregister_timer(sd.work_timer)
                sd.work_timer = None
            return reactor.NEVER

        self._recovery_tool_hold["guarded_worker"] = held_worker
        sd.work_handler = held_worker
        runner._save(continuation={"state": "paused", "file_position": sd.file_position, "error": error})

    def cmd_RECOVERY_RETRY_TOOL(self, gcmd):
        hold = getattr(self, "_recovery_tool_hold", None)
        if hold is None:
            raise gcmd.error("No saved openACE tool selection is paused")
        token, execution = hold["token"], hold["execution"]
        sd = token["sd"]
        printer = self.material.printer
        stats = printer.lookup_object("print_stats")
        reactor = printer.get_reactor()
        runner = self.material._recovery_attempt

        def guard():
            if (self.material.session_id != token["session"] or printer.is_shutdown()
                    or self.material._print_cancel_active()
                    or printer.lookup_object("openace", None) is None
                    or runner.record is None or runner.record["request"] != token["request"]
                    or sd.current_file is not hold["file"] or sd.current_file is None
                    or sd.current_file.closed or stats.filename != execution["file"]["path"]):
                raise ValueError("Saved openACE recovery no longer owns this selected file")

        try:
            guard()
            # A queued stock Resume must not advance the held file. The G-code
            # mutex excludes an executing SD command throughout this retry.
            sd.work_handler = hold["guarded_worker"]
            if sd.work_timer is not None:
                reactor.unregister_timer(sd.work_timer)
                sd.work_timer = None
            sd.must_pause_work = True
            position = execution["file_position"]
            sd.current_file.seek(position)
            sd.file_position = position
            sd.next_file_position = position
            if stats.state != "paused":
                stats.note_pause()
            if not token.get("selection_complete"):
                self._restore_openace_route(execution, guard, retry=True, prelude=token["prelude"])
                token["selection_complete"] = True
        except RecoveryToolSelectionError as error:
            runner._save(continuation={"state": "paused", "file_position": sd.file_position, "error": str(error)})
            raise gcmd.error(str(error))
        except ValueError as error:
            raise gcmd.error(str(error))

        timer = reactor.register_timer(hold["work"], reactor.NEVER)
        if timer is None:
            raise gcmd.error("Recovered SD worker could not be scheduled")
        try:
            stats.note_start()
            if token["return_to_print"] is not None:
                token["return_to_print"]()
            runner._save(continuation={"state": "scheduled", "file_position": sd.file_position, "error": ""})
        except Exception as error:
            reactor.unregister_timer(timer)
            stats.note_pause()
            runner._save(continuation={"state": "paused", "file_position": sd.file_position, "error": str(error)})
            raise gcmd.error(str(error))
        sd.work_handler = hold["original"]
        self._recovery_tool_hold = None
        token.update(timer=timer, armed=True, tool_ready=True)
        sd.must_pause_work = False
        sd.work_timer = timer
        reactor.update_timer(timer, reactor.NOW)


    def _recovery_release_paused_worker(self, cancelled=False):
        hold = getattr(self, "_recovery_tool_hold", None)
        if hold is not None:
            self._recovery_tool_hold = None
            token = hold["token"]
            sd = token["sd"]
            if sd.work_handler is hold["guarded_worker"]:
                sd.work_handler = hold["original"]
            if self._recovery_pending_worker is token:
                self._recovery_disarm_worker()
            runner = self.material._recovery_attempt
            if (cancelled and runner.record["request"] == token["request"]
                    and runner.record.get("continuation", {}).get("state") == "paused"):
                runner._save(continuation=dict(runner.record["continuation"], state="cancelled", error=""))
        binding = getattr(self, "_recovery_paused_worker", None)
        if binding is None:
            return
        if cancelled:
            runner = getattr(self.material, "_recovery_attempt", None)
            if (runner is not None and binding["session"] == self.material.session_id
                    and runner.record is not None and runner.record["request"] == binding["request"]
                    and runner.record["state"] == "complete"
                    and runner.record.get("continuation", {}).get("state") == "paused"):
                runner._save(continuation=dict(runner.record["continuation"], state="cancelled", error=""))
        sd = binding["sd"]
        if sd.work_handler is binding["wrapper"]:
            sd.work_handler = binding["original"]
        self._recovery_paused_worker = None


    def _recovery_bind_paused_worker(self, sd, runner, initial_token, execution):
        """Keep subsequent vendor Resume/M24 workers under this attempt's owner.

        The vendor continues to own pause-state return and timer registration.
        Only its selected worker is wrapped; other jobs regain the original
        handler on terminal completion or the native reset-file event.
        """
        if getattr(self, "_recovery_paused_worker", None) is not None:
            raise ValueError("A recovery pause worker is already owned")
        original = sd.work_handler
        selected_file = sd.current_file
        request = copy.deepcopy(initial_token["request"])
        session = initial_token["session"]
        managed = initial_token.get("managed", False)
        filename = execution["file"]["path"]
        reactor = self.material.printer.get_reactor()
        stats = self.material.printer.lookup_object("print_stats")
        gcode = self.material.printer.lookup_object("gcode")
        def validate():
            if (self.material.session_id != session or self.material.printer.is_shutdown()
                    or self.material._print_cancel_active()
                    or (self.material.printer.lookup_object("openace", None) is not None) != managed
                    or self.material.printer.lookup_object("AFC", None) is not None
                    or runner.record["request"] != request or runner.record["state"] != "complete"
                    or runner.record.get("continuation", {}).get("state") != "paused"
                    or stats.filename != filename or stats.state != "paused"
                    or sd.current_file is not selected_file or selected_file is None
                    or sd.work_handler is not wrapper):
                raise ValueError("Recovered pause no longer owns this Resume")
        def wrapper(eventtime):
            if sd.work_timer is None:
                return reactor.NEVER
            if gcode.get_mutex().test():
                return eventtime + .001
            token = {"session": session, "request": request, "timer": sd.work_timer, "managed": managed}
            result = self._recovery_dispatch_sd_worker(
                sd, runner, token, filename, original, validate, eventtime)
            if runner.record.get("continuation", {}).get("state") in ("complete", "cancelled"):
                self._recovery_release_paused_worker()
            return result
        self._recovery_paused_worker = {"sd": sd, "original": original,
                                       "wrapper": wrapper, "validate": validate,
                                       "session": session, "request": request}
        sd.work_handler = wrapper


    def _recovery_dispatch_sd_worker(self, sd, runner, token, filename, handler,
                                     verify_observer, eventtime):
        """Execute one admitted SD worker with managed failure/outcome handling.

        Scheduling, pause-state return and initial preparation belong to the
        caller. This boundary must not prime, restore accounting or resume a
        timer itself. The temporary error handler belongs only to this dispatch.
        """
        reactor = self.material.printer.get_reactor()
        gcode = self.material.printer.lookup_object("gcode")
        stats = self.material.printer.lookup_object("print_stats")
        original_error = sd.on_error_gcode
        failure = [""]
        class RecoveryErrorScript:
            def render(self):
                failure[0] = "Recovered print command failed"
                return "TURN_OFF_HEATERS"
        sd.on_error_gcode = RecoveryErrorScript()
        try:
            verify_observer()
            runner._save(continuation={"state": "started", "file_position": sd.file_position, "error": ""})
            result = handler(eventtime)
        except Exception as error:
            failure[0] = str(error)
            result = reactor.NEVER
        finally:
            sd.on_error_gcode = original_error
        state = stats.state
        if (failure[0] or state not in ("complete", "paused", "cancelled")
                or state == "paused" and not sd.must_pause_work):
            message = failure[0] or getattr(stats, "error_message", "") or "Recovered SD worker stopped without a confirmed outcome"
            # Never run the stock CANCEL_PRINT movement/reset prefix on an
            # uncertain dispatch. Preserve the selected file and receipt.
            sd.must_pause_work = True
            if sd.work_timer is token["timer"]:
                reactor.unregister_timer(token["timer"])
                sd.work_timer = None
            try:
                if (self.material.session_id != token["session"] or self.material.printer.is_shutdown()
                        or stats.filename != filename
                        or (self.material.printer.lookup_object("openace", None) is not None) != token.get("managed", False)
                        or self.material.printer.lookup_object("AFC", None) is not None):
                    raise ValueError("Recovery failure cleanup lost ownership")
                if stats.state == "printing":
                    stats.note_error(message)
                gcode.run_script("TURN_OFF_HEATERS")
            except Exception as error:
                message += "; heater cleanup: " + str(error)
            runner._save(state="unknown", error=message,
                continuation={"state": "unknown", "file_position": sd.file_position, "error": message})
        else:
            try:
                runner._save(continuation={"state": state, "file_position": sd.file_position, "error": ""})
            except Exception as error:
                message = "Unable to record recovered worker %s outcome: %s" % (state, error)
                runner.record.update(state="unknown", error=message,
                    continuation={"state": "unknown", "file_position": sd.file_position, "error": message})
                try:
                    runner.persist(copy.deepcopy(runner.record))
                except Exception:
                    logging.exception("Unable to persist unresolved recovered worker outcome")
                raise
        return result


    def _recovery_activate_worker(self, request):
        pending = getattr(self, "_recovery_pending_worker", None)
        if pending is None:
            return  # Existing private preparation-only chains have no worker.
        runner = self.material._recovery_attempt
        if (pending["request"] != request or pending["session"] != self.material.session_id
                or runner.record["state"] != "complete" or runner.record["request"] != request
                or not self.material.printer.lookup_object("gcode").get_mutex().test()
                or pending["sd"].work_timer is not pending["timer"]):
            raise ValueError("Recovery worker activation lost ownership")
        pending["armed"] = True
        reactor = self.material.printer.get_reactor()
        reactor.update_timer(pending["timer"], reactor.NOW)


    @staticmethod
    def _validate_recovery_accounting(value):
        for key in ("total_duration", "print_duration", "filament_used"):
            number = value.get(key)
            if type(number) not in (int, float) or not math.isfinite(number):
                raise ValueError("Checkpoint print accounting is unavailable")
        if not 0 <= value["print_duration"] <= value["total_duration"]:
            raise ValueError("Invalid checkpoint elapsed print time")


    def _recovery_start_accounting(self, execution, guard):
        """Initialize vendor accounting at final handoff; does not start SD work.

        The eventual continuation owner must allow the standby -> printing state
        transition. This helper is deliberately absent from preparation stages.
        """
        self._validate_recovery_accounting(execution)
        guard()
        gcode = self.material.printer.lookup_object("gcode")
        sd = self.material.printer.lookup_object("virtual_sdcard")
        stats = self.material.printer.lookup_object("print_stats")
        reactor = self.material.printer.get_reactor()
        identity = {key: execution["file"][key] for key in ("path", "size", "modified")}
        if (not gcode.get_mutex().test() or sd.is_active() or sd.is_cmd_from_sd()
                or stats.state != "standby" or stats.print_start_time is not None
                or stats.filename != execution["file"]["path"]
                or sd.file_position != execution["file_position"]
                or self.material._recovery_active_file(sd, identity) != self.material._print_file(sd, identity)):
            raise ValueError("Recovery accounting requires the selected idle checkpoint")
        # note_start captures the current physical E baseline after recovery prime.
        # A later worker note_start preserves this start clock and resets E again.
        stats.note_start()
        if stats.state != "printing" or stats.print_start_time is None:
            raise ValueError("Recovery print accounting start was not confirmed")
        stats.print_start_time -= execution["total_duration"]
        stats.total_duration = execution["total_duration"]
        stats.init_duration = 0.
        # Preserve all historic non-printing time without inventing its split
        # between initial preparation and pauses. Future pause tracking is native.
        stats.prev_pause_duration = execution["total_duration"] - execution["print_duration"]
        stats.filament_used = execution["filament_used"]
        guard()
        actual = stats.get_status(reactor.monotonic())
        if (actual["state"] != "printing"
                or actual["total_duration"] < execution["total_duration"]
                or not math.isclose(actual["total_duration"] - actual["print_duration"],
                                    stats.prev_pause_duration, abs_tol=1e-7)
                or actual["filament_used"] != execution["filament_used"]):
            raise ValueError("Recovery print accounting restoration was not confirmed")
        return True


    def _recovery_select_file(self, execution, guard):
        """Open and seek the exact bound file; never start the SD worker."""
        gcode = self.material.printer.lookup_object("gcode")
        sd = self.material.printer.lookup_object("virtual_sdcard")
        reactor = self.material.printer.get_reactor()
        info = execution["file"]
        identity = {key: info[key] for key in ("path", "size", "modified")}
        position = execution["file_position"]
        if type(position) is not int or not 0 < position < info["size"]:
            raise ValueError("Invalid recovery file offset")
        def idle():
            guard()
            if not gcode.get_mutex().test() or sd.is_active() or sd.is_cmd_from_sd():
                raise ValueError("Recovery file selection lost command or SD ownership")
        idle()
        full, before = self.material._print_file(sd, identity)
        current = getattr(sd, "current_file", None)
        if current is not None and os.path.realpath(current.name) != full:
            raise ValueError("Another selected file prevents recovery handoff")
        def unchanged(stat_info):
            return (stat_info.st_dev, stat_info.st_ino, stat_info.st_size, stat_info.st_mtime_ns) == before
        expected_digest = info.get("sha256")
        if "sha256" in info and not isinstance(expected_digest, str):
            raise ValueError("Invalid recovery file digest")
        digest = hashlib.sha256() if expected_digest is not None else None
        fd = os.open(full, os.O_RDONLY | os.O_NOFOLLOW | os.O_NONBLOCK)
        with os.fdopen(fd, "rb") as stream:
            if not unchanged(os.fstat(stream.fileno())):
                raise ValueError("Recovery file changed before handoff")
            stream.seek(position - 1)
            if stream.read(1) != b"\n":
                raise ValueError("Recovery file offset is not a completed line boundary")
            if digest is not None:
                stream.seek(0)
                for chunk in iter(lambda: stream.read(1024 * 1024), b""):
                    digest.update(chunk)
                    reactor.pause(reactor.monotonic() + .001)
                    idle()
            if not unchanged(os.fstat(stream.fileno())):
                raise ValueError("Recovery file changed during handoff")
        if ((digest is not None and digest.hexdigest() != expected_digest)
                or self.material._print_file_identity(sd, identity) != (full, before)):
            raise ValueError("Recovery file content changed before selection")
        idle()
        command = gcode.create_gcode_command("WMP_RECOVERY_FILE", "WMP_RECOVERY_FILE", {})
        # Stock parse_gcode_response treats "File opened:" as a new print:
        # it resets both native checkpoints and writes identity route backups.
        # This is an internal reopen of the admitted job, not a new start.
        # Filter only the loader's two announcements on this private command;
        # preserve errors and any unexpected response, and leave M23 unchanged.
        respond_raw = command.respond_raw
        announcements = {"File opened:%s Size:%d" % (info["path"], info["size"]),
                         "File selected"}
        command.respond_raw = lambda message: None if message in announcements else respond_raw(message)
        # The native M23 path only lists root files. Use its actual loader with
        # subdirectory enumeration, then verify its selected descriptor (it can
        # otherwise fall back to a case-insensitive filename match).
        sd._reset_file()
        idle()
        sd._load_file(command, info["path"], check_subdirs=True)
        idle()
        if (self.material._recovery_active_file(sd, identity) != (full, before)
                or sd.file_size != info["size"]):
            raise ValueError("Recovery loader selected different file contents")
        seek = gcode.create_gcode_command("M26", "M26 S%d" % position, {"S": str(position)})
        sd.cmd_M26(seek)
        sd.current_file.seek(position)
        idle()
        if (sd.file_position != position or sd.current_file.tell() != position
                or self.material._recovery_active_file(sd, identity) != (full, before)):
            raise ValueError("Recovery file seek was not confirmed")
        return {"file": info["path"], "file_position": position}


