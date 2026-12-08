# SPDX-License-Identifier: GPL-3.0-or-later
"""Power Loss Recovery journals and deposition evidence.

Independent of Klipper objects: callers supply persistence and stage callbacks.
Loading evidence never dispatches printer operations.
"""
import copy
import math
import re


def validate_recovery_motion_state(value):
    """Validate parser coordinates, motion settings and output targets."""
    offsets = value.get("mesh_offsets")
    if (not isinstance(offsets, list) or len(offsets) != 3
            or any(type(v) not in (int, float) or not math.isfinite(v) for v in offsets)):
        raise ValueError("Invalid recovery mesh offsets")
    for key in ("gcode_position", "homing_origin", "parser_position", "machine_position"):
        vector = value[key]
        if (not isinstance(vector, list) or len(vector) != 4
                or any(type(v) not in (int, float) or not math.isfinite(v) for v in vector)):
            raise ValueError("Invalid execution coordinates or origin")
    for key in ("absolute_coordinates", "absolute_extrude"):
        if type(value[key]) is not bool:
            raise ValueError("Invalid execution coordinate mode")
    for key in ("speed", "speed_factor", "extrude_factor"):
        number = value[key]
        if type(number) not in (int, float) or not math.isfinite(number) or number <= 0:
            raise ValueError("Invalid execution timing or motion factor")
    targets, fans = value["heater_targets"], value["fans"]
    if (not isinstance(targets, dict) or "heater_bed" not in targets
            or set(targets) - {"extruder", "extruder1", "extruder2", "extruder3", "heater_bed"}
            or any(type(v) not in (int, float) or not math.isfinite(v) or v < 0 for v in targets.values())
            or not isinstance(fans, dict) or "fan" not in fans
            or set(fans) - {"fan", "fan_generic auxiliary_fan", "fan_generic air_fan"}
            or any(type(v) not in (int, float) or not math.isfinite(v) or not 0 <= v <= 1 for v in fans.values())):
        raise ValueError("Invalid execution heater/fan state")
    heater = "extruder" if value["head"] == "h0" else "extruder" + value["head"][1:]
    if heater not in targets:
        raise ValueError("Execution head has no captured heater target")


def validate_recovery_mesh(mesh):
    """Validate the saved raw point grid and native interpolation parameters."""
    if not isinstance(mesh, dict) or set(mesh) != {"points", "mesh_params"}:
        raise ValueError("Invalid saved bed mesh")
    params, points = mesh["mesh_params"], mesh["points"]
    if not isinstance(params, dict):
        raise ValueError("Invalid saved bed mesh parameters")
    columns, rows = params.get("x_count"), params.get("y_count")
    if (type(columns) is not int or columns < 2 or type(rows) is not int or rows < 2
            or not isinstance(points, list) or len(points) != rows
            or any(not isinstance(row, list) or len(row) != columns for row in points)
            or any(type(z) not in (int, float) or not math.isfinite(z) for row in points for z in row)):
        raise ValueError("Invalid saved bed mesh grid")
    for axis in ("x", "y"):
        low, high = params.get("min_" + axis), params.get("max_" + axis)
        pps = params.get("mesh_" + axis + "_pps")
        count = params[axis + "_count"]
        if (any(type(v) not in (int, float) or not math.isfinite(v) for v in (low, high))
                or low >= high or type(pps) is not int or pps < 0
                or (count - 1) * pps + count > 256):
            raise ValueError("Invalid saved bed mesh bounds or sampling")
    tension, algorithm = params.get("tension"), params.get("algo")
    interpolated = bool(params["mesh_x_pps"] or params["mesh_y_pps"])
    if (algorithm not in ("direct", "lagrange", "bicubic")
            or (algorithm == "direct") == interpolated
            or (algorithm == "lagrange" and max(rows, columns) > 6)
            or (algorithm == "bicubic" and min(rows, columns) < 4)
            or type(tension) not in (int, float) or not math.isfinite(tension) or not 0 <= tension <= 2):
        raise ValueError("Invalid saved bed mesh interpolation")


class PowerLossCheckpointWriter:
    """Publish settled resume state and reserve clearance independently."""

    def __init__(self, persist):
        self._persist = persist
        self.reset()

    def reset(self):
        self._record = None
        self._last_publish = None

    def adopt(self, checkpoint):
        """Carry the validated record's clearance into resumed motion."""
        self._height(checkpoint["clearance_z"])
        self._record = copy.deepcopy(checkpoint)
        self._last_publish = None

    @staticmethod
    def _height(value):
        if type(value) not in (int, float) or not math.isfinite(value) or value < 0:
            raise ValueError("The saved print clearance height is invalid")
        return float(value)

    def reserve_height(self, height):
        """Durably advance the clearance ceiling without advancing the cursor."""
        height = self._height(height)
        if self._record is None or height <= self._record["clearance_z"]:
            return False
        record = dict(self._record, clearance_z=height)
        self._persist(record)
        self._record = record
        return True

    def publish(self, completed, mesh, probe_head, clearance_z, now):
        if self._last_publish is not None and now - self._last_publish < 1.:
            return False
        if (completed.get("state") != "completed" or
                completed["completed_print_time"] < completed["scheduled_print_time"]):
            raise ValueError("Checkpoint motion has not settled")
        source_file = completed["file"]
        cursor = completed["file_position"]
        if type(cursor) is not int or not 0 < cursor < source_file["size"]:
            raise ValueError("The saved print position is invalid")
        file = {key: source_file[key] for key in ("path", "size", "modified")}
        if self._record is not None:
            if file != self._record["file"]:
                raise ValueError("Reset the checkpoint writer before starting another file")
            if cursor <= self._record["file_position"]:
                return False
            clearance_z = max(self._height(clearance_z), self._record["clearance_z"])
        state = {key: copy.deepcopy(completed[key]) for key in (
            "head", "gcode_position", "parser_position", "machine_position", "homing_origin",
            "absolute_coordinates", "absolute_extrude", "speed", "speed_factor", "extrude_factor",
            "heater_targets", "fans", "total_duration", "print_duration", "filament_used", "mesh_offsets")}
        route = ({"owner": "openace", "tool": completed["openace_tool"],
                  "map": copy.deepcopy(completed["openace_map"])}
                 if "openace_tool" in completed else
                 {"owner": "standalone", "mapping": list(completed["mapping"])})
        record = dict(version=1, file=file, file_position=cursor, state=state, route=route,
                      mesh=copy.deepcopy(mesh), probe_head=probe_head,
                      clearance_z=self._height(clearance_z))
        self._persist(record)
        self._record = record
        self._last_publish = now
        return True


def recovery_clearance(printed_max_z, bottom_z, required_gap, head_offset_span=0.):
    if (any(type(v) not in (int, float) or not math.isfinite(v)
            for v in (printed_max_z, bottom_z, required_gap, head_offset_span))
            or printed_max_z < 0 or required_gap <= 0 or head_offset_span < 0):
        raise ValueError("Invalid recovery clearance inputs")
    available = bottom_z - printed_max_z - head_offset_span
    if available < required_gap:
        raise ValueError("Printed envelope leaves insufficient bottom-Z clearance")
    return {"printed_max_z": printed_max_z, "bottom_z": bottom_z,
            "available_gap": available, "required_gap": required_gap,
            "head_offset_span": head_offset_span}


class RecoveryDepositionEnvelope:
    """Conservative queued-deposition ceiling, persisted before enqueue.

    The caller must install this below mesh transforms, begin on an admitted
    empty-bed job, and retain the same instance across tool changes and pauses.
    The backend installs this at the validated motion-queue boundary.
    """
    def __init__(self, persist, job_id, file_sha256, record=None):
        if (not isinstance(job_id, str) or not re.fullmatch(r"[A-Za-z0-9_-]{1,64}", job_id)
                or not isinstance(file_sha256, str) or not re.fullmatch(r"[0-9a-f]{64}", file_sha256)):
            raise ValueError("Invalid deposition-envelope job binding")
        self.persist, self.failed = persist, False
        if record is None:
            record = {"version": 1, "job_id": job_id, "file_sha256": file_sha256, "max_z": 0.}
            persist(copy.deepcopy(record))
        if (not isinstance(record, dict) or set(record) != {"version", "job_id", "file_sha256", "max_z"}
                or type(record["version"]) is not int or record["version"] != 1
                or record["job_id"] != job_id or record["file_sha256"] != file_sha256
                or type(record["max_z"]) not in (int, float) or not math.isfinite(record["max_z"])
                or record["max_z"] < 0):
            raise ValueError("Invalid or mismatched deposition envelope")
        self.record = copy.deepcopy(record)

    @classmethod
    def from_checkpoint(cls, persist, height):
        """Keep clearance in the checkpoint itself during the recovered print."""
        envelope = cls.__new__(cls)
        envelope.persist = persist
        envelope.failed = False
        envelope.record = {"max_z": PowerLossCheckpointWriter._height(height)}
        return envelope

    def observe(self, move):
        if self.failed:
            raise ValueError("Deposition envelope is unresolved")
        try:
            start, end = list(move.start_pos), list(move.end_pos)
            if (len(start) != 4 or len(end) != 4
                    or any(type(v) not in (int, float) or not math.isfinite(v) for v in start + end)
                    or type(move.is_kinematic_move) is not bool):
                raise ValueError("Invalid deposition move geometry")
            if move.is_kinematic_move and end[3] > start[3]:
                # Include both ends of every physical linear segment. Bed-mesh
                # subdivisions and arcs reach this layer as separate segments.
                ceiling = float(math.ceil(max(start[2], end[2], 0.)))
                if ceiling > self.record["max_z"]:
                    updated = dict(self.record, max_z=ceiling)
                    self.persist(copy.deepcopy(updated))
                    self.record = updated
        except Exception:
            # Evidence failure invalidates this observer, not motion.
            self.failed = True
            raise

    def enqueue(self, move, submit):
        self.observe(move)
        try:
            return submit(move)
        except Exception:
            self.failed = True
            raise

    def clearance(self, bottom_z, required_gap, head_offset_span=0.):
        if self.failed:
            raise ValueError("Invalid recovery clearance inputs")
        return recovery_clearance(self.record["max_z"], bottom_z, required_gap, head_offset_span)


class RecoveryAttempt:
    """Durable stage execution; caller must hold machine-command ownership.

    Dispatch completion is not physical completion. Each stage has a separate
    verifier, and an interrupted/dispatched stage is never automatically retried.
    """
    def __init__(self, persist):
        # The attempt lives in memory; persist only reports progress.
        self.persist = persist
        self.record = None
        self.busy = False

    @staticmethod
    def _validate_request(request):
        if (not isinstance(request, dict) or set(request) != {"id", "session", "file"}
                or any(not isinstance(request[k], str) or not re.fullmatch(r"[A-Za-z0-9_-]{1,64}", request[k])
                       for k in ("id", "session"))
                or not isinstance(request["file"], str) or not request["file"]):
            raise ValueError("Invalid recovery attempt request")

    def _save(self, **changes):
        # Keep the actual outcome in memory even if this write fails. The
        # current attempt stops; a fresh explicit request is assessed separately.
        self.record.update(changes)
        self.persist(copy.deepcopy(self.record))

    def run(self, request, stages, cancelled=lambda: False, owner=None, started=None):
        if self.busy:
            raise ValueError("Recovery attempt is running")
        self._validate_request(request)
        if self.record is not None and request["id"] == self.record["request"]["id"]:
            raise ValueError("Recovery request was already attempted")
        stages = tuple(stages)
        names = [stage[0] for stage in stages]
        if (not stages or len(set(names)) != len(names)
                or any(not isinstance(name, str) or not re.fullmatch(r"[a-z_]{1,48}", name) for name in names)
                or any(len(stage) != 3 or not callable(stage[1]) or not callable(stage[2]) for stage in stages)):
            raise ValueError("Invalid recovery stages")
        expected = copy.deepcopy(request)
        record = {"version": 1, "request": copy.deepcopy(expected), "state": "pending",
                  "stages": [{"name": name, "state": "pending"} for name in names], "error": ""}
        self.busy, self.record = True, record
        def retained():
            return self.record is record and record.get('request') == expected
        def owned():
            if not retained():
                return False
            try:
                return (owner is None or owner() is True) and retained()
            except Exception:
                return False
        def guard():
            if not owned():
                raise ValueError('Recovery attempt ownership changed')
        def save(**changes):
            guard()
            self._save(**changes)
            guard()
        try:
            if started is not None:
                started(record)
            save()
            for index, (name, dispatch, verify) in enumerate(stages):
                guard()
                stopping = cancelled()
                guard()
                if stopping:
                    save(state="stopped", error="Recovery stopped before " + name)
                    return copy.deepcopy(record)
                record["stages"][index]["state"] = "running"
                save(state="running")
                dispatch()
                guard()
                confirmed = verify()
                guard()
                if confirmed is not True:
                    raise ValueError("Recovery completion was not confirmed: " + name)
                record["stages"][index]["state"] = "complete"
                save()
            save(state="complete")
            return copy.deepcopy(record)
        except Exception as error:
            if owned():
                record.update(state="unknown", error=str(error))
                try:
                    self.persist(copy.deepcopy(record))
                except Exception:
                    # Retain the original error. Interrupted disk evidence is
                    # still pending/running and restores as unknown.
                    pass
            raise
        finally:
            # An old stack cannot clear a replacement attempt's busy flag.
            if retained():
                self.busy = False
