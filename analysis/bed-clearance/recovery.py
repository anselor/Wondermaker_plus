"""Presentation and admission for the offline bed-clearance workflow."""

import math
from enum import Enum


class BottomOutcome(Enum):
    HOMED = "homed"
    MISSED = "missed"
    FAULT = "fault"


def bottom_outcome(*, move_clean, wait_result):
    """Classify the native endstop result before it becomes ZRU-C003.

    move_clean must cover the entire drained seek and its cleanup. A wait
    exception, missing observation, or other motion error is a fault.
    """
    if not move_clean or type(wait_result) not in (float, int) or not math.isfinite(wait_result):
        return BottomOutcome.FAULT
    if wait_result == 0.:
        return BottomOutcome.MISSED
    return BottomOutcome.HOMED if wait_result > 0. else BottomOutcome.FAULT


class Recovery:
    def __init__(self, clearance_budget, lift, home):
        # clearance_budget must independently verify idle motion ownership,
        # carriage position, attachment, and actual upward clearance, and
        # return the remaining distance from the current physical position.
        self._clearance_budget = clearance_budget
        self._lift = lift
        self._home = home
        self._state = "idle"
        self._stop = False
        self._return_state = "blocked"
        self._raised = 0.
        self._target = 0.

    def bottom_finished(self, outcome):
        if self._state not in ("idle", "homing"):
            raise ValueError("Bottom homing does not own recovery")
        self._state = {BottomOutcome.HOMED: "idle", BottomOutcome.MISSED: "blocked",
                       BottomOutcome.FAULT: "fault"}[outcome]
        self._raised = self._target = 0.

    def view(self):
        message, actions = {
            "idle": ("", ()),
            "fault": ("Bed recovery stopped because of a motion fault.", ()),
            "blocked": ("The bed couldn’t reach the bottom switch. Something may be blocking it.",
                        ("RAISE BED", "CLOSE")),
            "confirm": ("Confirm that the bed is near the bottom, the plate is clear above, and you can watch the lift.",
                        ("START LIFT", "BACK")),
            "raising": ("Raising bed for clearance", ("STOP",)),
            "stopping": ("Stopping after the current lift segment", ()),
            "clear": ("Bed stopped. Clear the debris below the bed.",
                      ("RAISE MORE", "HOME Z")),
            "contact": ("The nozzle probe triggered. Check the plate and clear the debris before homing.",
                        ("HOME Z",)),
            "unavailable": ("Safe clearance could not be verified for this lift.", ("BACK",)),
            "homing": ("Homing the bed at the bottom switch", ()),
        }[self._state]
        if self._state == "confirm" and self._return_state == "clear":
            message = "Confirm that there is room above the bed and you can watch the next lift."
        return {"state": self._state, "title": "Raise bed for clearance", "message": message,
                "actions": actions, "raised_mm": self._raised, "target_mm": self._target}

    def action(self, action):
        if action not in self.view()["actions"]:
            raise ValueError("This action is unavailable during bed recovery")
        if action in ("RAISE BED", "RAISE MORE"):
            self._return_state = self._state
            self._state = "confirm"
        elif action == "CLOSE":
            self._state = "idle"
        elif action == "BACK":
            self._state = self._return_state
        elif action == "STOP":
            self._stop = True
            self._state = "stopping"
        elif action == "START LIFT":
            self._start_lift()
        elif action == "HOME Z":
            self._state = "homing"
            try:
                self.bottom_finished(self._home())
            except Exception:
                self._state = "fault"
                raise

    def _start_lift(self):
        budget = self._clearance_budget()
        # On the first lift aim for halfway. Subsequent lifts are opt-in
        # increments. Never silently substitute a smaller first lift.
        requested = 150. - self._raised if self._raised < 150. else 25.
        if type(budget) not in (float, int) or not math.isfinite(budget) or budget < requested:
            self._state = "unavailable"
            return
        initial = self._raised
        self._target = initial + requested
        self._state = "raising"
        self._stop = False

        def progress(completed):
            self._raised = initial + completed

        try:
            result = self._lift(clearance_confirmed=True, lift_mm=requested,
                                verified_travel_mm=budget, stop_requested=lambda: self._stop,
                                report_progress=progress)
            self._state = {"travel_limit": "clear", "stopped": "clear",
                           "probe_contact": "contact",
                           "probe_already_triggered": "contact"}[result]
        except Exception:
            self._state = "fault"
            raise
