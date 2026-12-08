# SPDX-License-Identifier: GPL-3.0-or-later
"""Power Loss Recovery saved records and checkpoint file validation."""
import json
import math
import os
import re
import stat

try:
    from . import wmp_recovery_retirement
    from .wmp_persistence import atomic_write
    from .wmp_plr_records import validate_recovery_mesh, validate_recovery_motion_state
    from .wmp_plr_jobs import validate_openace_recovery_map
except ImportError:
    import wmp_recovery_retirement
    from wmp_persistence import atomic_write
    from wmp_plr_records import validate_recovery_mesh, validate_recovery_motion_state
    from wmp_plr_jobs import validate_openace_recovery_map

class RecoveryStorage:
    def __init__(self, material):
        self.material = material
        self._saved_print_offer = None

    def saved_print_offer(self):
        """Read the boot-time offer once. Continue validates the file on demand."""
        if self._saved_print_offer is None:
            path = self._recovery_runtime_path("wmp_recovery_checkpoint.json", for_write=True)
            try:
                record = json.loads(self._recovery_read_bytes(path, 65536))
                filename = record["file"]["path"]
                if (type(record.get("version")) is not int or record["version"] != 1
                        or not isinstance(filename, str) or not 0 < len(filename) < 4096):
                    raise ValueError("Unsupported saved print")
                self._saved_print_offer = {"file": filename, "continue": True}
            except FileNotFoundError:
                self._saved_print_offer = {}
            except (OSError, ValueError, KeyError, TypeError):
                self._saved_print_offer = {"continue": False}
        return self._saved_print_offer

    def _recovery_active_file(self, sd, identity):
        # The loader already selected this open stream. Validate its actual
        # descriptor instead of enumerating the entire G-code directory again.
        full, file_identity = self.material._print_file_identity(sd, identity)
        stream = getattr(sd, "current_file", None)
        if stream is None or stream.closed or os.path.realpath(stream.name) != full:
            raise ValueError("Checkpoint active file changed")
        info = os.fstat(stream.fileno())
        if (info.st_dev, info.st_ino, info.st_size, info.st_mtime_ns) != file_identity:
            raise ValueError("Checkpoint active file was replaced")
        return full, file_identity


    @staticmethod
    def _recovery_read_bytes(path, limit):
        # Do not follow a final symlink or block on a FIFO. Detect replacement
        # during the read as well as in-place edits before returning evidence.
        fd = os.open(path, os.O_RDONLY | os.O_NOFOLLOW | os.O_NONBLOCK)
        with os.fdopen(fd, "rb") as stream:
            before = os.fstat(stream.fileno())
            if not stat.S_ISREG(before.st_mode) or not 0 < before.st_size <= limit:
                raise ValueError("Invalid recovery evidence file")
            payload = stream.read(limit + 1)
            def identity(info):
                return (info.st_dev, info.st_ino, info.st_size, info.st_mtime_ns, info.st_ctime_ns)
            if (len(payload) != before.st_size
                    or identity(os.fstat(stream.fileno())) != identity(before)
                    or identity(os.stat(path, follow_symlinks=False)) != identity(before)):
                raise ValueError("Recovery evidence changed while reading")
        return payload


    @staticmethod
    def _recovery_offsets(offsets):
        # SAVE_VARIABLE uses literal_eval and preserves native tuple offsets.
        # JSON converts those tuples to arrays. Compare the same coordinates,
        # without rewriting either durable record or relaxing numeric checks.
        if (not isinstance(offsets, (list, tuple)) or len(offsets) != 4
                or any(not isinstance(row, (list, tuple)) or len(row) != 3
                       or any(type(v) not in (int, float) or not math.isfinite(v)
                              for v in row) for row in offsets)):
            raise ValueError("Invalid recovery calibration offsets")
        return [list(row) for row in offsets]


    def _recovery_runtime_path(self, filename, for_write=False):
        legacy = os.path.join(os.path.dirname(self.material.profile_path), filename)
        runtime = os.path.join(getattr(self.material, "recovery_checkpoint_dir",
                                      os.path.dirname(self.material.profile_path)), filename)
        # Runtime evidence is not configuration. Keep old interrupted records
        # readable without rewriting their bytes or retirement file identities.
        # An existing malformed/symlink runtime entry must not expose older data.
        return runtime if for_write else wmp_recovery_retirement.runtime_evidence_path(legacy, runtime)


    def _retire_power_loss_checkpoint(self):
        """Remove the single offer and persist the directory entry change."""
        path = self._recovery_runtime_path("wmp_recovery_checkpoint.json", for_write=True)
        try:
            os.unlink(path)
        except FileNotFoundError:
            self._saved_print_offer = {}
            return False
        self._saved_print_offer = {}
        parent = os.open(os.path.dirname(path), os.O_RDONLY | os.O_DIRECTORY)
        try:
            os.fsync(parent)
        finally:
            os.close(parent)
        return True


    def _read_power_loss_checkpoint(self):
        """Read the current checkpoint and verify its file and resume boundary."""
        path = self._recovery_runtime_path("wmp_recovery_checkpoint.json", for_write=True)
        record = json.loads(self._recovery_read_bytes(path, 65536))
        if (not isinstance(record, dict) or type(record.get("version")) is not int
                or record["version"] != 1 or set(record) != {
                    "version", "file", "file_position", "state", "route",
                    "mesh", "probe_head", "clearance_z"}):
            raise ValueError("The saved print record is unreadable")
        state = record["state"]
        clearance = record["clearance_z"]
        if (not isinstance(state, dict) or state.get("head") not in ("h0", "h1", "h2", "h3")
                or type(record["probe_head"]) is not int or record["probe_head"] not in range(4)
                or type(clearance) not in (int, float) or not math.isfinite(clearance) or clearance < 0):
            raise ValueError("The saved print record has an invalid head or clearance height")
        try:
            validate_recovery_motion_state(state)
        except KeyError as error:
            raise ValueError("The saved print record is missing its motion state") from error
        self.material._validate_recovery_accounting(state)
        validate_recovery_mesh(record["mesh"])
        route = record["route"]
        if not isinstance(route, dict):
            raise ValueError("The saved print record has invalid tool routing")
        if route.get("owner") == "standalone":
            mapping = route.get("mapping")
            if (set(route) != {"owner", "mapping"} or not isinstance(mapping, list)
                    or len(mapping) != 4 or any(type(head) is not int or head not in range(4) for head in mapping)):
                raise ValueError("The saved print record has an invalid head mapping")
        elif route.get("owner") == "openace":
            tool, tool_map = route.get("tool"), route.get("map")
            if (set(route) != {"owner", "tool", "map"} or type(tool) is not int or not 0 <= tool < 256
                    or not isinstance(tool_map, dict) or set(tool_map) != {"source", "pairs"}):
                raise ValueError("The saved print record has invalid openACE routing")
            validate_openace_recovery_map(tool_map["source"], tool_map["pairs"])
        else:
            raise ValueError("The saved print record has an unknown owner")
        sd = self.material.printer.lookup_object("virtual_sdcard")
        full, identity = self.material._print_file(sd, record["file"])
        position = record["file_position"]
        if type(position) is not int or not 0 < position < identity[2]:
            raise ValueError("The saved print position is outside the print file")
        fd = os.open(full, os.O_RDONLY | os.O_NOFOLLOW | os.O_NONBLOCK)
        with os.fdopen(fd, "rb") as stream:
            info = os.fstat(stream.fileno())
            if (info.st_dev, info.st_ino, info.st_size, info.st_mtime_ns) != identity:
                raise ValueError("The print file changed after the print was saved. Start the print again.")
            stream.seek(position - 1)
            if stream.read(1) != b"\n":
                raise ValueError("The saved print position is not at the start of a line")
        if self.material._print_file_identity(sd, record["file"]) != (full, identity):
            raise ValueError("The print file changed after the print was saved. Start the print again.")
        return record


    @staticmethod
    def _write_recovery_json(path, record):
        payload = json.dumps(record, sort_keys=True, allow_nan=False).encode("utf-8")
        if len(payload) > 65536:
            raise ValueError("Recovery job record is too large")
        atomic_write(path, payload, ".wmp-recovery-job-")


