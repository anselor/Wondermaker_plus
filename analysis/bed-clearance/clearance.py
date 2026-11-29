"""Offline entry point for the packaged lift implementation."""

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "klipper_extras"))
from wmp_recovery import raise_for_clearance
