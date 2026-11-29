import unittest

from recovery import BottomOutcome, Recovery, bottom_outcome


class RecoveryTests(unittest.TestCase):
    def test_missed_switch_is_distinct_from_fault(self):
        self.assertIs(bottom_outcome(move_clean=True, wait_result=0.),
                      BottomOutcome.MISSED)
        self.assertIs(bottom_outcome(move_clean=True, wait_result=2.),
                      BottomOutcome.HOMED)
        for result in (None, True, -1., float("nan")):
            self.assertIs(bottom_outcome(move_clean=True, wait_result=result),
                          BottomOutcome.FAULT)
        self.assertIs(bottom_outcome(move_clean=False, wait_result=0.),
                      BottomOutcome.FAULT)

    def test_lift_more_and_home(self):
        lifts = []
        homes = []

        def lift(**args):
            lifts.append(args["lift_mm"])
            args["report_progress"](args["lift_mm"])
            self.assertEqual(flow.view()["actions"], ("STOP",))
            return "travel_limit"

        def home():
            homes.append(True)
            self.assertEqual(flow.view()["state"], "homing")
            return BottomOutcome.HOMED

        flow = Recovery(lambda: 190., lift, home)
        flow.bottom_finished(BottomOutcome.MISSED)
        self.assertEqual(flow.view()["actions"], ("RAISE BED", "CLOSE"))
        flow.action("RAISE BED")
        self.assertEqual(lifts, [])
        flow.action("START LIFT")
        self.assertEqual(flow.view()["raised_mm"], 150.)
        self.assertEqual(flow.view()["actions"], ("RAISE MORE", "HOME Z"))
        flow.action("RAISE MORE")
        flow.action("START LIFT")
        self.assertEqual(lifts, [150., 25.])
        self.assertEqual(flow.view()["raised_mm"], 175.)
        flow.action("HOME Z")
        self.assertEqual(homes, [True])
        self.assertEqual(flow.view()["state"], "idle")

    def test_stop_and_contact(self):
        def stopped(**args):
            args["report_progress"](2.)
            flow.action("STOP")
            self.assertTrue(args["stop_requested"]())
            self.assertEqual(flow.view()["state"], "stopping")
            return "stopped"

        def contact(**args):
            return "probe_contact"

        for lift, state in ((stopped, "clear"), (contact, "contact")):
            flow = Recovery(lambda: 150., lift, self.fail)
            flow.bottom_finished(BottomOutcome.MISSED)
            flow.action("RAISE BED")
            flow.action("START LIFT")
            self.assertEqual(flow.view()["state"], state)
            if state == "contact":
                self.assertEqual(flow.view()["actions"], ("HOME Z",))

    def test_missing_clearance_and_fault_disable_lift(self):
        flow = Recovery(lambda: 149., self.fail, self.fail)
        flow.bottom_finished(BottomOutcome.MISSED)
        flow.action("RAISE BED")
        flow.action("START LIFT")
        self.assertEqual(flow.view()["state"], "unavailable")
        flow.action("BACK")
        self.assertEqual(flow.view()["state"], "blocked")
        flow.action("CLOSE")
        flow.bottom_finished(BottomOutcome.FAULT)
        self.assertEqual(flow.view()["actions"], ())


if __name__ == "__main__":
    unittest.main()
