# SPDX-License-Identifier: GPL-3.0-or-later
"""Scoped print-mesh persistence and configuration save/restart routing."""
import configparser
import io
import logging
import math
import os
import re
import stat

try:
    from .wmp_persistence import atomic_write
except ImportError:
    from wmp_persistence import atomic_write

MESH_FILE = "wmp-plr-mesh-v1.cfg"
MESH_HEADER = "# WM+ transient power-loss recovery mesh v1\n"


def check_probe_offset(config, parser, error=ValueError):
    """Validate the probe offset in the actual autosave candidate."""
    if parser.has_option("probe", "z_offset"):
        raw = parser.get("probe", "z_offset", raw=True)
    else:
        raw = getattr(config, "status_settings", {}).get("probe", {}).get("z_offset")
        if raw is None:
            return
    try:
        value = float(raw)
    except (ValueError, TypeError):
        value = math.nan
    if not math.isfinite(value) or value > 0:
        raise error("Cannot save [probe] z_offset = %s. This printer requires a finite "
                    "offset of zero or less. Redo the paper calibration before saving." % raw)


class ConfigurationSave:
    def __init__(self, material):
        self.material = material

    def _config_save_routes_ready(self):
        """Admit persistent writes before the vendor writer, not its restart.

        Both touchscreen and remote G-code enter these handlers. Keep the
        original writer and other-owner policy; no pending setting is changed
        or discarded when standalone admission refuses.
        """
        if getattr(self, "_config_save_handlers", None) is not None:
            return
        gcode = self.material.printer.lookup_object("gcode")
        originals = {}
        for name in ("SAVE_CONFIG", "SAVE_CONFIG_NO_RESTART"):
            original = gcode.register_command(name, None)
            if original is not None:
                originals[name] = original
        if "SAVE_CONFIG" not in originals:
            for name, original in originals.items():
                gcode.register_command(name, original)
            raise self.material.printer.config_error("Managed configuration requires SAVE_CONFIG")
        def wrap(name, original):
            def save(gcmd):
                config = self.material.printer.lookup_object("configfile")
                check_probe_offset(config, config.autosave.fileconfig, gcmd.error)
                if (self.material.printer.lookup_object("openace", None) is None
                        and self.material.printer.lookup_object("AFC", None) is None):
                    if self.material.printer.is_shutdown():
                        raise gcmd.error("Configuration save stopped: printer is shutdown")
                    if getattr(self.material.printer, "quick_stop_flag", False):
                        raise gcmd.error("Configuration save stopped: printer.quick_stop_flag is set")
                    # An explicit no-restart command expresses whole-set save
                    # intent. It is not a restart. START_PRINT uses the scoped
                    # mesh command below instead of this general writer.
                    if name == "SAVE_CONFIG":
                        self._restart_requested(None)
                return original(gcmd)
            return save
        for name, original in originals.items():
            gcode.register_command(name, wrap(name, original))
        self._config_save_handlers = originals


    def cmd_SAVE_PRINT_MESH(self, gcmd):
        """Optional print recovery persistence; never save unrelated edits."""
        get = getattr(gcmd, "get", None)
        if get is not None and get("NONE", "0") == "1":
            # START_PRINT found no saved mesh and no print area: nothing to keep.
            self.material._print_mesh_persisted = False
            self.material._print_recovery_error = "This print has no bed mesh"
            return
        pending_job = getattr(self.material, "_pending_recovery_submission", None) or {}
        ace_recovery = pending_job.get("record", {}).get("owner") == "openace"
        if ((self.material.printer.lookup_object("openace", None) is not None and not ace_recovery)
                or self.material.printer.lookup_object("AFC", None) is not None):
            config = self.material.printer.lookup_object("configfile")
            check_probe_offset(config, config.autosave.fileconfig, gcmd.error)
            return self._config_save_handlers["SAVE_CONFIG_NO_RESTART"](gcmd)
        self.material._print_mesh_persisted = False
        try:
            now = self.material.printer.get_reactor().monotonic()
            config = self.material.printer.lookup_object("configfile")
            mesh = self.material.printer.lookup_object("bed_mesh").get_status(now)
            reason = self._mesh_pending_reason(mesh, config.status_save_pending)
            if reason:
                raise ValueError(reason)
            pending = config.status_save_pending
            self._publish_print_mesh(config)
            # Vendor config.set replaces the pending dictionary on every edit.
            # Retire only the mesh-only snapshot we just durably published.
            if config.status_save_pending is pending:
                config.status_save_pending = {}
                config.save_config_pending = False
            self.material._print_mesh_persisted = True
        except (OSError, ValueError, AttributeError, KeyError, TypeError, configparser.Error,
                self.material.printer.command_error) as error:
            self.material._print_recovery_error = "Print mesh was not persisted: " + str(error)[:384]
            gcmd.respond_info(self.material._print_recovery_error +
                              ". Printing continues, but this print will not be saved for continuing later.")


    def _publish_print_mesh(self, config):
        """Publish only the named profile. The caller owns the G-code mutex."""
        check_probe_offset(config, config.autosave.fileconfig)
        path = self.material.printer.get_start_args()["config_file"]
        directory = os.path.dirname(os.path.abspath(path))
        destination = os.path.join(directory, MESH_FILE)
        regular, _ = config._find_autosave_data(config._read_config_file(path))
        section = "bed_mesh wmp_print"
        mesh = configparser.RawConfigParser()
        mesh.add_section(section)
        for key, value in config.autosave.fileconfig.items(section, raw=True):
            mesh.set(section, key, value)
        stream = io.StringIO()
        stream.write(MESH_HEADER)
        mesh.write(stream)
        # ConfigParser normalizes indentation when reading the vendor's
        # multiline points. Compare the same on-disk representation.
        expected = configparser.RawConfigParser()
        expected.read_string(stream.getvalue())
        self._check_mesh_owner(destination)
        atomic_write(destination, stream.getvalue(), ".wmp-print-mesh-")
        loaded = config._build_config_wrapper(regular, path).fileconfig
        if (not loaded.has_section(section)
                or dict(loaded.items(section, raw=True)) != dict(expected.items(section, raw=True))):
            raise ValueError("Recovery mesh include missing or overridden; update the WM+ config")
        # BED_MESH_PROFILE SAVE stages the profile in the vendor autosave parser.
        # Avoid copying it back into printer.cfg on a later calibration save.
        config.autosave.fileconfig.remove_section(section)
        self._prune_mesh_backups(directory, path)

    @staticmethod
    def _check_mesh_owner(path):
        try:
            if not stat.S_ISREG(os.lstat(path).st_mode):
                raise ValueError("Recovery mesh path must be a regular file")
            with open(path, "rb") as stream:
                if stream.readline(128) != MESH_HEADER.encode():
                    raise ValueError("Recovery mesh path contains an unmanaged file")
        except FileNotFoundError:
            return False
        return True

    def clear_print_mesh(self):
        path = os.path.join(os.path.dirname(self.material.printer.get_start_args()["config_file"]), MESH_FILE)
        if self._check_mesh_owner(path):
            os.unlink(path)
            fd = os.open(os.path.dirname(path), os.O_RDONLY | os.O_DIRECTORY)
            try:
                os.fsync(fd)
            finally:
                os.close(fd)

    @staticmethod
    def _prune_mesh_backups(directory, active):
        try:
            with os.scandir(directory) as entries:
                for entry in entries:
                    if (re.fullmatch(r"printer-mesh-[a-z0-9_]{8}\.cfg", entry.name)
                            and entry.is_file(follow_symlinks=False)
                            and not os.path.samefile(entry.path, active)):
                        try:
                            # Old releases copied the whole main config. Preserve
                            # similarly named custom snippets and empty files.
                            with open(entry.path, "rb") as snapshot:
                                prefix = snapshot.read(65536)
                            if re.search(rb"(?m)^\[(?:printer|include [^]\r\n]+)\][ \t]*(?:[#;].*)?\r?$", prefix):
                                os.unlink(entry.path)
                        except OSError:
                            logging.warning("Could not prune %s", entry.path, exc_info=True)
        except OSError:
            logging.warning("Could not scan mesh backups in %s", directory, exc_info=True)


    def _mesh_pending_reason(self, mesh, items):
        if mesh.get("profile_name") != "wmp_print":
            return "active mesh is %r; expected 'wmp_print'" % mesh.get("profile_name")
        if set(items) != {"bed_mesh wmp_print"}:
            sections = ", ".join(sorted(str(key) for key in items))[:256]
            return "pending config sections are [%s]; expected only [bed_mesh wmp_print]" % sections
        if not isinstance(items["bed_mesh wmp_print"], dict):
            return "pending [bed_mesh wmp_print] settings are not a dictionary"
        if not items["bed_mesh wmp_print"]:
            return "pending [bed_mesh wmp_print] settings are empty"
        return ""


    def _stock_startup_file(self, allow_openace=False):
        """Read-only binding for a stock SD START_PRINT, never a remote save."""
        now = self.material.printer.get_reactor().monotonic()
        sd = self.material.printer.lookup_object("virtual_sdcard")
        stream = getattr(sd, "current_file", None)
        prefix = "Stock startup mesh save requires the active SD startup: "
        if not allow_openace and self.material.printer.lookup_object("openace", None) is not None:
            raise ValueError(prefix + "openACE owns the printer")
        if self.material.printer.lookup_object("AFC", None) is not None:
            raise ValueError(prefix + "AFC owns the printer")
        if sd.is_active() is not True:
            raise ValueError(prefix + "virtual_sdcard.is_active is not True")
        if sd.is_cmd_from_sd() is not True:
            raise ValueError(prefix + "command is not executing from virtual SD")
        state = self.material.printer.lookup_object("print_stats").get_status(now).get("state")
        if state != "printing":
            raise ValueError(prefix + "print_stats.state=%r; expected 'printing'" % state)
        paused = self.material.printer.lookup_object("pause_resume").get_status(now).get("is_paused")
        if paused is not False:
            raise ValueError(prefix + "pause_resume.is_paused=%r; expected False" % paused)
        ready = self.material.printer.lookup_object("gcode_macro START_PRINT").get_status(now).get("print_body_ready")
        if ready is not False:
            raise ValueError(prefix + "START_PRINT.print_body_ready=%r; expected False" % ready)
        if stream is None:
            raise ValueError(prefix + "no open SD file")
        if stream.closed:
            raise ValueError(prefix + "SD file is closed")
        path = os.path.realpath(stream.name)
        positions = tuple(getattr(sd, name, None) for name in ("file_position", "next_file_position"))
        if any(type(value) is not int or value < 0 for value in positions):
            raise ValueError("Stock startup SD command position unavailable: file_position=%r, next_file_position=%r" % positions)
        identity = lambda info: (info.st_dev, info.st_ino, info.st_size, info.st_mtime_ns)
        opened, current = identity(os.fstat(stream.fileno())), identity(os.stat(path))
        if opened != current:
            changed = [name for name, before, after in zip(
                ("device", "inode", "size", "mtime_ns"), opened, current) if before != after]
            raise ValueError("Stock startup file changed: " + ", ".join(changed))
        return {"session": self.material.session_id, "stream": stream, "path": path,
                "identity": opened, "positions": positions,
                "generation": getattr(self.material, "_command_generation", 0)}


    def _restart_requested(self, print_time, probe_editor=None):
        """Reject a Ready-state restart before the vendor drain/exit sequence.

        The vendor dispatch calls this under its command mutex. System-service
        restarts bypass it; not-ready recovery keeps the vendor's explicit
        restart route. No journal is cleared and no operation is replayed here.
        """
        if self.material.printer.lookup_object("openace", None) is not None:
            operation = self.material.filament_operation
            if (operation.get("physical_owner") == "wm"
                    and operation.get("state") in ("pending", "running")):
                raise self.material.printer.command_error("Stop the WM manual filament procedure before restarting")
            # An interrupted WM procedure remains in its journal. In particular,
            # parser-recovery may need a new session; restarting does not clear
            # that hold or supply filament completion evidence.
            return
        if self.material.printer.lookup_object("AFC", None) is not None:
            return
        try:
            now = self.material.printer.get_reactor().monotonic()
            stats = self.material.printer.lookup_object("print_stats").get_status(now)
            pause = self.material.printer.lookup_object("pause_resume").get_status(now)
            sd = self.material.printer.lookup_object("virtual_sdcard")
            current_file = getattr(sd, "current_file", None)
            if stats.get("state") not in ("standby", "complete", "cancelled", "error"):
                raise ValueError("Finish or cancel the print before restarting: print_stats.state=%r" % stats.get("state"))
            if pause.get("is_paused") is not False:
                raise ValueError("Finish or cancel the print before restarting: pause_resume.is_paused=%r" % pause.get("is_paused"))
            if sd.is_active() is not False:
                raise ValueError("Finish or cancel the print before restarting: virtual SD worker is active")
            if sd.is_cmd_from_sd() is not False:
                raise ValueError("Finish or cancel the print before restarting: command is executing from virtual SD")
            if self.material._print_cancel_active():
                raise ValueError("Resolve the managed cancellation result before restarting")
            if self.material._recovery_attempt_active():
                raise ValueError("Resolve the managed recovery result before restarting")
            if self.material._filament_service_unresolved():
                raise ValueError('Resolve the Load/Unload result before restarting')
            for name in ("filament_operation", "toolhead_operation"):
                state = getattr(self.material, name, {}).get("state")
                if self.material._material_operation_active(name):
                    raise ValueError("Stop and resolve the filament/tool operation before restarting: %s.state=%s" % (name, state))
            if getattr(self.material, "_pending_recovery_submission", None):
                raise ValueError("Wait for the managed operation before restarting: print submission is pending")
            if (getattr(self.material, "_profile_import_busy", False)
                    and getattr(self.material, "profile_import", {}).get("action") == "save"):
                raise ValueError("Wait for the managed operation before restarting: profile import save is writing settings")
            recovery = self.material.printer.lookup_object("wmp_recovery", None)
            calibration_status = recovery.get_status(now) if recovery is not None else {}
            if recovery is not None and calibration_status.get("calibration_active") is not False:
                calibration = getattr(recovery, 'calibration', None)
                # SAVE_CONFIG was admitted before writing. Permit its own
                # synchronous restart only; other active stages remain held.
                editor_admission = (probe_editor is not None
                    and getattr(calibration, 'probe_editor', None) is probe_editor
                    and getattr(calibration, 'active', True) is False)
                # CalibrationCommands decides which of its saves it admitted,
                # including the one early save of a failed attempt. An object
                # without that predicate gets the ordinary-save rule.
                save_admitted = getattr(calibration, 'save_admitted', None)
                own_save = (save_admitted() is True if callable(save_admitted) else
                            getattr(calibration, 'active', False) is True
                            and getattr(calibration, '_saving', False) is True
                            and getattr(calibration, 'failure', None) == '')
                if not editor_admission and not own_save:
                    raise ValueError("Finish or stop calibration before restarting: calibration_active=%r, command_active=%r, saving=%r, failure=%r" % (
                        calibration_status.get("calibration_active"), getattr(calibration, 'active', None),
                        getattr(calibration, '_saving', None), str(getattr(calibration, 'failure', None))[:160]))
        except (AttributeError, KeyError, TypeError, ValueError) as error:
            # Keep the existing explicit emergency-stop/restart route reachable
            # when readiness cannot be established. This is guidance, not an
            # automatic shutdown or a new way around current-operation checks.
            raise self.material.printer.command_error(
                "Restart not admitted: " + str(error)
                + ". To deliberately stop the printer, send M112, then send "
                "FIRMWARE_RESTART separately. This interrupts any work and "
                "requires rehoming.")


