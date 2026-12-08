# SPDX-License-Identifier: GPL-3.0-or-later
"""Standalone print admission, file binding and submission.

Owns print request history and submission results; the coordinator supplies
material state, owner routing and PLR startup evidence."""
import copy
import uuid
import json
import logging
import math
import os
import re
import stat


class UsedTools:
    """Slicer tools a G-code body selects: T<n> lines and START_PRINT INITIAL_TOOL.

    Header slot lists and filament totals are not consulted: the body decides.
    Fed the bounded readline(65536) chunks the submission scan already reads.
    """
    def __init__(self):
        self.tools, self.complete, self._continuing = set(), False, False

    def feed(self, raw):
        continuing, self._continuing = self._continuing, not raw.endswith(b"\n")
        if continuing or raw.startswith((b"G0 ", b"G1 ", b";", b"#")):
            return
        line = raw.decode("utf-8", errors="replace").split(";", 1)[0].split("#", 1)[0].strip()
        if self._continuing and len(raw) == 65536 and re.match(r"(?:T[0-9]|START_PRINT)", line, re.IGNORECASE):
            raise ValueError("A tool selection line is too long to inspect; check the print file")
        match = re.match(r"T([0-9]+)(?:\s|$)", line, re.IGNORECASE)
        if match:
            self.tools.add(int(match.group(1)))
        elif re.match(r"START_PRINT(?:\s|$)", line, re.IGNORECASE):
            initial = re.search(r"\bINITIAL_TOOL=([0-9]+)(?:\s|$)", line, re.IGNORECASE)
            if initial:
                self.tools.add(int(initial.group(1)))


def body_used_tools(chunks):
    scan = UsedTools()
    for chunk in chunks:
        scan.feed(chunk)
    return scan.tools


class PrintSubmission:
    def __init__(self, material):
        self.material = material

    def _pending_stop_binding(self, request=None):
        """The print start that is being prepared now, or None."""
        printer = self.material.printer
        now = printer.get_reactor().monotonic()
        sd = printer.lookup_object('virtual_sdcard')
        stats = printer.lookup_object('print_stats').get_status(now)
        submission = self.print_submission
        if (submission.get('state') != 'pending'
                or sd.is_active() or sd.is_cmd_from_sd()
                or stats.get('state') in ('printing', 'paused')):
            return None
        return (submission, getattr(self.material, '_command_generation', 0),
                getattr(sd, 'current_file', None), stats.get('filename'))

    @staticmethod
    def _stop_request(web_request):
        request_id = web_request.get_str('id', '')
        if not re.fullmatch(r'[A-Za-z0-9_-]{1,96}', request_id or ''):
            request_id = 'cancel_' + uuid.uuid4().hex
        return dict(id=request_id, session=web_request.get_str('session', ''),
                    file=web_request.get_str('file', ''), start=web_request.get_str('start', ''))

    def review_pending_stop(self, web_request):
        """Compatibility echo; cancel_pending_stop does not check the token."""
        request = self._stop_request(web_request)
        request['token'] = uuid.uuid4().hex
        web_request.send(dict(request=request))

    def cancel_pending_stop(self, web_request):
        """Stop the print start being prepared now, or the print if it began."""
        request = self._stop_request(web_request)
        binding = self._pending_stop_binding()
        if binding is not None:
            request['file'] = binding[0].get('file', request['file'])
            request['start'] = binding[0].get('id', request['start'])
            return web_request.send(self._retire_pending_start(request, binding))
        cancellation = self.material._cancellation()
        sd = self.material.printer.lookup_object('virtual_sdcard')
        if getattr(sd, 'current_file', None) is not None:
            return web_request.send(cancellation._begin_print_cancel(request['id'], cancellation._live_binding()))
        if cancellation._print_cancel.get('state') in ('pending', 'complete'):
            return web_request.send(copy.deepcopy(cancellation._print_cancel))
        return web_request.send(cancellation._idle_cleanup(request['id']))

    def cancel_current_pending_start(self):
        binding = self._pending_stop_binding()
        if binding is None:
            return None
        submission = binding[0]
        request = dict(id='cancel_' + uuid.uuid4().hex, session=self.material.session_id,
                       file=submission.get('file', ''), start=submission.get('id', ''))
        return self._retire_pending_start(request, binding)

    def _retire_pending_start(self, request, binding):
        # No SD execution, heating or movement has been dispatched in this
        # phase. The generation bump is the in-process signal the start
        # command and file scan check before opening the file.
        self.material._command_generation = binding[1] + 1
        self.print_submission.update(state='not_started', message='Print cancelled before it started.',
                                     error='Cancelled by user')
        self.material._pending_recovery_submission = None
        cancellation = self.material._cancellation()
        cancellation._print_cancel_live_binding = None
        cancellation._print_cancel = dict(version=3, id=request['id'], session=self.material.session_id,
            file=request['file'], state='complete', phase='complete', message='Print cancelled before it started',
            stages=[dict(name=name, state='complete') for name in cancellation._CANCEL_STAGES],
            stop_point=dict(phase='file_preparation', label='Reading/processing G-code',
                            state='start retired; no heating or movement dispatched'))
        return copy.deepcopy(cancellation._print_cancel)

    def _print_admission(self, gcmd, openace=False):
        try:
            self.material._require_no_recovery_attempt()
        except ValueError as error:
            raise gcmd.error(str(error))
        if self.material._identification_pending(self.material.printer.get_reactor().monotonic()):
            raise gcmd.error("Restart Klipper after head identification before printing")
        present = self.material.printer.lookup_object("openace", None) is not None
        if present != openace or (not openace and self.material.printer.lookup_object("AFC", None) is not None):
            raise gcmd.error("Print submission ownership changed")
        if not openace and any(self.material._material_operation_active(name)
                               for name in ("filament_operation", "toolhead_operation")):
            raise gcmd.error("Wait for the running filament or toolhead operation before starting a print")
        if openace and self.material.filament_operation.get('physical_owner') == 'wm' and self.material.filament_operation.get('state') in ('pending', 'running'):
            raise gcmd.error('Resolve the WM manual filament operation before starting a print')
        toolhead = getattr(self.material, 'toolhead_operation', {})
        if openace and toolhead.get('state') in ('pending', 'running'):
            raise gcmd.error('Resolve the toolhead operation before starting a print')
        extruder = getattr(self.material, '_extruder_service', None)
        if extruder is not None:
            extrusion_state = extruder.result.get('state')
            if extrusion_state in ('pending', 'running'):
                raise gcmd.error('Resolve the extrusion operation before starting a print')
        now = self.material.printer.get_reactor().monotonic()
        stats = self.material.printer.lookup_object("print_stats").get_status(now)
        sd = self.material.printer.lookup_object("virtual_sdcard")
        paused = self.material.printer.lookup_object("pause_resume").get_status(now)
        if (stats.get("state") not in ("standby", "complete", "cancelled", "error")
                or paused.get("is_paused") is not False
                or sd.is_active() or sd.is_cmd_from_sd()):
            raise gcmd.error("Another print or recovery context is active")
        if openace and stats.get("state") == "error":
            try:
                self.material._openace_idle_status(now)
            except ValueError as error:
                raise gcmd.error(str(error))
        return sd


    def _print_plan(self, gcmd, request):
        if isinstance(request, dict) and request.get("owner") == "openace":
            return self.material._openace_print_plan(gcmd, request)
        # Validation is complete before any settings, file reset or motion.
        sd = self._print_admission(gcmd)
        # session, profile_revision, expected_mapping and sequence from older
        # screens are accepted and not compared: the chosen mapping is applied
        # over the current one with the current filament settings.
        if not isinstance(request, dict) or not {"id", "file", "mapping", "leveling"} <= set(request):
            raise ValueError("Invalid print request fields")
        self._check_print_ticket(request)
        if type(request["leveling"]) is not bool:
            raise ValueError("Invalid leveling option")
        profiles, revision = self.material._profiles()
        variables = self.material.printer.lookup_object("save_variables").get_status(
            self.material.printer.get_reactor().monotonic())["variables"]
        previous = [variables.get("box_modify_t%d" % i) for i in range(4)]
        previous = [v if type(v) is int and 0 <= v <= 3 else i for i, v in enumerate(previous)]
        chosen = request["mapping"]
        if not isinstance(chosen, dict) or not chosen or len(chosen) > 4:
            raise ValueError("Choose destinations for the sliced tools")
        mapping = list(previous)
        for tool, head in chosen.items():
            if tool not in ("0", "1", "2", "3") or type(head) is not int or not 0 <= head <= 3:
                raise ValueError("Invalid sliced tool or physical head")
            heater = "extruder" if head == 0 else "extruder%d" % head
            if self.material.printer.lookup_object(heater, None) is None:
                raise ValueError("Selected physical head is not installed")
            mapping[int(tool)] = head
        self._require_print_materials(request, profiles)
        full, identity = self._print_file(sd, request["file"], current=True)
        return mapping, full, identity


    def _check_print_ticket(self, request):
        """The request id only names the result; it is not a ticket."""
        ticket = request.get("id")
        if not isinstance(ticket, str) or not re.fullmatch(r"[a-zA-Z0-9_-]{1,64}", ticket):
            raise ValueError("Invalid print request ID")

    def _remember_print_ticket(self, request):
        return isinstance(request, dict) and isinstance(request.get("id"), str)


    def _require_print_materials(self, request, profiles=None):
        confirmation = request.get("material_confirmation", False)
        if type(confirmation) is not bool:
            raise ValueError("Invalid material confirmation")
        sliced = request.get("sliced_materials", {})
        if (not isinstance(sliced, dict) or set(sliced) - set(request["mapping"])
                or any(not isinstance(v, str) or len(v) > 128
                       or any(ord(c) < 32 for c in v) for v in sliced.values())):
            raise ValueError("Invalid sliced material review")
        if profiles is None:
            profiles = self.material._profiles()[0]
        now = self.material.printer.get_reactor().monotonic()
        sensed = self.material._sensor_filament_status(now)
        loaded = self.material._loaded_filament_status(now)
        for tool, head in request["mapping"].items():
            key = "h%d" % head
            # The live head sensor decides; a slicer/profile material name
            # mismatch or a missing saved "loaded" record is not a refusal.
            if sensed.get(key, {}).get("state") != "loaded":
                raise ValueError("Head %d has no filament at its sensor. Load Head %d, then start the print."
                                 % (head + 1, head + 1))


    def _require_loaded_print_heads(self, heads):
        # Configured identity and an inlet switch alone do not prove loading.
        loaded = self.material._loaded_filament_status(self.material.printer.get_reactor().monotonic())
        for head in heads:
            if loaded.get("h%d" % head, {}).get("state") != "loaded":
                raise ValueError("Load filament in Head %d before printing" % (head + 1))


    def _print_file_identity(self, sd, identity, current=False):
        if not isinstance(identity, dict) or set(identity) != {"path", "size", "modified"}:
            raise ValueError("Invalid file identity")
        path = identity["path"]
        if (not isinstance(path, str) or not path or len(path) > 1024
                or path.startswith("/") or any(p in ("", ".", "..") for p in path.split("/"))
                or any(ord(c) < 32 or ord(c) == 127 or c in '\\"' for c in path)):
            raise ValueError("Unsupported print filename")
        size, modified = identity["size"], identity["modified"]
        if (type(size) is not int or size <= 0
                or type(modified) not in (int, float) or not math.isfinite(modified)):
            raise ValueError("Invalid file size or modification time")
        root = os.path.realpath(sd.sdcard_dirname)
        full = os.path.realpath(os.path.join(root, path))
        if os.path.commonpath([root, full]) != root:
            raise ValueError("Print file is outside the G-code directory")
        info = os.stat(full)
        if not stat.S_ISREG(info.st_mode):
            raise ValueError("The print file is not available.")
        # Print start (current=True) uses the file as it is now. Power-loss
        # recovery continues only the exact file its checkpoint was saved for.
        if not current and (info.st_size != size or info.st_mtime != modified):
            raise ValueError("Print file changed since it was saved; start it again.")
        return full, (info.st_dev, info.st_ino, info.st_size, info.st_mtime_ns)


    def _print_file(self, sd, identity, current=False):
        full, file_identity = self._print_file_identity(sd, identity, current)
        path = identity["path"]
        # The stock loader enumerates files and can case-fold names. Require the
        # exact selected entry so it cannot silently choose a different file.
        if path not in {name for name, unused_size in sd.get_file_list(True)}:
            raise ValueError("Print file is not available to the SD loader")
        return full, file_identity


    def _scan_used_tools(self, full, identity):
        """Read the body for its tools when the recovery staging did not."""
        try:
            from .wmp_plr_jobs import _ScanCooperator
        except ImportError:
            from wmp_plr_jobs import _ScanCooperator
        used = UsedTools()
        cooperate = _ScanCooperator(self.material.printer.get_reactor(), source='submission-tools')
        with open(full, "rb") as stream:
            if self._file_identity_of(stream) != identity:
                raise ValueError("Print file changed before its tools were read")
            for chunk in iter(lambda: stream.readline(65536), b""):
                used.feed(chunk)
                cooperate.advance(len(chunk))
            if self._file_identity_of(stream) != identity:
                raise ValueError("Print file changed while its tools were read")
        cooperate.finish()
        used.complete = True
        return used

    @staticmethod
    def _file_identity_of(stream):
        info = os.fstat(stream.fileno())
        return (info.st_dev, info.st_ino, info.st_size, info.st_mtime_ns)

    def cmd_DISPATCH_SD_PRINT(self, gcmd):
        # The vendor extended-command parser strips #, ; and * even inside
        # quotes. Decode only at this boundary and retain the SD backend's own
        # work-timer, selected-file, storage and start validation.
        try:
            path = bytes.fromhex(gcmd.get("FILENAME_HEX")).decode("utf-8")
            if (gcmd.get("SESSION") != self.material.session_id
                    or int(gcmd.get("GENERATION")) != getattr(self.material, "_command_generation", 0)
                    or self.print_submission.get("state") != "pending"
                    or self.print_submission.get("file") != path):
                raise ValueError("Print dispatch was retired or its selection changed")
            sd = self._print_admission(gcmd)
        except (UnicodeError, ValueError) as error:
            raise gcmd.error(str(error))
        command = self.material.printer.lookup_object("gcode").create_gcode_command(
            "SDCARD_PRINT_FILE", "", {"FILENAME": path})
        sd.cmd_SDCARD_PRINT_FILE(command)


    def cmd_START_PRINT(self, gcmd):
        request = None
        try:
            encoded = gcmd.get("REQUEST")
            if len(encoded) > 8192 or not re.fullmatch(r"[0-9a-fA-F]+", encoded):
                raise ValueError("Invalid encoded print request")
            request = json.loads(bytes.fromhex(encoded).decode("utf-8"))
            mapping, full, identity = self._print_plan(gcmd, request)
            admitted_recipes = (self.material._profile_recipes({"h%d" % head for head in request["mapping"].values()})
                                if mapping is not None else None)
        except Exception as error:
            # A refusal receipt proves that no preparation or SD command was
            # attempted. Never replace an already-attempted ticket's outcome.
            if (isinstance(request, dict) and isinstance(request.get("file"), dict)
                    and isinstance(request["file"].get("path"), str)
                    and self._remember_print_ticket(request)):
                self.print_submission = {"id": request["id"], "session": self.material.session_id,
                                         "file": request["file"]["path"], "state": "refused"}
            raise gcmd.error(str(error))
        if mapping is not None:
            try:
                self.material._begin_explicit_physical_action("print start")
            except ValueError as error:
                raise gcmd.error(str(error)) from error
        ticket = request["id"]
        self._remember_print_ticket(request)
        self.print_submission = {"id": ticket, "session": self.material.session_id,
                                 "file": request["file"]["path"], "state": "pending"}
        if mapping is not None:
            self.material._print_preparation().begin_submission(self.print_submission, identity[2])
        gcode = self.material.printer.lookup_object("gcode")
        sd_dispatch_attempted = False
        generation = getattr(self.material, "_command_generation", 0)
        previous_mapping = None
        try:
            self.material._pending_recovery_submission = None
            # Invalidate historical material evidence before the first admitted
            # new-job side effect, including a startup that subsequently fails.
            self.material._print_recovery_error = ""
            if mapping is not None:
                variables = self.material.printer.lookup_object("save_variables").get_status(
                    self.material.printer.get_reactor().monotonic())["variables"]
                previous_mapping = {}
                for tool in range(4):
                    primary = variables.get("box_modify_t%d" % tool)
                    if type(primary) is not int:
                        continue
                    backup = variables.get("box_modify_t%d_backup" % tool)
                    previous_mapping["box_modify_t%d" % tool] = primary
                    previous_mapping["box_modify_t%d_backup" % tool] = backup if type(backup) is int else primary
            for tool, head in enumerate(mapping or []):
                gcode.run_script_from_command("SAVE_VARIABLE VARIABLE=box_modify_t%d VALUE=%d" % (tool, head))
                gcode.run_script_from_command("SAVE_VARIABLE VARIABLE=box_modify_t%d_backup VALUE=%d" % (tool, head))
            used = UsedTools() if mapping is not None else None
            self.material._submission_tool_scan = used
            if not getattr(self.material, "_print_recovery_error", ""):
                try:
                    self.material._stage_recovery_job(gcmd, request, full, identity, mapping, admitted_recipes)
                except (OSError, ValueError) as error:
                    if mapping is None:
                        raise
                    self.material._disable_print_recovery("Job evidence unavailable: " + str(error))
                    gcmd.respond_info("Print will continue without recovery: " + str(error))
            self.material._submission_tool_scan = None
            if used is not None:
                if not used.complete:
                    used = self._scan_used_tools(full, identity)
                unmapped = sorted(tool for tool in used.tools if str(tool) not in request["mapping"])
                if unmapped:
                    # Never print a used slicer tool on a head nobody chose.
                    for name, value in sorted(previous_mapping.items()):
                        gcode.run_script_from_command("SAVE_VARIABLE VARIABLE=%s VALUE=%d" % (name, value))
                    raise gcmd.error("T%d in this file has no head assigned; choose one and start again."
                                     % unmapped[0])
            gcode.run_script_from_command("G30" if request["leveling"] else "G31")
            if mapping is None:
                # Something may have started while preparing; check live state again.
                self.material._openace_print_plan(gcmd, request, recheck=True)
                script = 'SDCARD_PRINT_FILE FILENAME="%s" OPENACE_MAP="%s"' % (
                    request["file"]["path"], json.dumps(request["pairs"], separators=(",", ":")))
            else:
                sd = self._print_admission(gcmd)
                self._require_print_materials(request)
                script = 'SDCARD_PRINT_FILE FILENAME="%s"' % request["file"]["path"]
                if any(char in request["file"]["path"] for char in "#;*"):
                    script = "_WMP_DISPATCH_SD_PRINT FILENAME_HEX=%s SESSION=%s GENERATION=%d" % (
                        request["file"]["path"].encode("utf-8").hex(), self.material.session_id,
                        getattr(self.material, "_command_generation", 0))
            if generation != getattr(self.material, "_command_generation", 0):
                raise gcmd.error("Print request retired during preparation; not started")
            sd_dispatch_attempted = True
            gcode.run_script_from_command(script)
            if mapping is not None:
                self.material._print_preparation().bind_dispatched_submission(self.print_submission)
        except Exception as error:
            # Preparation can partially change mapping/leveling settings, but
            # cannot start SD execution. Once dispatch is attempted its outcome
            # is uncertain even if the command raises. Never retry this ticket.
            self.material._pending_recovery_submission = None
            self.print_submission["state"] = (
                "unknown" if sd_dispatch_attempted else "not_started")
            if sd_dispatch_attempted:
                self.print_submission["error"] = str(error)[:240]
            elif self.print_submission.get("error") != "Cancelled by user":
                self.print_submission["message"] = "Print was not started: " + str(error)[:200]
                self.print_submission["error"] = str(error)[:240]
            raise
        self.print_submission["state"] = "submitted"
        publication = self.material.printer.lookup_object("wmp_screen", None)
        if publication is not None:
            sd = self.material.printer.lookup_object("virtual_sdcard", None)
            stats = self.material.printer.lookup_object("print_stats", None)
            if stats is not None:
                now = self.material.printer.get_reactor().monotonic()
                filename = self.print_submission["file"]
                observed = stats.get_status(now).get("filename")
                stream = getattr(sd, "current_file", None)
                if observed == filename and stream is not None:
                    publication.bind_completed_file(filename, stream, ticket)
                    logging.info("WM+ bound screen submission %s to %s at dispatch", ticket, filename)
                else:
                    # Adopted later by wmp_screen when the job is observed.
                    logging.info("WM+ screen submission %s not bound at dispatch: "
                                 "print_stats file=%r stream=%s", ticket, observed, stream is not None)
        gcmd.respond_info("Print submitted: " + ticket)


