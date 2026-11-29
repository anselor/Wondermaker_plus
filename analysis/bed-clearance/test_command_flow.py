import unittest
from types import SimpleNamespace

from test_clearance import GuardedMove as HomingMove, Motion
from wmp_recovery import BottomZ


class CommandError(Exception):
    pass


class Request:
    error = CommandError

    def __init__(self, **values):
        self.values = values
        self.response = None

    def get(self, key, fallback=None):
        return self.values.get(key, fallback)

    get_str = get

    def get_int(self, key, minval=0):
        return self.values[key]

    def get_float(self, key, minval=0):
        value = self.values[key]
        if value < minval:
            raise self.error("Insufficient confirmed travel")
        return value

    def send(self, response):
        self.response = response


class NativeHoming:
    def cmd_G28(self, command):
        return HomingMove


class CommandMotion(Motion):
    def lookup_object(self, name):
        return NativeHoming() if name == "homing" else self

    def manual_move(self, coordinates, speed):
        self.position[:2] = coordinates[:2]


class CommandFlowTests(unittest.TestCase):
    def test_lift_consumes_review_and_stop_is_bound_to_the_active_lift(self):
        motion = CommandMotion("open")
        owner = BottomZ.__new__(BottomZ)
        owner.printer = motion
        owner.clearance = dict(ticket="review", sequence=0, state="blocked",
                               raised_mm=0., target_mm=0.)
        owner._clearance_position = lambda require_xy=True: (motion, (140., 135.))
        stop = Request(ticket="review", sequence=1)
        home_wait = motion.home_wait

        def stop_after_first_segment(when):
            owner.handle_clearance_stop(stop)
            return home_wait(when)

        motion.home_wait = stop_after_first_segment
        lift = Request(TICKET="review", SEQUENCE=0, CONFIRM="1", CLEAR_MM=150.)
        owner.cmd_raise_clearance(lift)
        self.assertEqual(stop.response["state"], "stopping")
        self.assertEqual(owner.clearance["raised_mm"], 2.)
        self.assertEqual(owner.clearance["state"], "clear")
        self.assertEqual(motion.moves, [((140., 135., 303., 0.), 2.)])
        self.assertEqual(motion.axes, "xy")
        with self.assertRaisesRegex(CommandError, "Review"):
            owner.cmd_raise_clearance(lift)
        owner.clearance.update(sequence=2, state="raising")
        owner.clearance_stop = False
        with self.assertRaisesRegex(CommandError, "no longer active"):
            owner.handle_clearance_stop(stop)
        self.assertFalse(owner.clearance_stop)

    def test_platform_stall_reviews_first_25_mm_then_the_rest(self):
        motion = CommandMotion("open")
        owner = BottomZ.__new__(BottomZ)
        owner.printer = motion
        owner.clearance = dict(ticket="review", sequence=0, state="blocked",
                               origin="platform_stall", raised_mm=0., target_mm=0.)
        owner._clearance_position = lambda require_xy=True: (motion, (140., 135.))
        owner.cmd_raise_clearance(Request(TICKET="review", SEQUENCE=0, CONFIRM="1",
                                          CLEAR_MM=25.))
        self.assertEqual(owner.clearance["raised_mm"], 25.)
        self.assertEqual(len(motion.moves), 13)
        owner.cmd_raise_clearance(Request(TICKET="review", SEQUENCE=1, CONFIRM="1",
                                          CLEAR_MM=125.))
        self.assertEqual(owner.clearance["raised_mm"], 150.)


if __name__ == "__main__":
    unittest.main()
