# SPDX-License-Identifier: GPL-3.0-or-later
"""Paused print filament service context and resume coordinate restoration."""
import copy
import logging
import math
import re
import uuid


try:
    from . import wmp_printer_motion
except ImportError:
    import wmp_printer_motion

class PausedService:
    def __init__(self, material):
        self.material = material

    def cmd_SCREEN_RESUME_PREHEAT(self, gcmd):
        """Retire only the stock screen preheat prefix of an owned tool retry.

        Ordinary pauses/runout keep the stock command bytes and temperatures.
        Manual M104/M109 do not enter this command. No UI freshness observation
        decides whether an old screen temperature may overwrite captured targets.
        """
        try:
            encoded = gcmd.get("COMMAND_HEX")
            if not isinstance(encoded, str) or len(encoded) > 1024:
                raise ValueError("COMMAND_HEX exceeds the 512-byte command limit")
            command = bytes.fromhex(encoded).decode("ascii")
            if not re.fullmatch(r"(?:M104|M109) T[0-3] S[0-9]+|SET_GCODE_VARIABLE MACRO=RESUME VARIABLE=resume_temperature[0-3] VALUE=[0-9]+", command):
                raise ValueError("expected one stock M104/M109 T0..3 S<integer> or RESUME resume_temperature0..3 write; received %r" % command)
        except (ValueError, UnicodeError) as error:
            raise gcmd.error("Screen Resume preheat rejected: %s" % error) from error
        if (not any(self.material.printer.lookup_object(owner, None) is not None for owner in ("openace", "AFC"))
                and self.material._toolchange_pause_status()):
            logging.info("Screen Resume preheat omitted for managed tool-change retry; captured job targets own Resume: %s", command)
            return
        send = lambda: self.material.printer.lookup_object("gcode").run_script_from_command(command)
        if command.startswith("M109 "):
            return self._observe_resume(send, phase="preheating")
        return send()


    def cmd_CAPTURE_PAUSE(self, gcmd):
        # Called at the end of WM PAUSE. A failed capture must not unpause the
        # job or prevent the already-requested heater shutdown/parking.
        prior = getattr(self, "_pause_origin", None)
        if any(self.material.printer.lookup_object(owner, None) is not None
               for owner in ("openace", "AFC")):
            # Retained owner macros do not enter standalone capture. A direct
            # call must not replace or erase a prior standalone pause on handover.
            if prior:
                raise gcmd.error("Another manager owns paused filament service")
            return
        self._pause_origin = None
        try:
            now = self.material.printer.get_reactor().monotonic()
            if self.material.printer.lookup_object("pause_resume").get_status(now).get("is_paused") is not True:
                raise ValueError("Native pause is not established")
            sd = self.material.printer.lookup_object("virtual_sdcard")
            if sd.current_file is None or sd.current_file.closed:
                raise ValueError("No paused SD file")
            attachment = self.material._attachment(now)
            if attachment.get("state") != "attached":
                raise ValueError("Paused head attachment is unknown")
            head = attachment["head"]
            heater = "extruder" if head == "h0" else "extruder" + head[1:]
            if self.material.printer.lookup_object("toolhead").get_status(now).get("extruder") != heater:
                raise ValueError("Paused head and active extruder disagree")
            saved = self.material.printer.lookup_object("gcode_move").saved_states
            if not all(name in saved for name in ("PAUSE", "PAUSEPARK")):
                raise ValueError("Paused return position is missing")
            self._pause_origin = {"id": uuid.uuid4().hex, "session": self.material.session_id,
                                  "head": head, "file": sd.current_file,
                                  "states": copy.deepcopy({name: saved[name] for name in ("PAUSE", "PAUSEPARK")}),
                                  "recipe": self._pause_recipe(now), "position": None,
                                  "offset": list(self.material.printer.lookup_object("gcode_move").get_status(now)["homing_origin"][:3]),
                                  "filament_required": sorted(self.material._job_filament_losses(sd.current_file))}
            self._pause_origin_error = ""
        except (AttributeError, KeyError, TypeError, ValueError) as error:
            self._pause_origin_error = str(error)
            gcmd.respond_info("Paused filament service unavailable: " + str(error))


    def _pause_recipe(self, now):
        return wmp_printer_motion.pause_recipe(self.material.printer, now)


    def _paused_filament_origin(self, head, now):
        """Validate pause ownership; this alone never authorizes service motion."""
        fault = getattr(self.material, "_toolchange_pause", None)
        origin = self.material._fault_service_origin(now) if fault else getattr(self, "_pause_origin", None)
        if not origin or origin["session"] != self.material.session_id:
            raise ValueError("Pause context is unavailable; paused service cannot proceed")
        if (self.material.printer.lookup_object("openace", None) is not None
                or self.material.printer.lookup_object("AFC", None) is not None):
            raise ValueError("Another manager owns paused filament service")
        sd = self.material.printer.lookup_object("virtual_sdcard")
        if (self.material.printer.lookup_object("print_stats").get_status(now).get("state") != "paused"
                or self.material.printer.lookup_object("pause_resume").get_status(now).get("is_paused") is not True
                or sd.is_active() or sd.is_cmd_from_sd()):
            raise ValueError("Wait for the print to finish pausing.")
        if sd.current_file is None or sd.current_file.closed:
            raise ValueError("No paused print is open.")
        position = sd.file_position
        if type(position) is not int or position < 0:
            raise ValueError("Paused file position is invalid")
        if origin.get("kind") != "toolchange":
            self._pause_recipe(now)
        # Any head may be loaded or unloaded during a pause (owner decision D4).
        return {"id": origin["id"], "session": origin["session"],
                "head": origin["head"], "file_position": position}


    def _paused_filament_status(self, now):
        if getattr(self.material, "_toolchange_pause", None):
            try:
                self.material._fault_service_origin(now)
            except (AttributeError, KeyError, TypeError, ValueError) as error:
                return {"available": False, "reason": str(error)}
        origin = getattr(self, "_pause_origin", None)
        if not origin:
            return {"available": False, "reason": "No captured pause context"}
        try:
            context = self._paused_filament_origin(int(origin["head"][1:]), now)
            attachment = self.material._attachment(now)
            if (attachment.get("state") != "attached" or attachment.get("head") not in
                    set(origin.get("filament_required", [])) | {origin["head"]}):
                raise ValueError("Paused head attachment changed")
            return {"available": True, "origin": context, "head": origin["head"],
                    "serviced": bool(origin.get("serviced")),
                    "wipe_completed": bool(origin.get("ready")),
                    "filament_change": bool(origin.get("filament_change")),
                    "declared_filament": origin.get("declared_filament"),
                    "declaration_note": origin.get("declaration_note", ""),
                    "filament_required": sorted(set(origin.get("filament_required", [])) | {origin["head"]})}
        except (AttributeError, KeyError, TypeError, ValueError) as error:
            return {"available": False, "reason": str(error)}


    def _filament_context_valid(self, plan, now):
        """Live check that Load/Unload may run: idle printer or a held pause."""
        self._filament_context_refusal = ''
        def refuse(reason):
            self._filament_context_refusal = reason[:256]
            return False
        if self.material._print_cancel_active():
            return refuse('The print is being cancelled. Wait for it to stop.')
        if plan.get("paused_direct"):
            try:
                self.material._openace_paused_direct_status(plan["head"], now)
                return True
            except (AttributeError, KeyError, TypeError, ValueError) as error:
                return refuse(str(error))
        if not plan.get("pause_origin"):
            if self.material._idle_for_filament_settings(now): return True
            return refuse(getattr(self.material, '_idle_settings_refusal', '') or 'The printer is busy.')
        try:
            self._paused_filament_origin(int(plan["head"][1:]), now)
            return True
        except (AttributeError, KeyError, TypeError, ValueError) as error:
            return refuse(str(error))


    def _observe_resume(self, execute, phase="checking"):
        """Read-only progress for the command lifetime; never an admission flag."""
        if (getattr(self, "_resume_progress", None)
                or any(self.material.printer.lookup_object(owner, None) is not None
                       for owner in ("openace", "AFC"))):
            return execute()
        self._resume_progress = {"phase": phase}
        try:
            if self.material._toolchange_pause_status():
                self._resume_progress["phase"] = "toolchange"
                return execute()
            return self.material._stop_points().run_resume_waits(execute)
        finally:
            # Includes refusal, cancellation, shutdown and nested M24 exits.
            self._resume_progress = {}


    def _resume_phase(self, phase):
        progress = getattr(self, "_resume_progress", None)
        if progress and progress.get("phase") != "toolchange":
            progress["phase"] = phase


    def cmd_CHECK_RESUME(self, gcmd):
        paused_worker = getattr(self.material, "_recovery_paused_worker", None)
        if paused_worker is not None:
            try:
                if self.material._print_cancel_active():
                    raise ValueError("Print cancellation is running")
                paused_worker["validate"]()
            except (OSError, ValueError, KeyError, TypeError, AttributeError) as error:
                raise gcmd.error(str(error))
        printer = self.material.printer
        if any(printer.lookup_object(owner, None) is not None for owner in ("openace", "AFC")):
            return

        now = printer.get_reactor().monotonic()
        try:
            sd = printer.lookup_object("virtual_sdcard")
            if (printer.lookup_object("pause_resume").get_status(now).get("is_paused") is not True
                    or printer.lookup_object("print_stats").get_status(now).get("state") != "paused"
                    or sd.is_active() or sd.is_cmd_from_sd()):
                raise ValueError("Wait for the print to finish pausing before resuming")
            if self.material._print_cancel_active():
                raise ValueError("Print cancellation is running")
            for name, label in (("toolhead_operation", "head movement"),
                                ("filament_operation", "filament movement")):
                if self.material._material_operation_active(name):
                    raise ValueError("Wait for the current " + label + " to finish")
            attachment = self.material._attachment(now)
            head = attachment.get("head")
            if attachment.get("state") != "attached" or head not in ("h0", "h1", "h2", "h3"):
                raise ValueError("Check that a print head is mounted before resuming")
            origin = getattr(self, "_pause_origin", None)
            if (origin and origin.get("session") == self.material.session_id
                    and origin.get("file") is sd.current_file and origin.get("head") != head):
                raise ValueError("Mount the head that was printing before resuming")
            heater = "extruder" if head == "h0" else "extruder" + head[1:]
            if printer.lookup_object("toolhead").get_status(now).get("extruder") != heater:
                raise ValueError("The active extruder does not match the mounted head")
            filament = self.material._sensor_filament_status(now, include_identity=False)
            if filament.get(head, {}).get("state") == "empty":
                raise ValueError("Load filament in Head %d before resuming" % (int(head[1:]) + 1))
            path_sensor = printer.lookup_object("filament_switch_sensor path_" + head[1:], None)
            path = path_sensor.get_status(now) if path_sensor is not None else {}
            if path.get("enabled") is not False and path.get("filament_detected") is False:
                raise ValueError("Check the filament path for Head %d before resuming" % (int(head[1:]) + 1))
        except (AttributeError, KeyError, TypeError, ValueError) as error:
            raise gcmd.error(str(error))
        self._resume_phase("heating")


    def cmd_PREPARE_RESUME_E(self, gcmd):
        """Validate parser correction before the return move, not at the part."""
        self._resume_e_correction = None
        if any(self.material.printer.lookup_object(owner, None) is not None for owner in ("openace", "AFC")):
            raise gcmd.error("Another manager owns paused filament service")
        self.cmd_CHECK_RESUME(gcmd)
        self._resume_phase("returning")
        origin = getattr(self, "_pause_origin", None)
        # Manual state-preserving extrusion can also change the vendor E base.
        # Restore every captured pause; serviced only governs load/wipe policy.
        if not origin:
            return
        try:
            saved = origin["states"]["PAUSE"]
            factor = float(saved["extrude_factor"])
            logical_e = (float(saved["last_position"][3]) - float(saved["base_position"][3])) / factor
            if not math.isfinite(logical_e) or not math.isfinite(factor) or factor <= 0:
                raise ValueError("Invalid saved extrusion coordinate")
        except (AttributeError, KeyError, TypeError, ValueError, ZeroDivisionError) as error:
            raise gcmd.error("Cannot prepare paused extrusion coordinate: " + str(error))
        self._resume_e_correction = logical_e


    def cmd_RESTORE_RESUME_E(self, gcmd):
        # The macro prepared this before any return motion. Do not fail a
        # completed return on a new sensor poll, recipe edit or UI state.
        if any(self.material.printer.lookup_object(owner, None) is not None for owner in ("openace", "AFC")):
            raise gcmd.error("Another manager owns paused filament service")
        logical_e = getattr(self, "_resume_e_correction", None)
        self._resume_e_correction = None
        if logical_e is not None:
            self.material.printer.lookup_object("gcode").run_script_from_command("G92 E%.17g" % logical_e)


