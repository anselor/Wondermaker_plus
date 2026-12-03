# SPDX-License-Identifier: GPL-3.0-or-later
"""Identity of the motion code the G-code usage scan was checked against."""
import hashlib

try:
    from . import wmp_recovery_file_envelope
except ImportError:
    import wmp_recovery_file_envelope

class RecoveryClearance:
    def __init__(self, material):
        self.material = material

    def _recovery_file_effect_contract(self):
        # Installed-source identity, assuming the normal module-loading lifecycle.
        # This is not attestation against live monkeypatches or replaced bytecode.
        import sys
        now = self.material.printer.get_reactor().monotonic()
        settings = self.material.printer.lookup_object("configfile").get_status(now)["settings"]
        transforms = {}
        for name in ("gcode_move", "bed_mesh"):
            obj = self.material.printer.lookup_object(name)
            module = sys.modules[type(obj).__module__]
            path = module.__file__
            if path.endswith(".pyc"):
                path = path[:-1]
            transforms[name] = hashlib.sha256(self.material._recovery_read_bytes(path, 1024 * 1024)).hexdigest()
        return wmp_recovery_file_envelope.effect_contract(settings, transforms)

