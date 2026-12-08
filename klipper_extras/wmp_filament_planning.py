# SPDX-License-Identifier: GPL-3.0-or-later
"""Standalone filament procedure planning and service positioning."""
import copy
import hashlib
import json
import math

try:
    from .wmp_observation import _status_observation
    from . import wmp_m600
    from .wmp_filament_types import MATERIALS, GENERIC_NOZZLE_RANGES, material_family, cross_family_purge, transition_temperature, saved_purge_position, saved_dock_lane_y
except ImportError:
    from wmp_observation import _status_observation
    import wmp_m600
    from wmp_filament_types import MATERIALS, GENERIC_NOZZLE_RANGES, material_family, cross_family_purge, transition_temperature, saved_purge_position, saved_dock_lane_y

def service_progress_steps(head, context, phase_name="preparing"):
    """Describe the existing service path; this never schedules movement."""
    prefix = "" if phase_name == "preparing" else "return_"
    steps = []
    if context.get("needs_home"):
        steps.append((prefix + "homing", "Home X/Y"))
    attachment = context.get("attachment", {})
    current = attachment.get("head", "")
    if "head" in attachment and current != "h%d" % head:
        if current:
            steps.append((prefix + "docking", "Dock Head %d" % (int(current[1:]) + 1)))
        steps.append((prefix + "mounting", "Mount Head %d" % (head + 1)))
    steps.append((phase_name, "Position Head %d" % (head + 1)))
    return steps


class FilamentPlanning:
    def __init__(self, material):
        self.material = material

    def _filament_position_status(self, now):
        recovery = self.material.printer.lookup_object("wmp_recovery", None)
        if recovery is None:
            return {"ready": True}  # Legacy fixed-position service has no travel.
        try:
            axes = self.material.printer.lookup_object("toolhead").get_status(now).get("homed_axes", "")
            return {"ready": True, "home_xy": not all(axis in axes for axis in "xy")}
        except (AttributeError, KeyError, TypeError, ValueError):
            return {"ready": False, "reason": "Printer position is unavailable. Wait for fresh printer status."}


    @_status_observation
    def _service_context(self, head, now, allow_homing=False, allow_history=False, offset_heads=()):
        """Capture calibrated travel and whether stock homing is required."""
        if self.material._identification_pending(now):
            raise ValueError("Head identification is running. Wait for it to finish.")
        def status(name):
            obj = self.material.printer.lookup_object(name, None)
            if obj is None:
                raise ValueError("Missing service dependency: " + name)
            return obj.get_status(now)
        th = status("toolhead")
        position = self._filament_position_status(now)
        if not position["ready"]:
            raise ValueError(position["reason"])
        needs_home = not all(axis in th.get("homed_axes", "") for axis in "xy")
        if needs_home and not allow_homing:
            raise ValueError("Homing did not establish a valid XY reference")
        attachment = self.material._attachment(now)
        if attachment["state"] not in ("attached", "empty"):
            raise ValueError("Head coupling sensors disagree. Check the head is seated on the carriage or fully docked.")
        saved = status("save_variables").get("variables", {})
        # The vendor head-setup mode turns off the dock sensor checks.
        if saved.get("is_nozzle_setting", 0) != 0:
            raise ValueError("Head setup mode is on. Run Head identification to finish it.")
        # get_status exposes the live saved-variable dictionary. Keep admission
        # geometry immutable across homing/service yields, including callers
        # that update a coordinate list in place rather than SAVE_VARIABLE.
        positions = copy.deepcopy([saved.get("t%d_position" % i) for i in range(4)])
        offsets = copy.deepcopy([saved.get("t%d_offset" % i) for i in range(4)])
        minimum, maximum = th["axis_minimum"], th["axis_maximum"]
        probe = saved.get("probe_tool", 0)
        if type(probe) is not int or not 0 <= probe < 4:
            raise ValueError("Invalid probe reference")
        current = attachment["head"]
        dock_heads = ({head} | ({int(current[1:])} if current else set())
                      if current != "h%d" % head else set())
        required_offsets = {head, probe} | set(offset_heads)
        if dock_heads and not (minimum[1] <= 270 <= 310 <= maximum[1]):
            raise ValueError("Dock staging path exceeds travel limits")
        for index in sorted(dock_heads):
            point = positions[index]
            if not isinstance(point, (list, tuple)) or len(point) != 2 or any(type(v) not in (int, float) or not math.isfinite(v) for v in point):
                raise ValueError("Invalid dock calibration for Head %d" % (index + 1))
            if not minimum[0] <= point[0] <= maximum[0] or not 310 <= point[1] <= maximum[1] - .4:
                raise ValueError("Dock calibration exceeds travel limits for Head %d" % (index + 1))
        for index in sorted(required_offsets):
            offset = offsets[index]
            if not isinstance(offset, (list, tuple)) or len(offset) != 3 or any(type(v) not in (int, float) or not math.isfinite(v) or abs(v) > 20 for v in offset):
                raise ValueError("Invalid toolhead offsets for Head %d" % (index + 1))
        purge = saved_purge_position(saved)
        if not minimum[0] <= purge[0] <= maximum[0] or not minimum[1] <= purge[1] <= maximum[1]:
            raise ValueError("Purge position is outside travel limits")
        return {"attachment": attachment, "positions": positions, "offsets": offsets, "purge": purge,
                "dock_lane_y": saved_dock_lane_y(saved, minimum[1], maximum[1]),
                "probe": probe, "needs_home": needs_home,
                "dock_heads": sorted(dock_heads), "offset_heads": sorted(required_offsets)}


    def _prepare_service(self, head, context, phase_name="preparing"):
        gcode = self.material.printer.lookup_object("gcode")
        run = gcode.run_script_from_command
        reactor = self.material.printer.get_reactor()
        heat_target = context.get("heat_target") if phase_name == "preparing" else None
        prefix = "" if phase_name == "preparing" else "return_"
        def phase(text, step=phase_name):
            self.material.filament_operation.update(message=text, phase=step)
        # Enter the first action, not the final positioning row. Otherwise the
        # UI marks docking/mounting complete before either has happened.
        self.material._filament_checkpoint(service_progress_steps(head, context, phase_name)[0][0])
        if context.get("needs_home", False):
            self.material._filament_checkpoint(prefix + "homing")
            phase("Homing X/Y", prefix + "homing")
            # XY-only homing must preserve the existing Z datum and probe head.
            run("G28 X Y\nM400")
            self.material._filament_checkpoint(prefix + "homing")
            now = reactor.monotonic()
            # Read the sensors and calibration again after homing.
            homed = self._service_context(head, now, offset_heads=context.get("offset_heads", ()))
            if "restore_offset" in context:
                homed["restore_offset"] = context["restore_offset"]
            context = homed
        if heat_target is not None:
            # Heat the physical nozzle while docking/mounting and travelling.
            # Extrusion still waits for temperature after reaching the purge point.
            heater = "extruder" if head == 0 else "extruder%d" % head
            run("SET_HEATER_TEMPERATURE HEATER=%s TARGET=%.3f" % (heater, heat_target))
        current = context["attachment"]["head"]
        if self.material.filament_operation.get("metadata_owner") == "openace" and current != "h%d" % head:
            phase("Mounting Head %d" % (head + 1), prefix + "mounting")
            self.material._filament_checkpoint(prefix + "mounting")
            # WM owns physical Mount/Dock. The older coordinated adapter is
            # chosen inside this helper only when that openACE port exists.
            self.material._take_head_for_manual_service(head)
            if self.material._attachment(reactor.monotonic()) != {"state": "attached", "head": "h%d" % head}:
                raise ValueError("Could not confirm Head %d mounted. Check the head and try again." % (head + 1))
            self.material._filament_checkpoint(phase_name)
            current = "h%d" % head
        offset, reference = context["offsets"][head], context["offsets"][context["probe"]]
        restore_offset = context.get("restore_offset", tuple(a-b for a,b in zip(offset, reference)))
        restore = "SET_GCODE_OFFSET X=%.5f Y=%.5f Z=%.5f MOVE=0" % tuple(restore_offset)
        changed = current != "h%d" % head
        # Stop only in coherent frames: before clearing the old attached
        # head's offset, after verified docking, or after pickup bookkeeping.
        # Dock/purge moves still use the machine frame at the existing Z.
        if changed:
            if current:
                index = int(current[1])
                phase("Docking Head %d" % (index + 1), prefix + "docking")
                self.material._filament_checkpoint(prefix + "docking")
                run("G90\nSET_GCODE_OFFSET X=0 Y=0 Z=0 MOVE=0")
                run("_UNLOCK_TOOL T=%d SERVICE=1" % index)
                saved = self.material.printer.lookup_object("save_variables").get_status(
                    reactor.monotonic()).get("variables", {})
                if saved.get("fail_flag", 0) != 0:
                    raise ValueError("Head %d did not dock. Check that it is seated in its dock, then press again."
                                     % (index + 1))
                self.material._filament_checkpoint(prefix + "docking")
            phase("Mounting Head %d" % (head + 1), prefix + "mounting")
            self.material._filament_checkpoint(prefix + "mounting")
            run("G90\nSET_GCODE_OFFSET X=0 Y=0 Z=0 MOVE=0")
            run("_LOCK_TOOL T=%d SERVICE=1" % head)
            # Coupling, mandatory retreat and sensor verification finish before
            # observing Cancel. Preserve a real mounting fault as the error.
            saved = self.material.printer.lookup_object("save_variables").get_status(
                reactor.monotonic()).get("variables", {})
            if saved.get("fail_flag", 0) != 0:
                raise ValueError("Head %d did not mount. Check the head and its dock, then press again."
                                 % (head + 1))
        heater = "extruder" if head == 0 else "extruder%d" % head
        run("ACTIVATE_EXTRUDER EXTRUDER=%s\nSAVE_VARIABLE VARIABLE=current_extruder VALUE=%d" % (heater, head))
        if changed:
            # A stopped pickup must leave sensor identity, active extruder,
            # saved head and coordinate offset consistent, with no new travel.
            run(restore)
            self.material._filament_checkpoint(prefix + "mounting")
        phase("Moving to filament service position")
        self.material._filament_checkpoint(phase_name)
        run("G90\nSET_GCODE_OFFSET X=0 Y=0 Z=0 MOVE=0")
        # Never sideways through the dock lane: from behind it, forward first.
        lane = context["dock_lane_y"]
        start_y = self.material.printer.lookup_object("toolhead").get_status(reactor.monotonic())["position"][1]
        lines = ["_WMP_XY_TRAVEL Y=%.17g HOT=1" % lane] if start_y > lane else []
        lines += ["_WMP_XY_TRAVEL X=%.17g HOT=1" % context["purge"][0],
                  "_WMP_XY_TRAVEL Y=%.17g HOT=1" % context["purge"][1], "M400"]
        run("\n".join(lines))
        # Restore head-relative coordinates without travel after arriving.
        run(restore)
        self.material._filament_checkpoint(phase_name)


    def _filament_plan(self, head, action, now, ace_status_cache=None):
        self.material._require_no_recovery_attempt()
        if action not in ("load", "unload") or type(head) is not int or not 0 <= head <= 3:
            raise ValueError("Invalid filament procedure")
        if self.material.printer.lookup_object("openace", None) is not None:
            if ace_status_cache is None:
                ace_status_cache = {}
            key = "h%d" % head
            paused = self.material.printer.lookup_object("print_stats").get_status(now).get("state") == "paused"
            # D4: a pause does not stop Load or Unload on an ACE-fed head;
            # openACE decides whether it can service that head now.
            metadata = self.material._openace_idle_status(now, ace_status_cache, allow_paused=True)
            routes = metadata.get("default_tool_map", {})
            destination = metadata.get("loaded", {}).get(key, {}).get("destination", {})
            ace_fed = (isinstance(destination, dict) and destination.get("unit") is not None
                       or any(isinstance(route, dict) and route.get("head") == key
                              and route.get("unit") is not None for route in routes.values()))
            if not ace_fed:
                if paused:
                    metadata = self.material._openace_paused_direct_status(key, now, ace_status_cache)
                    return self.material._manual_filament_plan(head, action, now, metadata, paused_direct=True)
                return self.material._manual_filament_plan(head, action, now, metadata)
            return self.material._openace_unload_plan(head, action, now, ace_status_cache)
        return self.material._manual_filament_plan(head, action, now)




    def _manual_filament_plan(self, head, action, now, metadata=None, *, paused_direct=False):
        """Plan WM's physical procedure using local or manager-owned identity.

        ``metadata`` is a public openACE status snapshot, not physical-operation
        permission. The full assignment stays bound to review; only recipe
        fields are projected into WM's nozzle-history format. No identity is
        copied into the editable WM profile store.
        """
        self.material._require_no_recovery_attempt()
        if action not in ("load", "unload") or type(head) is not int or not 0 <= head <= 3:
            raise ValueError("Invalid filament procedure")
        if self.material.printer.lookup_object("AFC", None) is not None:
            raise ValueError("AFC owns filament service; use its managed controls")
        managed = metadata is not None
        key = "h%d" % head
        if managed:
            # The physical work runs whether or not this openACE can record it;
            # the report afterwards is best effort.
            presence = self.material._sensor_filament_status(now, include_identity=False).get(key, {}).get("state")
            assignment = self.material._openace_handfed_assignment(
                metadata, key, allow_unknown=True, presence=presence, action=action,
                history=self.material._hotend_material_history().get(key))
            identity = self.material._handfed_recipe_identity(assignment)
            revision = hashlib.sha256(json.dumps(assignment, sort_keys=True).encode()).hexdigest()
        pause_origin = None
        if not paused_direct and not self.material._idle_for_filament_settings(now):
            pause_origin = self.material._paused_filament_origin(head, now)
        service = not paused_direct and self.material.printer.lookup_object("wmp_recovery", None) is not None
        context = self.material._service_context(head, now, allow_homing=True,
            allow_history=not self.material._material_operation_active("filament_operation"),
            offset_heads=(int(self.material._pause_origin["head"][1:]),) if pause_origin else ()) if service else None
        if pause_origin:
            # Any head may be serviced during a pause; Resume returns to the
            # head that was printing.
            origin = self.material._pause_origin
            if not service or context["attachment"].get("state") != "attached":
                raise ValueError("Mount a head before loading or unloading during the pause.")
            original = int(origin["head"][1:])
            context["restore_offset"] = [v + dst - src for v, dst, src in
                zip(origin["offset"], context["offsets"][head], context["offsets"][original])]
            if head != original:
                context["return_head"] = original
                context["return_offset"] = list(origin["offset"])
        if not service and self.material._attachment(now) != {"state": "attached", "head": key}:
            raise ValueError("Head %d is not mounted. Mount it in Tools first." % (head + 1))
        heater = "extruder" if head == 0 else "extruder%d" % head
        if not service and self.material.printer.lookup_object("toolhead").get_status(now).get("extruder") != heater:
            raise ValueError("Head %d is not the active extruder. Mount it in Tools first." % (head + 1))
        if not managed:
            profiles, revision = self.material._profiles()
            # Unload shapes the material that was loaded, when it is known.
            loaded = (self.material._loaded_filament_status(now).get(key, {}) if action == "unload" else {})
            if isinstance(loaded.get("identity"), dict) and loaded["identity"].get("material"):
                identity = loaded["identity"]
            elif key in profiles:
                identity = profiles[key]
            else:
                raise ValueError("Set the filament for Head %d first." % (head + 1))
        # Load waits for filament at the head sensor (and starts at once when
        # it is already there). Unload also runs with a clear sensor: a tail
        # can sit past the sensor in the hotend.
        presence = self.material._sensor_filament_status(now, include_identity=False).get(key, {}).get("state")
        if action == "load" and (service or paused_direct) and presence not in ("empty", "loaded"):
            raise ValueError("Head %d filament sensor is not reporting. Check its cable." % (head + 1))
        recipe = self.material._manual_filament_recipe(head, action, identity)
        target, cls = recipe["target"], recipe["class"]
        transition_note = recipe.get("transition_note", "")
        if pause_origin and action == "load":
            transition_note = " ".join(filter(None, (transition_note,
                wmp_m600.load_warning(self.material._pause_origin, key, identity))))
        heater = "extruder" if head == 0 else "extruder%d" % head
        state = self.material.printer.lookup_object(heater).get_status(now)
        config = self.material.printer.lookup_object("configfile").get_status(now)["settings"][heater]
        if target > float(config["max_temp"]):
            raise ValueError("Recipe requires %g C; %s maximum is %g C" % (target, heater, float(config["max_temp"])))
        heat_here = not (service or paused_direct)
        if service and action == "load" and self.material.printer.lookup_object("gcode_macro WIPE_NOZZLE", None) is None:
            raise ValueError("Nozzle wipe macro is unavailable")
        if action == "unload" and self.material.printer.lookup_object("gcode_macro _TIP_SHAPE_MOVES", None) is None:
            raise ValueError("Tip shaping macro is unavailable")
        plan = {"head": key, "action": action, "source": "external:" + key,
                "session": self.material.session_id, "identity_revision": revision,
                "identity": identity, "target": target, "class": cls}
        # Bind review to the WM recipe and nozzle history, independently of
        # where the selected filament metadata was obtained.
        plan.update(recipe)
        if action == "load":
            plan["history_error"] = getattr(self.material, "_hotend_history_error", "")
            if plan["history_error"]:
                transition_note = (transition_note + " " + plan["history_error"]).strip()
            plan["transition_note"] = transition_note
            plan["temperature_description"] = "Load temperature: %g C." % target
            if transition_note:
                plan["temperature_description"] += " " + transition_note
        if managed:
            plan.update(metadata_owner="openace", direct=True,
                        metadata_context={"assignment": assignment})
            if not paused_direct:
                plan["metadata_context"].update(session_id=metadata["session_id"],
                                                config_revision=metadata["config_revision"])
        adapter = getattr(getattr(self.material, "_extruder_service", None), "ace", None)
        if managed and getattr(adapter, "direct_report_available", False):
            # The person is prompted to pull the filament out, then openACE is told.
            plan["direct_report"] = True
        if paused_direct:
            plan["paused_direct"] = True
        if heat_here:
            plan["heat_here"] = True
        if pause_origin:
            plan["pause_origin"] = pause_origin
        if service:
            plan["service"] = context
        plan["description"] = ("Heat Head %d to %g C at its current position, then " % (head + 1, target)
            + ("feed %g mm and purge %g mm." % (plan["feed_mm"], plan["purge_mm"]) if action == "load" else "shape the tip and withdraw the filament."))
        if paused_direct:
            plan["description"] = ("Heat Head %d to %g C and %s filament at its current position. The print stays paused."
                                    % (head + 1, target, action))
        if service:
            plan["description"] = (
                ("Home X/Y, then mount" if context["needs_home"] else "Mount")
                + " Head %d while heating to %d C, then move to the purge position. " % (head + 1, target)
                + ("Insert filament when prompted; feed %g mm, purge %g mm, then wipe the nozzle." % (plan["feed_mm"], plan["purge_mm"]) if action == "load"
                   else "Shape the filament tip and withdraw it."))
        if transition_note:
            plan["description"] += " " + transition_note
        return plan



    def _manual_withdrawal_plan(self, head, material, min_temp_c=None, max_temp_c=None, target_c=None):
        """Read-only recipe planning; does not admit or prepare printer motion."""
        result = dict(supported=False, allowed=False, reason='', required_target_c=None)
        try:
            if head not in ('h0', 'h1', 'h2', 'h3'):
                raise ValueError('Select an installed physical head')
            heater = 'extruder' if head == 'h0' else 'extruder' + head[1]
            if (self.material.printer.lookup_object(heater, None) is None
                    or self.material.printer.lookup_object('gcode_macro _TIP_SHAPE_MOVES', None) is None):
                raise ValueError('Physical withdrawal recipe is unavailable')
            recipe = self.material.withdrawal_recipe(material, min_temp_c, max_temp_c, target_c)
            result.update(supported=True, required_target_c=recipe['target'])
            now = self.material.printer.get_reactor().monotonic()
            settings = self.material.printer.lookup_object('configfile').get_status(now)['settings'][heater]
            maximum = settings['max_temp']
            minimum = settings.get('min_extrude_temp', 170.)
            if any(type(value) not in (int, float) or not math.isfinite(value) for value in (minimum, maximum)):
                raise ValueError('Configured heater limits are unavailable')
            if recipe['target'] > maximum - 5:
                raise ValueError('Recipe temperature exceeds the configured heater limit')
            if recipe['target'] < minimum:
                raise ValueError('Recipe temperature is below the configured extrusion minimum')
            result['allowed'] = True
        except (ValueError, KeyError, TypeError, AttributeError) as error:
            result['reason'] = str(error)
        return result

