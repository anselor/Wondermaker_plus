# SPDX-License-Identifier: GPL-3.0-or-later
"""Where power-loss recovery runtime files are read from.

Discard deletes the saved checkpoint; no archive or retirement receipt is kept.
"""
import os


def runtime_evidence_path(legacy, runtime):
    """Read the runtime copy when it exists, otherwise the older location."""
    try:
        os.lstat(runtime)
    except FileNotFoundError:
        return legacy
    return runtime
