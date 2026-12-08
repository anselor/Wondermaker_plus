# SPDX-License-Identifier: GPL-3.0-or-later
"""Pickup, dock-support and coupling-stroke checks for ToolheadService (mixin)."""
import logging
import math


class PickupChecks:
    def cmd_FAILED_PICKUP_CLEANUP(self, gcmd):
        """Stock protective release only at the supported, completed pickup approach.

        This is reached after LOCK returned, not after an actuator exception.
        It always raises the pickup failure, retiring the outer macro tail.
        """
        head = gcmd.get_int("HEAD", minval=0, maxval=3)
        reactor = self.material.printer.get_reactor()
        gcode = self.material.printer.lookup_object("gcode")
        def status(name):
            return self.material.printer.lookup_object(name).get_status(reactor.monotonic())
        def guard():
            self._check_head_motion_command(gcmd)
            if self.material.printer.is_shutdown() or getattr(self.material.printer, "quick_stop_flag", False):
                raise gcmd.error("Pickup cleanup stopped: printer shutdown or stop requested")
            if not gcode.get_mutex().test():
                raise gcmd.error("Pickup cleanup requires command ownership")
            saved = status("save_variables")["variables"]
            if type(saved.get("fail_flag")) is not int or saved["fail_flag"] != 0:
                raise gcmd.error("Pickup cleanup stopped: current fail_flag=%r" % saved.get("fail_flag"))
            return saved
        guard()
        evidence = self._pickup_sensors()
        logging.warning("Pickup lock confirmation failed before retreat head=%d hall=%r sensor_b=%r docks=%r",
                        head, evidence["hall"], evidence["locked"], evidence["docks"])
        stage = "dock support"
        message = ""
        try:
            self.material.printer.lookup_object("toolhead").wait_moves()
            saved = guard()
            position = status("gcode_move")["position"]
            dock = saved.get("t%d_position" % head)
            homed = status("toolhead").get("homed_axes", "")
            if (not all(axis in homed for axis in "xy")
                    or not isinstance(dock, (list, tuple)) or len(dock) != 2
                    or any(type(v) not in (int, float) or not math.isfinite(v) for v in dock)
                    or any(not math.isfinite(float(position[i])) or
                           abs(float(position[i]) - (dock[i] + (.4 if i == 1 else 0.))) > 1e-5
                           for i in (0, 1))):
                raise ValueError("carriage is not at the completed Head %d dock approach" % (head + 1))
            docked = status("filament_switch_sensor docked%d" % head).get("filament_detected")
            if docked is not True:
                raise ValueError("docked%d=%r; expected True before protective unlock" % (head, docked))
            stage = "unlock"
            # Verified actuator release precedes retreat. Head presence at the
            # dock is ambiguous and must NOT be used as a pre-retreat veto.
            self.material._recovery_actuator_stroke(False, guard)
            stage = "retreat"
            for command in ("G90", "G0 Y310 F9600", "_WMP_XY_TRAVEL Y=270", "M400"):
                guard()
                gcode.run_script_from_command(command)
            guard()
            stage = "detachment"
            hall = status("custom_hall").get("Raw")
            locked = status("filament_switch_sensor sensor_b").get("filament_detected")
            docked = status("filament_switch_sensor docked%d" % head).get("filament_detected")
            if (type(hall) not in (int, float) or not math.isfinite(hall)
                    or hall < 4700 or locked is not False or docked is not True):
                raise ValueError("after retreat hall=%r (expected >=4700), sensor_b=%r (expected False), "
                                 "docked%d=%r (expected True)" % (hall, locked, head, docked))
            guard()["current_extruder"] = 99
            message = "Pickup failed; Head %d released in its dock. Resume or retry to try pickup again" % (head + 1)
        except Exception as error:
            # A canceled/replaced owner gets no new fault or cleanup commands.
            guard()
            message = "Head %d pickup failed; protective cleanup stopped at %s: %s" % (head + 1, stage, error)
        saved = guard()
        saved["fail_flag"] = -2  # Current attempt only; no durable permission latch.
        logging.warning(message)
        error = gcmd.error(message)
        error.wmp_toolchange_fault = (-2, "pickup_cleanup")
        raise error


    def cmd_CHECK_DOCK_SUPPORT(self, gcmd):
        head = gcmd.get_int("HEAD", minval=0, maxval=3)
        reactor = self.material.printer.get_reactor()
        gcode = self.material.printer.lookup_object("gcode")
        def guard():
            self._check_head_motion_command(gcmd)
            if self.material.printer.is_shutdown() or getattr(self.material.printer, "quick_stop_flag", False):
                raise gcmd.error("Dock support verification stopped; inspect the current printer state")
            saved = self.material.printer.lookup_object("save_variables").get_status(reactor.monotonic())["variables"]
            if saved.get("fail_flag", 0) != 0:
                raise gcmd.error("Dock support verification stopped: current fail_flag=%r" % saved.get("fail_flag"))
            return saved
        def read(name, field):
            try:
                return self.material.printer.lookup_object(name, None).get_status(reactor.monotonic()).get(field)
            except (AttributeError, KeyError, TypeError, ValueError):
                return None
        guard()
        start = reactor.monotonic()
        name = "filament_switch_sensor docked%d" % head
        initial = observed = read(name, "filament_detected")
        # M400 completes motion, not delivery of the MCU button report. Give
        # queued callbacks up to 0.5s while stationary. A missing/unknown support
        # signal never permits unlock; there is no re-dock or coupling retry.
        while observed is not True and reactor.monotonic() - start < .5:
            reactor.pause(min(start + .5, reactor.monotonic() + .05))
            guard()  # Cancellation/new ownership retires this old observation.
            observed = read(name, "filament_detected")
        saved = guard()
        elapsed = reactor.monotonic() - start
        hall = read("custom_hall", "Raw")
        locked = read("filament_switch_sensor sensor_b", "filament_detected")
        logging.info("Pre-unlock dock check head=%d initial=%r final=%r elapsed=%.3fs hall=%r sensor_b=%r",
                     head, initial, observed, elapsed, hall, locked)
        if observed is True:
            return
        # Current-attempt fault only. Never require a diagnostic disk write or
        # clear an earlier fault; a fresh explicit user action can retry later.
        saved["fail_tool"] = head
        saved["fail_flag"] = -3
        error = gcmd.error("Head %d dock support not confirmed after %.3fs: docked%d=%r (initial=%r; expected True before unlock). "
                         "Check that the head is fully seated in its dock, then retry. Unlock was not attempted."
                         % (head + 1, elapsed, head, observed, initial))
        error.wmp_toolchange_fault = (-3, "dock_sensor")
        raise error


    def cmd_SETTLE_DOCK_RELEASE(self, gcmd):
        """Observation only, before the stock _CHECK_T_SEQUENCE reads docked<N>.

        M400 finishes motion, not delivery of the toolboard's switch report.
        Wait up to 0.5 s for docked<N> to clear; never raise, write or move.
        The stock check that follows still decides.
        """
        head = gcmd.get_int("HEAD", minval=0, maxval=3)
        printer = self.material.printer
        reactor = printer.get_reactor()
        def read(name, field):
            try:
                return printer.lookup_object(name).get_status(reactor.monotonic()).get(field)
            except (AttributeError, KeyError, TypeError, ValueError):
                return None
        def stopped():
            gcode = printer.lookup_object("gcode", None)
            return printer.is_shutdown() or getattr(gcode, "quick_stop_flag", False)
        saved = read("save_variables", "variables") or {}
        if saved.get("fail_flag", 0) != 0 or saved.get("is_nozzle_setting", 0):
            return
        name = "filament_switch_sensor docked%d" % head
        start = reactor.monotonic()
        initial = observed = read(name, "filament_detected")
        while observed is True and reactor.monotonic() - start < .5 - 1e-9 and not stopped():
            reactor.pause(min(start + .5, reactor.monotonic() + .05))
            if stopped():
                break
            observed = read(name, "filament_detected")
        logging.info("Pickup dock release settle head=%d initial=%r final=%r elapsed=%.3fs",
                     head, initial, observed, reactor.monotonic() - start)

    def _pickup_sensors(self):
        now = self.material.printer.get_reactor().monotonic()
        def read(name, field):
            try:
                return self.material.printer.lookup_object(name).get_status(now).get(field)
            except (AttributeError, KeyError, TypeError, ValueError):
                return None
        return {"hall": read("custom_hall", "Raw"),
                "locked": read("filament_switch_sensor sensor_b", "filament_detected"),
                "docks": [read("filament_switch_sensor docked%d" % i, "filament_detected") for i in range(4)]}

    def cmd_PICKUP_BEGIN(self, gcmd):
        # Observation only: no motion, admission latch or saved failure state.
        self.material._check_command_generation(gcmd)
        head = gcmd.get_int("HEAD", minval=0, maxval=3)
        sensors = self._pickup_sensors()
        hall = sensors["hall"]
        self._pickup_observation = {
            "head": head, "session": self.material.session_id,
            "defer": gcmd.get("DEFER", "0") == "1",
            "generation": getattr(self.material, "_command_generation", 0),
            "empty": type(hall) in (int, float) and 4700 <= hall <= 6000
                     and sensors["locked"] is False and all(v is True for v in sensors["docks"])}
        logging.info("Pickup approach head=%d empty=%r hall=%r sensor_b=%r docks=%r",
                     head, self._pickup_observation["empty"], hall, sensors["locked"], sensors["docks"])

    def cmd_CHECK_PICKUP_RELEASE(self, gcmd):
        head = gcmd.get_int("HEAD", minval=0, maxval=3)
        reactor = self.material.printer.get_reactor()
        gcode = self.material.printer.lookup_object("gcode")
        def guard():
            self._check_head_motion_command(gcmd)
            if self.material.printer.is_shutdown() or getattr(self.material.printer, "quick_stop_flag", False):
                raise gcmd.error("Pickup verification stopped; inspect the current printer state")
            saved = self.material.printer.lookup_object("save_variables").get_status(reactor.monotonic())["variables"]
            if saved.get("fail_flag", 0) != 0:
                raise gcmd.error("Pickup verification stopped: current fail_flag=%r" % saved.get("fail_flag"))
            return saved
        def read(name, field):
            try:
                return self.material.printer.lookup_object(name).get_status(reactor.monotonic()).get(field)
            except (AttributeError, KeyError, TypeError, ValueError):
                return None
        guard()
        proof = getattr(self, "_pickup_observation", None)
        self._pickup_observation = None  # One check, never authority for a later pickup.
        def confirmed_approach():
            if (observed is not True or not proof or not proof["empty"]
                    or not proof["defer"] or gcmd.get("FINAL", "0") != "0"):
                return False
            if (proof["head"] != head or proof["session"] != self.material.session_id
                    or proof["generation"] != getattr(self.material, "_command_generation", 0)):
                return False
            sensors = self._pickup_sensors()
            hall = sensors["hall"]
            confirmed = (type(hall) in (int, float) and 3450 <= hall < 4700
                         and sensors["locked"] is True
                         and all(value is True for i, value in enumerate(sensors["docks"]) if i != head))
            if confirmed:
                logging.warning("Pickup provisionally confirmed from empty-to-coupled transition head=%d: "
                                "dock switch still occupied; final identity check required; hall=%r sensor_b=%r docks=%r",
                                head, hall, sensors["locked"], sensors["docks"])
            return confirmed
        start = reactor.monotonic()
        name = "filament_switch_sensor docked%d" % head
        initial = observed = read(name, "filament_detected")
        # M400 finishes motion, not delivery of the MCU button report. A
        # mismatch in the first short observation window is provisional: give
        # the switch a separate stationary recheck before interrupting a print.
        # Clear docks take no extra time. Neither window repeats any motion.
        approach_confirmed = False
        for deadline in (start + .5, start + 2.):
            while observed is not False and reactor.monotonic() < deadline:
                reactor.pause(min(deadline, reactor.monotonic() + .05))
                guard()  # Cancellation/new ownership retires this observation.
                observed = read(name, "filament_detected")
            if observed is False:
                break
            approach_confirmed = confirmed_approach()
            if approach_confirmed:
                break
            if deadline == start + .5:
                logging.warning("Pickup dock indication provisional head=%d docked=%r; "
                                "rechecking while stationary before pausing", head, observed)
        saved = guard()
        elapsed = reactor.monotonic() - start
        hall = read("custom_hall", "Raw")
        locked = read("filament_switch_sensor sensor_b", "filament_detected")
        logging.info("Pickup dock check head=%d initial=%r final=%r elapsed=%.3fs hall=%r sensor_b=%r",
                     head, initial, observed, elapsed, hall, locked)
        if observed is False or approach_confirmed:
            return
        # Current-attempt fault only. Never require a diagnostic disk write or
        # clear an earlier fault; a fresh explicit user action can retry later.
        logging.warning("Pickup confirmation unresolved head=%d approach=%r sensors=%r",
                        head, proof, self._pickup_sensors())
        saved["fail_flag"] = -5
        error = gcmd.error("Head %d pickup not confirmed after %.3fs: docked%d=%r (initial=%r; expected False after retreat). "
                         "Inspect the picked-up head and its dock switch, then retry; no automatic motion was repeated."
                         % (head + 1, elapsed, head, observed, initial))
        error.wmp_toolchange_fault = (-5, "pickup_dock_sensor")
        raise error


    def _settle_lock_report(self, guard, retry):
        # Wait for the MCU button callback before a fresh _LOCK_CHECK macro
        # decides whether another stock adjustment is needed. No motion, fault
        # flag or rejection is created by a sensor mismatch in this window.
        reactor = self.material.printer.get_reactor()
        def detected():
            sensor = self.material.printer.lookup_object("filament_switch_sensor sensor_b", None)
            return sensor.get_status(reactor.monotonic()).get("filament_detected") if sensor else None
        guard()
        start = reactor.monotonic()
        initial = value = detected()
        while value is not True and reactor.monotonic() < start + 2.:
            reactor.pause(min(start + 2., reactor.monotonic() + .05))
            guard()
            value = detected()
        guard()
        hall = self.material.printer.lookup_object("custom_hall", None)
        raw = hall.get_status(reactor.monotonic()).get("Raw") if hall else None
        logging.info("Lock confirmation retry=%d initial=%r final=%r elapsed=%.3fs hall=%r",
                     retry, initial, value, reactor.monotonic()-start, raw)
        return value is True


    def cmd_COUPLING_STROKE(self, gcmd):
        lock = gcmd.get_int("LOCK", minval=0, maxval=1) == 1
        retry = gcmd.get_int("RETRY", 0, minval=0, maxval=4)
        if retry and not lock:
            raise gcmd.error("Confirmation retry requires LOCK=1")
        gcode = self.material.printer.lookup_object("gcode")
        def guard(finish_coupling=False):
            self._check_head_motion_command(gcmd, finish_coupling=finish_coupling)
            if self.material.printer.is_shutdown() or getattr(self.material.printer, "quick_stop_flag", False):
                raise gcmd.error("Coupling stopped; inspect the printer before recovery")
            now = self.material.printer.get_reactor().monotonic()
            saved = self.material.printer.lookup_object("save_variables").get_status(now).get("variables", {})
            # Set by a failed step of this same tool change.
            if type(saved.get("fail_flag")) is not int or saved["fail_flag"] != 0:
                raise gcmd.error("The tool change failed. Check the head, then press again.")
        guard()
        try:
            # LOCK/UNLOCK retain their original successful motor-disable timing.
            if retry:
                # Stock absolute confirmation positions, not homing strokes.
                # The vendor move command propagates errors and owns timing.
                gcode.run_script_from_command(
                    "ECHELON_STEPPER STEPPER=trans_stepper SPEED=10 MOVE=%d" %
                    (-125 - retry * 10))
                self.material.printer.lookup_object("toolhead").wait_moves()
                guard(True)
            else:
                self.material._recovery_actuator_stroke(lock, lambda: guard(True), disable_on_success=False)
            regions = getattr(self, '_coupling_regions', None)
            if self.material._print_cancel_active() and not (regions is not None and regions.allows(gcmd)):
                # The cancelled macro tail cannot perform its normal disable.
                guard(True)
                self.material.printer.lookup_object("echelon_stepper trans_stepper").do_enable(False)
                guard()  # Stop before confirmation retries or later motion.
        except Exception as error:
            try:
                guard()
            except Exception:
                raise gcmd.error(str(error)) from error
            if retry:
                # The failed move bypassed LOCK's final disable. Only clean up
                # this still-owned actuator; retain the original move error.
                try:
                    self.material.printer.lookup_object("echelon_stepper trans_stepper").do_enable(False)
                except Exception:
                    pass
                try:
                    guard()
                except Exception:
                    raise gcmd.error(str(error)) from error
            expected_fault = -2 if lock else -3
            now = self.material.printer.get_reactor().monotonic()
            saved = self.material.printer.lookup_object("save_variables").get_status(now)["variables"]
            saved["fail_flag"] = expected_fault
            logging.warning("Coupling attempt stopped (fail_flag=%d): %s", expected_fault, error)
            failure = gcmd.error(str(error))
            failure.wmp_toolchange_fault = (expected_fault, "coupling_stroke")
            raise failure from error
        if lock:
            self._settle_lock_report(guard, retry)
