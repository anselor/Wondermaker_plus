"""Offline prototype. No Klipper command registration or installer integration."""

import math


def raise_for_clearance(printer, homing_move, *, clearance_confirmed, lift_mm, verified_travel_mm, stop_requested,
                        report_progress=lambda mm: None):
    """Run a probe-guarded lift with a temporary coordinate and no XY travel.

    The caller must own idle motion, verify near-bottom clearance, and establish
    that the attached nozzle is over a clear plate. A failed bottom seek is not
    evidence of any of those conditions.
    """
    if not clearance_confirmed:
        raise ValueError("Confirm the starting clearance before raising the bed")

    toolhead = printer.lookup_object("toolhead")
    kin = toolhead.get_kinematics()
    probe = printer.lookup_object("probe").mcu_probe
    toolhead.wait_moves()
    now = printer.get_reactor().monotonic()
    axes = toolhead.get_status(now)["homed_axes"]
    if not all(axis in axes for axis in "xy") or "z" in axes:
        raise ValueError("Expected positioned XY and unreferenced Z")
    if probe.multi != "OFF":
        raise ValueError("The nozzle probe is already in use")
    z_steps = {s.get_name() for s in kin.get_steppers() if s.is_active_axis("z")}
    if not z_steps or {s.get_name() for s in probe.get_steppers()} != z_steps:
        raise ValueError("The nozzle probe must guard every Z stepper")
    minimum, maximum = kin.rails[2].get_range()
    if not all(math.isfinite(value) for value in (lift_mm, verified_travel_mm, minimum, maximum)):
        raise ValueError("Expected finite Z travel limits")
    if not 0. < lift_mm <= min(verified_travel_mm, maximum - minimum):
        raise ValueError("Requested lift exceeds verified upward travel")

    if stop_requested():
        return "stopped"

    try:
        # This coordinate is used only by the owned guarded moves. It conveys no
        # physical position and is invalidated before releasing motion ownership.
        position = list(toolhead.get_position())
        position[2] = maximum
        toolhead.set_position(position, homing_axes=(2,))
        for segment in range(1, math.ceil(lift_mm / 2.) + 1):
            if stop_requested():
                return "stopped"
            target = list(toolhead.get_position())
            target[2] = maximum - min(2. * segment, lift_mm)
            if not 0. < toolhead.get_position()[2] - target[2] <= 2.01:
                raise ValueError("Unexpected Z position after clearance segment")
            endstop = ObservedProbe(probe)
            move = homing_move(printer, [(endstop, "probe")])
            try:
                # The proxy is deliberately distinct from the registered probe,
                # so the vendor event handlers do not prepare or finish it again.
                probe.probe_prepare(move)
                toolhead.wait_moves()
                if probe.query_endstop(toolhead.get_last_move_time()):
                    return "probe_already_triggered"
                move.homing_move(target, 2., probe_pos=True, check_triggered=False)
                toolhead.wait_moves()
                if endstop.triggered:
                    return "probe_contact"
            finally:
                probe.probe_finish(move)
                toolhead.wait_moves()
            report_progress(maximum - target[2])
        return "travel_limit"
    except Exception:
        printer.invoke_shutdown("Guarded bed clearance failed; Z position remains unknown")
        raise
    finally:
        kin.note_z_not_homed()


class ObservedProbe:
    """Retain whether the MCU stopped for contact or completed the segment."""

    def __init__(self, probe):
        self.probe = probe
        self.triggered = False
        self.get_steppers = probe.get_steppers

    def home_start(self, *args, **kwargs):
        return self.probe.home_start(*args, **kwargs)

    def home_wait(self, end_time):
        trigger_time = self.probe.home_wait(end_time)
        self.triggered = trigger_time > 0.
        return trigger_time
