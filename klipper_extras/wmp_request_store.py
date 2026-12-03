# SPDX-License-Identifier: GPL-3.0-or-later
"""Atomic local request storage; operation policy stays with its caller."""
import json
import os
import tempfile


def write_json(path, payload):
    parent = os.path.dirname(path)
    fd, temporary = tempfile.mkstemp(prefix='.wmp-request-', dir=parent)
    try:
        with os.fdopen(fd, 'w') as stream:
            json.dump(payload, stream, sort_keys=True, allow_nan=False)
            stream.flush()
            os.fsync(stream.fileno())
        os.replace(temporary, path)
        directory = os.open(parent, os.O_RDONLY)
        try:
            os.fsync(directory)
        finally:
            os.close(directory)
    finally:
        if os.path.exists(temporary):
            os.unlink(temporary)
