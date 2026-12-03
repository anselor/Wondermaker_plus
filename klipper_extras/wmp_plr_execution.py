# SPDX-License-Identifier: GPL-3.0-or-later
"""Power Loss Recovery execution sampling and deposition evidence.

Owns sampler timers, cached execution state and deposition observation. The
coordinator supplies live printer state and other PLR lifecycle services."""
import copy
import json
import logging
import math
import os
import re

try:
    from .wmp_plr_records import (PowerLossCheckpointWriter, RecoveryDepositionEnvelope,
                                 validate_recovery_mesh, validate_recovery_motion_state)
    from .wmp_plr_jobs import openace_recovery_job, validate_openace_recovery_map
except ImportError:
    from wmp_plr_records import (PowerLossCheckpointWriter, RecoveryDepositionEnvelope,
                                 validate_recovery_mesh, validate_recovery_motion_state)
    from wmp_plr_jobs import openace_recovery_job, validate_openace_recovery_map

class ExecutionEvidence:
    def __init__(self, material):
        self.material = material
        self._checkpoint_writer = PowerLossCheckpointWriter(self._write_power_loss_checkpoint)
        self._continued_checkpoint = None
        self._checkpoint_capture = None

    def _arm_checkpoint_continuation(self, sd, checkpoint):
        stream = sd.current_file
        position = checkpoint["file_position"]
        if (sd.is_active() or sd.is_cmd_from_sd() or stream is None or stream.closed
                or sd.file_position != position or stream.tell() != position):
            raise ValueError("Cannot arm checkpoint before the saved file is selected and positioned")
        self._continued_checkpoint = (sd, stream, position)

    def _retire_dispatched_checkpoint(self, boundary):
        if self._continued_checkpoint is None:
            return
        sd, stream, position = self._continued_checkpoint
        if boundary[0] is sd and boundary[1] is stream and boundary[2] >= position:
            self._retire_power_loss_checkpoint(continuing=True)

    def _retire_power_loss_checkpoint(self, *, continuing=False):
        self.material._recovery_storage()._retire_power_loss_checkpoint()
        self._continued_checkpoint = None
        self._checkpoint_writer.reset()
        if not continuing:
            self._checkpoint_capture = None

    def _power_loss_checkpoint_path(self):
        return self.material._recovery_runtime_path("wmp_recovery_checkpoint.json", for_write=True)

    def _write_power_loss_checkpoint(self, record):
        self.material._write_recovery_json(self._power_loss_checkpoint_path(), record)

    def _disable_print_recovery(self, reason):
        """Stop saving a checkpoint for the current print and remove the saved one."""
        self._print_recovery_error = str(reason)[:512]
        self.material._pending_recovery_submission = None
        self._deposition_envelope = None
        self._checkpoint_capture = None
        self._checkpoint_writer.reset()
        self._pending_execution_snapshot = None
        try:
            self.material._recovery_storage()._retire_power_loss_checkpoint()
            self._recovery_invalidation_error = ""
        except OSError as error:
            self._recovery_invalidation_error = str(error)[:512]
        logging.warning("Power-loss recovery disabled for current job: %s%s",
                        self._print_recovery_error,
                        "; checkpoint removal: " + self._recovery_invalidation_error
                        if self._recovery_invalidation_error else "")


    def _install_deposition_observer(self):
        toolhead = self.material.printer.lookup_object("toolhead")
        queue = getattr(toolhead, "lookahead", None)
        if queue is None or not callable(getattr(queue, "add_move", None)):
            return False
        installed = getattr(self, "_deposition_queue_hook", None)
        if installed is not None:
            if queue.add_move is not installed:
                raise ValueError("Recovery deposition observer was replaced")
            return True
        original = queue.add_move
        def enqueue(move):
            envelope = getattr(self, "_deposition_envelope", None)
            if envelope is not None:
                try:
                    if (self.material.session_id != self._deposition_session
                            or self._execution_owner() != self._deposition_owner):
                        raise ValueError("Deposition recording lost its print owner")
                    envelope.observe(move)
                except Exception as error:
                    # The vendor already advanced commanded_pos. Optional
                    # recording must never suppress this validated move.
                    self._disable_print_recovery("Deposition evidence failed: " + str(error))
            # Submission is deliberately outside the evidence exception handler:
            # a genuine queue error propagates, and is never retried.
            return original(move)
        self._deposition_queue_hook = enqueue
        self._deposition_queue = queue
        queue.add_move = enqueue
        return True


    def _verify_deposition_observer(self, envelope, record):
        queue = getattr(self.material.printer.lookup_object("toolhead"), "lookahead", None)
        if (envelope is not getattr(self, "_deposition_envelope", None)
                or envelope.failed or envelope.record != record
                or getattr(self, "_deposition_session", None) != self.material.session_id
                or queue is not getattr(self, "_deposition_queue", None)
                or queue is None or queue.add_move is not getattr(self, "_deposition_queue_hook", None)):
            raise ValueError("Recovery deposition observer lost its admitted binding")


    def _begin_deposition_envelope(self, record):
        """Track the highest printed Z from print start; kept in memory only."""
        owner = record.get("owner", "standalone")
        if not self._install_deposition_observer() or self._execution_owner() != owner:
            self._deposition_envelope = None
            return False
        self._checkpoint_writer.reset()
        self._deposition_envelope = RecoveryDepositionEnvelope.from_checkpoint(
            lambda value: self._checkpoint_writer.reserve_height(value["max_z"]), 0.)
        self._deposition_session = self.material.session_id
        self._deposition_owner = owner
        return True

    def _begin_print_capture(self, file, probe_head, owner):
        """Save checkpoints for the current SD print from now on."""
        envelope = getattr(self, "_deposition_envelope", None)
        if envelope is None or envelope.failed or self._execution_owner() != owner:
            raise ValueError("Print height tracking is unavailable")
        sd = self.material.printer.lookup_object("virtual_sdcard")
        self._pending_execution_snapshot = None
        self._checkpoint_capture = {
            "handle": sd.current_file,
            "file": {key: file[key] for key in ("path", "size", "modified")},
            "probe_head": probe_head,
        }


    def _begin_checkpoint_capture(self, file, probe_head, owner, height=0.):
        """Record completed motion for the current SD stream."""
        if self._execution_owner() != owner or not self._install_deposition_observer():
            raise ValueError("Recovery requires a supported deposition observer")
        sd = self.material.printer.lookup_object("virtual_sdcard")
        self._print_recovery_error = ""
        self._pending_execution_snapshot = None
        self._checkpoint_capture = {
            "handle": sd.current_file,
            "file": {key: file[key] for key in ("path", "size", "modified")},
            "probe_head": probe_head,
        }
        self._deposition_envelope = RecoveryDepositionEnvelope.from_checkpoint(
            lambda value: self._checkpoint_writer.reserve_height(value["max_z"]), height)
        self._deposition_session = self.material.session_id
        self._deposition_owner = owner
        return self._deposition_envelope

    def _restore_checkpoint_clearance(self, checkpoint):
        """Carry the saved ceiling into the replacement print checkpoint."""
        envelope = self._begin_checkpoint_capture(
            checkpoint["file"], checkpoint["probe_head"], checkpoint["route"]["owner"],
            checkpoint["clearance_z"])
        self._checkpoint_writer.adopt(checkpoint)
        return envelope


    def _execution_ready(self):
        self._install_deposition_observer()
        reactor = self.material.printer.get_reactor()
        self._execution_stopped = False
        if getattr(self, "_execution_timer", None) is None:
            self._execution_timer = reactor.register_timer(self._execution_tick, reactor.monotonic() + 1.)
        else:
            reactor.update_timer(self._execution_timer, reactor.monotonic() + 1.)


    def _execution_stop(self, *args):
        self._execution_stopped = True
        self._execution_state = "stopped"
        self._pending_execution_snapshot = None
        if getattr(self, "_execution_timer", None) is not None:
            reactor = self.material.printer.get_reactor()
            reactor.update_timer(self._execution_timer, reactor.NEVER)


    def _execution_sd_boundary(self):
        """Bind the outer SD dispatch before it runs; never bind a nested call."""
        try:
            sd = self.material.printer.lookup_object("virtual_sdcard")
            if (self.material.printer.lookup_object("gcode").get_mutex().test()
                    or not sd.is_active() or not sd.is_cmd_from_sd()
                    or sd.current_file is None or sd.current_file.closed
                    or type(sd.file_position) is not int
                    or type(sd.next_file_position) is not int
                    or sd.next_file_position <= sd.file_position):
                return None
            return (sd, sd.current_file, sd.file_position, sd.next_file_position, self.material.session_id)
        except (AttributeError, KeyError, TypeError):
            return None


    def _execution_sample_batch(self, boundary=None):
        # This publication/capture pair is synchronous: share live observations
        # only for this batch and reuse the save-invalidated loaded profiles.
        # Command admission still calls _profiles outside this observation scope.
        previous = getattr(self.material, "_status_observation_cache", None)
        self.material._status_observation_cache = {}
        try:
            self._publish_recovery_execution()
            self._queue_recovery_execution(boundary)
        finally:
            self.material._status_observation_cache = previous


    def _execution_command_completed(self, boundary):
        # run_script has returned successfully and released its mutex, but the
        # retained SD worker has not yet advanced file_position. No yield here.
        sampling_disabled = (getattr(self, "_execution_stopped", True)
                             or bool(getattr(self, "_print_recovery_error", "")))
        if sampling_disabled and self._continued_checkpoint is None:
            return
        try:
            if self._execution_sd_boundary() != boundary:
                raise ValueError("Completed SD command binding changed")
            self._retire_dispatched_checkpoint(boundary)
            if sampling_disabled:
                return
            now = self.material.printer.get_reactor().monotonic()
            if now < getattr(self, "_execution_next_capture_time", 0.):
                return
            self._execution_next_capture_time = now + 1.
            self._execution_sample_batch(boundary)
            self._execution_error = ""
        except (OSError, ValueError, KeyError, TypeError, AttributeError) as error:
            self._pending_execution_snapshot = None
            self._execution_state = "refused"
            self._execution_error = str(error)


    def _execution_owner(self):
        if self.material.printer.lookup_object("AFC", None) is not None:
            return "AFC"
        return "openace" if self.material.printer.lookup_object("openace", None) is not None else "standalone"

    def _execution_tick(self, eventtime):
        reactor = self.material.printer.get_reactor()
        if self._execution_stopped:
            self._execution_state = "stopped"
            return reactor.NEVER
        if getattr(self, "_print_recovery_error", ""):
            self._execution_state = "unavailable"
            self._execution_error = self._print_recovery_error
            return eventtime + 1.
        try:
            sd = self.material.printer.lookup_object("virtual_sdcard", None)
            if sd is None or not sd.is_active() or self._execution_owner() == "AFC":
                self._pending_execution_snapshot = None
                self._execution_state = "inactive"
                return eventtime + 1.
            # Do not observe transient state partway through any command, even
            # one submitted externally rather than by the SD worker.
            if self.material.printer.lookup_object("gcode").get_mutex().test():
                self._execution_state = "command_busy"
                return eventtime + 1.
            self._execution_sample_batch()
            candidate = self._pending_execution_snapshot
            self._execution_state = ("observing" if candidate is None else
                "waiting_schedule" if candidate["scheduled_print_time"] is None else "waiting_motion")
            self._execution_error = ""
        except (OSError, ValueError, KeyError, TypeError, AttributeError) as error:
            self._pending_execution_snapshot = None
            self._execution_state = "refused"
            self._execution_error = str(error)
        return eventtime + 1.


    @staticmethod
    def _execution_boundary(snapshot):
        return (snapshot["session"], snapshot["file"]["path"], snapshot["file_position"])


    def _restore_recovery_mesh(self, execution, guard):
        guard()
        gcode = self.material.printer.lookup_object("gcode")
        if not gcode.get_mutex().test():
            raise ValueError("Recovery mesh restore requires command ownership")
        offsets = execution["mesh_offsets"]
        if (not isinstance(offsets, list) or len(offsets) != 3
                or any(type(v) not in (int, float) or not math.isfinite(v) for v in offsets)):
            raise ValueError("Invalid recovery mesh offsets")
        mesh = self.material.printer.lookup_object("bed_mesh")
        self._load_checkpoint_mesh(mesh, execution["mesh"])
        guard()
        gcode.run_script_from_command("BED_MESH_OFFSET X=%.17g Y=%.17g ZFADE=%.17g" % tuple(offsets))
        guard()
        parser, machine = execution["parser_position"], execution["machine_position"]
        factor = mesh.get_z_factor(parser[2])
        correction = factor * mesh.get_mesh().calc_z(parser[0], parser[1]) + (1. - factor) * mesh.fade_target
        predicted = [parser[0], parser[1], parser[2] + correction]
        if (not math.isfinite(factor) or not 0 <= factor <= 1
                or any(not math.isfinite(v) or not math.isclose(v, actual, abs_tol=1e-5, rel_tol=0)
                       for v, actual in zip(predicted, machine[:3]))):
            raise ValueError("Recovery mesh does not reproduce the saved machine position")
        return True


    @staticmethod
    def _load_checkpoint_mesh(mesh, saved):
        validate_recovery_mesh(saved)
        try:
            from .bed_mesh import BedMeshError, ZMesh
        except ImportError:
            from bed_mesh import BedMeshError, ZMesh
        try:
            restored = ZMesh(dict(saved["mesh_params"]), "wmp_print")
            restored.build_mesh(copy.deepcopy(saved["points"]))
            mesh.set_mesh(restored)
        except (BedMeshError, ArithmeticError, IndexError) as error:
            raise ValueError("Unable to restore the saved bed mesh: " + str(error)) from error


    def _recovery_execution_snapshot(self, sd_boundary=None, queued_tail=None):
        """Capture parser/head state at a completed SD command boundary.

        No reactor yield or G-code dispatch is permitted in this reader. This is
        not proof that buffered physical motion completed and is not persisted
        or exposed as a recoverable checkpoint until that contract is resolved.
        """
        if self.material.printer.lookup_object("gcode").get_mutex().test():
            raise ValueError("G-code command prevents checkpoint capture")
        now = self.material.printer.get_reactor().monotonic()
        sd = self.material.printer.lookup_object("virtual_sdcard")
        owner = self._execution_owner()
        if (owner == "AFC" or not sd.is_active()
                or (sd.is_cmd_from_sd() if sd_boundary is None
                    else self._execution_sd_boundary() != sd_boundary)
                or self.material.printer.lookup_object("print_stats").get_status(now).get("state") != "printing"
                or self.material.printer.lookup_object("pause_resume").get_status(now).get("is_paused") is not False
                or self.material.printer.lookup_object("gcode_macro START_PRINT").get_status(now).get("print_body_ready") is not True):
            raise ValueError("No completed print-command boundary")
        for name in ("filament_operation", "toolhead_operation"):
            if self.material._material_operation_active(name):
                raise ValueError("Service operation prevents checkpoint capture")
        capture = self._checkpoint_capture
        if capture is not None and capture["handle"] is not sd.current_file:
            self._checkpoint_capture = capture = None
        if capture is None:
            raise ValueError("No checkpoint capture for this print")
        managed = owner == "openace"
        active_tool = None
        if managed:
            try:
                job_map, active_tool = openace_recovery_job(self.material.printer, now)
            except (OSError, ValueError, KeyError, AttributeError, TypeError, self.material.printer.command_error):
                return None
            if active_tool is None:
                return None
        variables = self.material.printer.lookup_object("save_variables").get_status(now)["variables"]
        mapping = [] if managed else [variables.get("box_modify_t%d" % tool) for tool in range(4)]
        if any(type(head) is not int or head not in range(4) for head in mapping):
            raise ValueError("Checkpoint tool mapping is unavailable")
        file = capture["file"]
        file_info = {key: file[key] for key in ("path", "size", "modified")}
        self.material._recovery_active_file(sd, file_info)
        # get_file_position() returns next_file_position, which can describe a
        # still-executing command. Public status is the completed file position.
        position = (sd.get_status(now).get("file_position") if sd_boundary is None
                    else sd_boundary[3])
        if type(position) is not int or not 0 < position < file_info["size"]:
            raise ValueError("No unfinished completed-file position")
        attachment = self.material._attachment(now)
        if attachment.get("state") != "attached" or attachment.get("head") not in ("h0", "h1", "h2", "h3"):
            raise ValueError("Checkpoint head attachment is not a required loaded source")
        head = int(attachment["head"][1:])
        toolhead_object = self.material.printer.lookup_object("toolhead")
        toolhead = toolhead_object.get_status(now)
        scheduled, estimated, lookahead_empty = toolhead_object.check_busy(now)
        if ((lookahead_empty is not True and queued_tail is None)
                or any(type(value) not in (int, float) or not math.isfinite(value) or value < 0
                       for value in (scheduled, estimated))):
            raise ValueError("Checkpoint motion has not reached a scheduled boundary")
        heater = "extruder" if head == 0 else "extruder%d" % head
        if toolhead.get("extruder") != heater or variables.get("current_extruder") != head:
            raise ValueError("Checkpoint active extruder and attachment disagree")
        if not managed:
            observed = self.material._sensor_filament_status(now, include_identity=False)
            if observed.get(attachment["head"], {}).get("state") == "empty":
                raise ValueError("Checkpoint head has no filament")
        move = self.material.printer.lookup_object("gcode_move").get_status(now)
        coordinates = list(move.get("gcode_position", []))
        origin = list(move.get("homing_origin", []))
        parser_position = list(move.get("position", []))
        machine_position = list(toolhead.get("position", []))
        if (any(len(vector) != 4 for vector in (coordinates, origin, parser_position, machine_position))
                or any(type(value) not in (int, float) or not math.isfinite(value)
                       for value in coordinates + origin + parser_position + machine_position)
                or any(type(move.get(key)) is not bool for key in ("absolute_coordinates", "absolute_extrude"))
                or any(type(move.get(key)) not in (int, float) or not math.isfinite(move[key]) or move[key] <= 0
                       for key in ("speed", "speed_factor", "extrude_factor"))):
            raise ValueError("Checkpoint G-code state is unavailable")
        settings = self.material.printer.lookup_object("configfile").get_status(now)["settings"]
        targets = {}
        for name in ["extruder", "extruder1", "extruder2", "extruder3", "heater_bed"]:
            obj = self.material.printer.lookup_object(name, None)
            if obj is None:
                if name == "heater_bed":
                    raise ValueError("Checkpoint bed heater is unavailable")
                continue
            target = obj.get_status(now).get("target")
            limits = settings.get(name, {})
            minimum, maximum = limits.get("min_temp"), limits.get("max_temp")
            if (any(type(v) not in (int, float) or not math.isfinite(v)
                    for v in (target, minimum, maximum))
                    or minimum >= maximum or target < 0
                    or (target != 0 and not minimum <= target <= maximum)):
                raise ValueError("Invalid checkpoint heater target: " + name)
            targets[name] = target
        fans = {}
        for name in ("fan", "fan_generic auxiliary_fan", "fan_generic air_fan"):
            obj = self.material.printer.lookup_object(name, None)
            if obj is None:
                if name == "fan":
                    raise ValueError("Checkpoint fan state is unavailable: " + name)
                continue
            speed = obj.get_status(now).get("speed")
            if type(speed) not in (int, float) or not math.isfinite(speed) or not 0 <= speed <= 1:
                raise ValueError("Invalid checkpoint fan speed: " + name)
            fans[name] = speed
        stats = self.material.printer.lookup_object("print_stats").get_status(now)
        accounting = {key: stats.get(key) for key in ("total_duration", "print_duration", "filament_used")}
        self.material._validate_recovery_accounting(accounting)
        mesh = self.material.printer.lookup_object("bed_mesh")
        active_mesh = mesh.get_mesh()
        mesh_offsets = list(active_mesh.mesh_offsets) + [mesh.tool_offset]
        snapshot = {"mesh_offsets": mesh_offsets, "session": self.material.session_id,
                "file": copy.deepcopy(file), "file_position": position,
                "head": attachment["head"], "source": None,
                "mapping": list(mapping), "gcode_position": coordinates,
                "parser_position": parser_position, "machine_position": machine_position,
                "heater_targets": targets, "fans": fans, **accounting,
                "homing_origin": origin, "scheduled_print_time": scheduled,
                "observed_print_time": estimated, **{key: move[key] for key in
                    ("absolute_coordinates", "absolute_extrude", "speed", "speed_factor", "extrude_factor")}}
        mesh_state = {"points": active_mesh.get_probed_matrix(), "mesh_params": active_mesh.get_mesh_params()}
        validate_recovery_mesh(mesh_state)
        snapshot.update(mesh=copy.deepcopy(mesh_state), probe_head=capture["probe_head"])
        if managed:
            snapshot["openace_tool"] = active_tool
            snapshot["openace_map"] = job_map
        return snapshot


    def _queue_recovery_execution(self, sd_boundary=None):
        # Keep one immutable candidate until it matures; never continually
        # replace it with newer, still-buffered motion and starve publication.
        if getattr(self, "_pending_execution_snapshot", None) is not None:
            return False
        toolhead = self.material.printer.lookup_object("toolhead")
        queue = getattr(toolhead, "lookahead", None)
        tail = queue.get_last() if queue is not None else None
        snapshot = self._recovery_execution_snapshot(sd_boundary, tail)
        if snapshot is None or self._execution_boundary(snapshot) == getattr(self, "_execution_last_boundary", None):
            return False
        candidate = copy.deepcopy(snapshot)
        self._pending_execution_snapshot = candidate
        self._execution_state = "waiting_motion"
        if tail is not None:
            if queue.get_last() is not tail or not isinstance(tail.timing_callbacks, list):
                self._pending_execution_snapshot = None
                raise ValueError("Recovery lookahead boundary changed")
            earliest = candidate["scheduled_print_time"]
            candidate["scheduled_print_time"] = None
            self._execution_state = "waiting_schedule"
            def scheduled(print_time):
                if (self._pending_execution_snapshot is not candidate
                        or candidate["session"] != self.material.session_id
                        or getattr(self, "_execution_stopped", True)):
                    return
                if candidate["scheduled_print_time"] is not None:
                    return
                if getattr(toolhead, "lookahead", None) is not queue:
                    self._pending_execution_snapshot = None
                    self._execution_state = "refused"
                    self._execution_error = "Recovery lookahead queue was replaced"
                    return
                if (type(print_time) not in (int, float) or not math.isfinite(print_time)
                        or print_time < earliest or print_time < candidate["observed_print_time"]):
                    self._pending_execution_snapshot = None
                    self._execution_state = "refused"
                    self._execution_error = "Invalid recovery move scheduling time"
                    return
                candidate["scheduled_print_time"] = print_time
                self._execution_state = "waiting_motion"
            # Attach directly: register_lookahead_callback may flush when empty.
            # This callback is naturally invoked by retained _process_moves.
            tail.timing_callbacks.append(scheduled)
        return True


    def _publish_recovery_execution(self):
        """Publish a queued snapshot only after its scheduled motion time.

        The low-frequency sampler calls this. Publication is execution evidence,
        not native checkpoint selection or permission to resume a print.
        """
        pending = getattr(self, "_pending_execution_snapshot", None)
        if pending is None:
            return False
        if pending["scheduled_print_time"] is None:
            return False
        try:
            now = self.material.printer.get_reactor().monotonic()
            if (pending["session"] != self.material.session_id or self.material.printer.is_shutdown()
                    or self.material.printer.lookup_object("webhooks").get_status(now).get("state") != "ready"
                    or self._execution_owner() != ("openace" if "openace_tool" in pending else "standalone")):
                raise ValueError("Checkpoint session, readiness or owner changed")
            sd = self.material.printer.lookup_object("virtual_sdcard")
            if (not sd.is_active()
                    or self.material.printer.lookup_object("print_stats").get_status(now).get("state") != "printing"
                    or self.material.printer.lookup_object("pause_resume").get_status(now).get("is_paused") is not False):
                raise ValueError("Checkpoint job is no longer actively printing")
            position = sd.get_status(now).get("file_position")
            if type(position) is not int or position < pending["file_position"]:
                raise ValueError("Checkpoint file position moved backwards")
            for name in ("filament_operation", "toolhead_operation"):
                if self.material._material_operation_active(name):
                    raise ValueError("Service operation interrupted checkpoint completion")
            capture = self._checkpoint_capture
            if capture is None or capture["handle"] is not sd.current_file:
                raise ValueError("The print ended before checkpoint completion")
            file_info = {key: pending["file"][key] for key in ("path", "size", "modified")}
            self.material._recovery_active_file(sd, file_info)
            scheduled, estimated, unused_empty = self.material.printer.lookup_object("toolhead").check_busy(now)
            if (any(type(v) not in (int, float) or not math.isfinite(v) for v in (scheduled, estimated))
                    or scheduled < pending["scheduled_print_time"]
                    or estimated < pending["observed_print_time"]):
                raise ValueError("Checkpoint motion clock changed or regressed")
            if estimated < pending["scheduled_print_time"]:
                return False
            # Later queued moves/head changes do not rewrite the captured parser
            # state. This receipt describes the earlier completed boundary.
            completed = dict(pending, state="completed", completed_print_time=estimated)
            envelope = self._deposition_envelope
            if envelope is None or envelope.failed:
                raise ValueError("Print clearance height is unavailable")
            self._checkpoint_writer.publish(completed, pending["mesh"], pending["probe_head"],
                                            envelope.record["max_z"], now)
            self._execution_last_boundary = self._execution_boundary(pending)
            self._pending_execution_snapshot = None
            return True
        except (OSError, ValueError, KeyError, TypeError, AttributeError):
            self._pending_execution_snapshot = None
            raise


