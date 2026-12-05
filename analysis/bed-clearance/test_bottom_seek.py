import sys
import unittest
from pathlib import Path
from types import SimpleNamespace

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "klipper_extras"))
from wmp_recovery import BottomSwitchMissed, BottomZ


class CommandError(Exception):
    pass


class HomingMove:
    def __init__(self, printer, wait):
        self.printer = printer
        self.endstops = [(SimpleNamespace(home_wait=wait), "z")]
        self.stepper_positions = []

    def homing_move(self, position, speed, probe_pos, triggered, check_triggered):
        result = self.endstops[0][0].home_wait(1.)
        if not result and check_triggered:
            raise CommandError("required switch did not trigger")
        return position


class Native:
    def cmd_G28(self, unused):
        return HomingMove(self.printer, self.wait).homing_move([], 1., False, True, True)


class BottomSeekTests(unittest.TestCase):
    def setUp(self):
        self.owner = BottomZ.__new__(BottomZ)
        self.owner.active = True
        self.owner.printer = SimpleNamespace(command_error=CommandError)
        self.native = Native()
        self.native.printer = self.owner.printer

    def test_completed_miss_is_distinct_only_when_opted_in(self):
        self.native.wait = lambda when: 0.
        for enabled, error in ((False, CommandError), (True, BottomSwitchMissed)):
            with self.owner._native_bottom_reference(self.native, allow_missed=enabled):
                with self.assertRaises(error):
                    self.native.cmd_G28(None)
        self.assertIs(type(HomingMove(self.owner.printer, self.native.wait)), HomingMove)

    def test_success_and_timeout(self):
        self.native.wait = lambda when: 1.
        with self.owner._native_bottom_reference(self.native, allow_missed=True):
            self.assertEqual(self.native.cmd_G28(None), [])

        def timeout(when):
            raise CommandError("communication timeout")

        self.native.wait = timeout
        with self.owner._native_bottom_reference(self.native, allow_missed=True):
            with self.assertRaisesRegex(CommandError, "communication timeout"):
                self.native.cmd_G28(None)


if __name__ == "__main__":
    unittest.main()
