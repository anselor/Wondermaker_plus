# SPDX-License-Identifier: GPL-3.0-or-later
"""Command ingress, sequence retirement and explicit operation routing."""
import logging
import re
import uuid

try:
    from .wmp_openace_adapter import openace_local_owner
except ImportError:
    from wmp_openace_adapter import openace_local_owner


class CommandRouting:
    def __init__(self, material):
        self.material = material

    def _material_operation_active(self, name):
        state = getattr(self.material, name, {}).get("state")
        return state in ("pending", "running")


    def _begin_explicit_physical_action(self, action, allow_active=False):
        """A fresh user action retires a tool-change fault saved by an earlier one.

        The vendor fail_flag only describes the change that set it; the action
        about to run checks the live attachment, dock and lock sensors itself.
        Head identification also clears a leftover vendor setup mode, which
        turns the dock sensor checks off. Internal macros must not call this.
        """
        printer = self.material.printer
        if printer.lookup_object("AFC", None) is not None:
            return
        rebuild = openace_local_owner(printer)
        if (action == "calibration" and rebuild is not None
                and (rebuild.operation is not None or rebuild.job_active)):
            raise ValueError("Wait for the openACE operation to finish before calibrating")
        saved_object = printer.lookup_object("save_variables", None)
        if saved_object is None:
            return
        now = printer.get_reactor().monotonic()
        saved = saved_object.get_status(now).get("variables", {})
        old = saved.get("fail_flag", 0)
        mode = saved.get("is_nozzle_setting", 0)
        if action == "head identification" and mode != 0:
            recovery = printer.lookup_object("wmp_recovery", None)
            current = recovery.get_status(now) if recovery is not None else {}
            if (current.get("homing") or current.get("calibration_active")
                    or current.get("identification", {}).get("state") in ("pending", "running")):
                raise ValueError("Wait for homing, calibration or head identification to finish.")
            if self.material._attachment(now).get("state") not in ("attached", "empty"):
                raise ValueError("Head coupling sensors disagree. Check the head is seated on the "
                                 "carriage or fully docked.")
            gcode = printer.lookup_object("gcode")
            try:
                gcode.run_script_from_command("SAVE_VARIABLE VARIABLE=is_nozzle_setting VALUE=0")
                saved = saved_object.get_status(printer.get_reactor().monotonic()).get("variables", {})
                if saved.get("is_nozzle_setting") != 0:
                    raise ValueError("the saved value did not change")
            except Exception as error:
                raise ValueError("Could not turn the leftover head setup mode off (%s). Restart the printer, "
                                 "then retry Head identification." % error) from error
            logging.info("Head identification cleared a leftover head setup mode")
        if old != 0:
            # The saved-variable status exposes the live dictionary.
            saved["fail_flag"] = 0
            logging.info("Fresh %s retires earlier toolhead fault %r", action, old)
        else:
            saved.setdefault("fail_flag", 0)


    def _cancel_routes_ready(self):
        """Admit legacy script/API Cancel before run_script acquires its mutex.

        Nested Cancel binds the current job without waiting for its own mutex,
        then unwinds the enclosing command tails. Direct SD and HTTP scripts use
        the same intent and deferred command-owned cleanup.
        """
        gcode = self.material.printer.lookup_object("gcode")
        if getattr(self, "_cancel_script_wrapper", None) is not None:
            return
        original_script = gcode.run_script
        gcode.register_command("_WMP_TOOLCHANGE_FAULT", self.material.cmd_TOOLCHANGE_FAULT)
        gcode.register_command("_WMP_DOCK_REHOME_XY", self.material._toolchange_repair().cmd_DOCK_REHOME_XY)
        gcode.register_command("_WMP_SCREEN_RESUME_PREHEAT", self.material.cmd_SCREEN_RESUME_PREHEAT)
        sd = self.material.printer.lookup_object("virtual_sdcard", None)
        if sd is not None and callable(getattr(sd, "do_resume", None)):
            original_sd_resume = sd.do_resume
            def sd_resume():
                if self.material._toolchange_pause_status():
                    raise gcode.error("Tool change is paused; use Resume to retry the tool change before continuing this job")
                return original_sd_resume()
            sd.do_resume = sd_resume
        for name in ("RESUME", "M24"):
            original = gcode.register_command(name, None)
            if original is not None:
                def resume(gcmd, original=original):
                    def execute():
                        if not self.material._retry_paused_toolchange(gcmd):
                            return original(gcmd)
                    return self.material._observe_resume(execute)
                gcode.register_command(name, resume)
        original_cancel = gcode.register_command("CANCEL_PRINT", None)
        if original_cancel is None:
            raise self.material.printer.config_error("Managed cancellation requires CANCEL_PRINT")
        self.material._stop_points().install()
        def other_owner():
            return (self.material.printer.lookup_object("openace", None) is not None
                    or self.material.printer.lookup_object("AFC", None) is not None)
        def request_cancel():
            sd = self.material.printer.lookup_object("virtual_sdcard")
            stats = self.material.printer.lookup_object("print_stats")
            if sd.current_file is None and not sd.is_active() and not sd.is_cmd_from_sd():
                pending = self.material._print_service().cancel_current_pending_start()
                if pending is not None:
                    return pending
                gcode.respond_info("No open print to cancel")
                return
            binding = {"session": self.material.session_id, "file": stats.filename, "handle": sd.current_file}
            return self.material._begin_print_cancel("legacy_cancel_" + uuid.uuid4().hex, binding)
        def guarded_cancel(gcmd):
            if other_owner():
                return original_cancel(gcmd)
            try:
                request_cancel()
            except (OSError, ValueError, KeyError, TypeError, AttributeError) as error:
                raise gcode.error(str(error))
            # Returning would execute the rest of the enclosing macro and its
            # caller. Unwind both; an SD error fallback coalesces the same intent.
            raise gcode.error("Print cancellation requested; remaining macro commands retired")
        gcode.register_command("CANCEL_PRINT", guarded_cancel,
                               desc="Cancel through managed print ingress")
        def script(script):
            if other_owner():
                if self.material.printer.lookup_object("AFC", None) is not None:
                    return original_script(script)
                if self._script_command_names(script) == ["CANCEL_PRINT"]:
                    ace = self.material.printer.lookup_object("openace")
                    if self.material._stop_points().request_openace_print_stop(ace):
                        return
                boundary = self.material._execution_sd_boundary()
                result = original_script(script)
                if boundary is not None:
                    self.material._execution_command_completed(boundary)
                return result
            commands = self._script_command_names(script)
            if "CANCEL_PRINT" in commands:
                try:
                    return request_cancel()
                except (OSError, ValueError, KeyError, TypeError, AttributeError) as error:
                    raise gcode.error(str(error))
            if commands == ["M112"]:
                return original_script(script)
            allow_hold = self._cancel_cooling_script(script, commands)
            if commands in (["WMP_RESOLVE_PRINT_CANCEL"],):
                allow_hold = True
            if commands in (["RESTART"], ["FIRMWARE_RESTART"]) and gcode.is_printer_ready is False:
                allow_hold = True
            session, generation = self.material.session_id, getattr(self, "_command_generation", 0)
            def check():
                if (session != self.material.session_id or generation != getattr(self, "_command_generation", 0)
                        or (not allow_hold and self.material._print_cancel_active())):
                    raise gcode.error("Command invalidated by cancellation or restart; submit a new command")
                if other_owner():
                    raise gcode.error("Standalone command owner changed")
            boundary = self.material._execution_sd_boundary()
            process = getattr(gcode, "_process_commands", None)
            if callable(process):
                # Retained dispatcher accepts an iterable. Check immediately
                # before each original line, including after a yielding command,
                # without formatting/parsing an additional G-code command.
                def lines():
                    for line in script.split('\n'):
                        check()
                        yield line
                with gcode.get_mutex():
                    check()
                    if any(name in ("G28", "G29", "_CHANGE_TOOL", "PARK_CURRENT_TOOL", "LOCK", "UNLOCK",
                                    "BED_MESH_CALIBRATE", "PID_CALIBRATE", "SHAPER_CALIBRATE", "PROBE_CALIBRATE",
                                    "NOZZLE_PREPARE", "NOZZLE_CALIBRATE_TOOL_OFFSET", "RAPID_MODE", "_WMP_CALIBRATION_TOOL")
                           or re.fullmatch(r"T[0-3]", name) for name in commands):
                        try:
                            self._begin_explicit_physical_action("UNLOCK" if commands == ["UNLOCK"] else "console motion")
                        except ValueError as error:
                            raise gcode.error(str(error)) from error
                    try:
                        result = process(lines(), need_ack=False)
                    except Exception as error:
                        if self.material._capture_toolchange_pause(boundary, commands, error):
                            return
                        raise
            else:
                # Compatibility for a dispatcher without the retained iterator
                # API: preserve the previous queue fence rather than bypass it.
                prefix = "WMP_CHECK_SCRIPT_GENERATION SESSION=%s GENERATION=%d ALLOW_HOLD=%d" % (
                    session, generation, allow_hold)
                guarded = []
                for line in script.split('\n'):
                    if line.split(';', 1)[0].strip(): guarded.append(prefix)
                    guarded.append(line)
                result = original_script("\n".join(guarded))
            if boundary is not None:
                self.material._execution_command_completed(boundary)
            return result
        self._cancel_script_wrapper = script
        gcode.run_script = script


    @staticmethod
    def _cancel_cooling_script(script, commands):
        """Admit explicit cooling and its diagnostics during live cancellation.

        A mixed batch containing movement or heating is not a cooling request.
        Old-generation requests remain retired regardless of this classification.
        """
        if not commands:
            return True
        for line, command in zip((line for line in script.split('\n')
                                  if line.strip().split(';', 1)[0].strip()), commands):
            if command in ("TURN_OFF_HEATERS", "M118", "RESPOND"):
                continue
            if command in ("M104", "M140"):
                target = re.search(r'(?i)\bS\s*([-+]?\d+(?:\.\d*)?)\s*(?:;.*)?$', line)
            elif command == "SET_HEATER_TEMPERATURE":
                targets = re.findall(r'(?i)\bTARGET\s*=\s*([-+]?\d+(?:\.\d*)?)(?:\s|$)', line)
                if len(targets) != 1 or float(targets[0]) != 0:
                    return False
                continue
            else:
                return False
            if target is None or float(target[1]) != 0:
                return False
        return True


    @staticmethod
    def _script_command_names(script):
        # Same command-name parsing as the retained vendor GCodeDispatch.
        commands = []
        for line in script.split('\n'):
            line = line.strip().split(';', 1)[0]
            if not line.strip():
                continue
            parts = re.split('([A-Z_]+|[A-Z*/])', line.upper())
            index = 3 if len(parts) >= 3 and parts[1] == 'N' else 1
            commands.append(parts[index] + parts[index + 1].strip() if len(parts) > index + 1 else "")
        return commands


    @classmethod
    def _script_has_print_cancel(cls, script):
        return "CANCEL_PRINT" in cls._script_command_names(script)


    def cmd_CHECK_SCRIPT_GENERATION(self, gcmd):
        allow_hold = gcmd.get_int("ALLOW_HOLD", minval=0, maxval=1) == 1
        self._check_command_generation(gcmd, allow_hold)


    def _check_command_generation(self, gcmd, allow_cancel_hold=False, finish_coupling=False, coupling_region=False, coupling_owner=None):
        """Stop a macro tail at the next command once the print is being cancelled.

        SESSION and GENERATION on the command line (older macros) are not
        compared. The live print-cancel state decides; an admitted coupling
        stroke or back-off may still finish so the head is not left half-coupled.
        Vendor dispatch aborts the remaining script on this command error.
        """
        if allow_cancel_hold or not self.material._print_cancel_active():
            return
        cancellation = self.material._cancellation()
        service = getattr(self.material, '_toolhead_service', None)
        regions = getattr(service, '_coupling_regions', None)
        if coupling_region and regions is not None and regions.allows(gcmd):
            return
        finish_generation = getattr(cancellation, "_coupling_finish_generation", None)
        if (finish_coupling and (regions is None or regions.scope is None)
                and finish_generation is not None
                and getattr(self, "_command_generation", 0) == finish_generation + 1
                and getattr(cancellation, "_print_cancel", {}).get("phase") == "stopping"):
            return
        printer = self.material.printer
        if (getattr(printer, "is_shutdown", lambda: False)() or getattr(printer, "quick_stop_flag", False)
                or self.material.stop_requested() is None):
            # Not an ordinary Stop of this print: report it as a fault.
            raise gcmd.error("Stopped: the printer was stopped or a different print is being cancelled")
        raise gcmd.error("Print cancellation requested; stopped at command boundary")
