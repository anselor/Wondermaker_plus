import tempfile
import unittest
from pathlib import Path
from types import SimpleNamespace

import clearance  # Adds the packaged Klipper helpers to the test path.
from wmp_recovery import BottomZ


class Printer:
    def __init__(self, directory, state="standby"):
        self.args = dict(config_file=str(Path(directory) / "printer.cfg"),
                         start_reason="startup")
        self.message = BottomZ.PLATFORM_STALL
        self.objects = {
            "wm_material": object(),
            "print_stats": SimpleNamespace(get_status=lambda now: {"state": state}),
            "pause_resume": SimpleNamespace(get_status=lambda now: {"is_paused": False}),
        }

    def get_state_message(self):
        return self.message, "shutdown"

    def get_reactor(self):
        return SimpleNamespace(monotonic=lambda: 0.)

    def lookup_object(self, name, default=None):
        return self.objects.get(name, default)

    def get_start_args(self):
        return self.args


def recovery(printer):
    owner = BottomZ.__new__(BottomZ)
    owner.printer = printer
    owner.platform_stall_pending = False
    owner.clearance = {}
    return owner


class PlatformStallTests(unittest.TestCase):
    def test_exact_idle_stall_offers_one_fresh_lift_after_firmware_restart(self):
        with tempfile.TemporaryDirectory() as directory:
            printer = Printer(directory)
            printer.message += "\nFirmware diagnostic details"
            owner = recovery(printer)
            owner._handle_shutdown()
            self.assertTrue(owner.platform_stall_pending)
            path = Path(owner._platform_stall_path())
            self.assertFalse(path.exists())
            owner._save_platform_stall()
            self.assertTrue(path.exists())
            printer.args["start_reason"] = "firmware_restart"
            after_restart = recovery(printer)
            after_restart._restore_platform_stall()
            self.assertEqual(after_restart.clearance["state"], "blocked")
            self.assertEqual(after_restart.clearance["origin"], "platform_stall")
            self.assertEqual(after_restart.clearance["raised_mm"], 0.)
            self.assertFalse(path.exists())
            later = recovery(printer)
            later._restore_platform_stall()
            self.assertFalse(later.clearance)

    def test_unrelated_fault_active_print_and_openace_are_excluded(self):
        with tempfile.TemporaryDirectory() as directory:
            for state, message, openace in (
                ("standby", "MCU communication error", False),
                ("printing", BottomZ.PLATFORM_STALL, False),
                ("standby", BottomZ.PLATFORM_STALL, True),
            ):
                printer = Printer(directory, state)
                printer.message = message
                if openace:
                    printer.objects["openace"] = object()
                owner = recovery(printer)
                owner._handle_shutdown()
                owner._save_platform_stall()
                self.assertFalse(owner.platform_stall_pending)
                self.assertFalse(Path(owner._platform_stall_path()).exists())

    def test_normal_start_discards_the_hint(self):
        with tempfile.TemporaryDirectory() as directory:
            printer = Printer(directory)
            owner = recovery(printer)
            owner._handle_shutdown()
            owner._save_platform_stall()
            owner._restore_platform_stall()
            self.assertFalse(owner.clearance)
            self.assertFalse(Path(owner._platform_stall_path()).exists())


if __name__ == "__main__":
    unittest.main()
