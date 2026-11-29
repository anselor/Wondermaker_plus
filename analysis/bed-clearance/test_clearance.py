import unittest
from types import SimpleNamespace

from clearance import raise_for_clearance


class Motion:
    def __init__(self, outcome):
        self.position = [150., 150., 0., 0.]
        self.axes = "xy"
        self.moves = []
        self.events = []
        self.outcome = outcome
        self.stepper = SimpleNamespace(get_name=lambda: "stepper_z",
                                       is_active_axis=lambda axis: axis == "z")
        self.rails = [None, None, SimpleNamespace(get_range=lambda: (-5., 305.))]
        self.mcu_probe = self
        self.multi = "OFF"

    def lookup_object(self, name):
        return self

    def get_kinematics(self):
        return self

    def get_steppers(self):
        return [self.stepper]

    def get_reactor(self):
        return SimpleNamespace(monotonic=lambda: 0)

    def get_last_move_time(self):
        return 0

    def get_status(self, now):
        return {"homed_axes": self.axes}

    def get_position(self):
        return self.position

    def set_position(self, position, homing_axes):
        self.axes = "xyz"
        self.position = position

    def note_z_not_homed(self):
        self.axes = "xy"

    def wait_moves(self):
        pass

    def probe_prepare(self, move):
        self.events.append("prepare")

    def probe_finish(self, move):
        self.events.append("finish")

    def home_start(self):
        pass

    def query_endstop(self, time):
        return self.outcome == "already"

    def home_wait(self, time):
        if self.outcome == "fault":
            raise RuntimeError("MCU communication timeout")
        return 1. if self.outcome == "contact" else 0.

    def invoke_shutdown(self, message):
        self.events.append("shutdown")


class GuardedMove:
    def __init__(self, printer, endstops):
        self.printer = printer
        self.endstop, name = endstops[0]
        assert name == "probe"

    def homing_move(self, target, speed, *, probe_pos, check_triggered):
        assert probe_pos and not check_triggered
        self.endstop.home_start()
        self.printer.moves.append((tuple(target), speed))
        if not self.endstop.home_wait(0):
            self.printer.position = target


class ClearanceTests(unittest.TestCase):
    def run_lift(self, motion, *, confirmed=True, lift=10., verified=10., stop=lambda: False):
        return raise_for_clearance(motion, GuardedMove, clearance_confirmed=confirmed,
                                   lift_mm=lift, verified_travel_mm=verified,
                                   stop_requested=stop)

    def test_open_probe_runs_only_five_guarded_segments(self):
        motion = Motion("open")
        self.assertEqual(self.run_lift(motion), "travel_limit")
        self.assertEqual(motion.moves, [((150., 150., z, 0.), 2.)
                                       for z in (303., 301., 299., 297., 295.)])
        self.assertEqual(motion.events, ["prepare", "finish"] * 5)
        self.assertEqual(motion.axes, "xy")

    def test_halfway_and_higher_lifts_stay_within_verified_travel(self):
        for lift in (150., 185.5):
            with self.subTest(lift=lift):
                motion = Motion("open")
                self.assertEqual(self.run_lift(motion, lift=lift, verified=190.),
                                 "travel_limit")
                self.assertEqual(motion.position[2], 305. - lift)
                previous = 305.
                for target, speed in motion.moves:
                    self.assertGreater(previous, target[2])
                    self.assertLessEqual(previous - target[2], 2.)
                    self.assertEqual(speed, 2.)
                    previous = target[2]
                self.assertEqual(motion.axes, "xy")

    def test_unverified_travel_is_refused_without_moving(self):
        motion = Motion("open")
        with self.assertRaisesRegex(ValueError, "exceeds verified"):
            self.run_lift(motion, lift=150., verified=149.)
        self.assertFalse(motion.moves)
        self.assertFalse(motion.events)

    def test_contact_releases_probe_without_another_move(self):
        motion = Motion("contact")
        self.assertEqual(self.run_lift(motion), "probe_contact")
        self.assertEqual(len(motion.moves), 1)
        self.assertEqual(motion.events, ["prepare", "finish"])
        self.assertEqual(motion.axes, "xy")

    def test_initial_probe_trigger_does_not_move(self):
        motion = Motion("already")
        self.assertEqual(self.run_lift(motion), "probe_already_triggered")
        self.assertFalse(motion.moves)
        self.assertEqual(motion.events, ["prepare", "finish"])
        self.assertEqual(motion.axes, "xy")

    def test_stop_is_observed_between_segments(self):
        motion = Motion("open")
        self.assertEqual(self.run_lift(motion, stop=lambda: bool(motion.moves)), "stopped")
        self.assertEqual(len(motion.moves), 1)
        self.assertEqual(motion.axes, "xy")

    def test_unconfirmed_or_unpositioned_xy_is_refused(self):
        motion = Motion("open")
        with self.assertRaises(ValueError):
            self.run_lift(motion, confirmed=False)
        motion.axes = ""
        with self.assertRaises(ValueError):
            self.run_lift(motion)
        self.assertFalse(motion.moves)
        self.assertFalse(motion.events)

    def test_mcu_fault_keeps_shutdown(self):
        motion = Motion("fault")
        with self.assertRaisesRegex(RuntimeError, "communication timeout"):
            self.run_lift(motion)
        self.assertEqual(motion.events, ["prepare", "finish", "shutdown"])
        self.assertEqual(motion.axes, "xy")


if __name__ == "__main__":
    unittest.main()
