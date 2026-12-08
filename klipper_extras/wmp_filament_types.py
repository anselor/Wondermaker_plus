# SPDX-License-Identifier: GPL-3.0-or-later
"""Material identities, stock slot parsing and filament transition policy."""
import math
import re

# Where WM+ purges: save_variables purge_position [x, y]. The stock purge spot
# is off the bed's left edge; changing it moves every WM+ purge and the
# filament-service park with it.
DEFAULT_PURGE_POSITION = (-13.0, 80.0)


def saved_purge_position(variables):
    """Return the purge spot (x, y) from saved variables, or the default."""
    value = variables.get("purge_position", DEFAULT_PURGE_POSITION) if isinstance(variables, dict) else None
    if (not isinstance(value, (list, tuple)) or len(value) != 2
            or any(type(v) not in (int, float) or not math.isfinite(v) for v in value)):
        raise ValueError("purge_position must be [x, y] in millimetres, for example [-13.0, 80.0]")
    return [float(value[0]), float(value[1])]


# Moves to the purge spot never run sideways through the dock lane. From
# behind save_variables dock_lane_y they first move forward to it, X unchanged.
DEFAULT_DOCK_LANE_Y = 260.0


def saved_dock_lane_y(variables, y_min=None, y_max=None):
    """The lane Y: a finite number (not a bool), within Y travel when given."""
    value = variables.get("dock_lane_y", DEFAULT_DOCK_LANE_Y) if isinstance(variables, dict) else None
    if type(value) not in (int, float) or not math.isfinite(value):
        raise ValueError("dock_lane_y must be a Y position in millimetres, for example 260")
    if y_min is not None and y_max is not None and not y_min <= value <= y_max:
        raise ValueError("dock_lane_y must be within the Y travel (%g to %g mm)" % (y_min, y_max))
    return float(value)


def purge_route(start, target, lane):
    """XY waypoints from start to target: leave the dock lane along Y, then X, then Y."""
    x, y = float(start[0]), float(start[1])
    points = []
    def go(point):
        if not points or points[-1] != point:
            points.append(point)
    if y > lane:
        go([x, lane])
        y = lane
    go([float(target[0]), y])
    go([float(target[0]), float(target[1])])
    return points


# Material table hardcoded in the touchscreen binary (client 1.1.04,
# `materials_str` + `fila_extrude_temp`, recovered with Ghidra).
MATERIALS = [
    ("PLA", 220), ("PLA Silk", 220), ("ABS", 250), ("PETG", 250),
    ("PLA Matte", 220), ("PLA Metal", 220), ("ABS Matte", 250),
    ("PETG Matte", 250), ("PVA", 220), ("TPE", 230), ("Marble", 220),
    ("HIPS", 250), ("TPU", 230), ("PET", 300), ("Wood", 220), ("ASA", 260),
    ("PA", 260), ("PC", 270),
    # WM+ additions. Append to preserve stock numeric material indices.
    # Starting service temperatures; spool-specific settings can override loading.
    ("PCTG", 260), ("PA6", 260), ("PA12", 260), ("PP", 240),
]
# Generic starting ranges, not certification for a brand/formulation. Provenance:
# OrcaSlicer e23af6d7b075ab6e317485551c7cbee33d1b4c4b, BBL fdm_filament_*
# presets (PLA inherits common). See docs/ui/standalone-filament-management.md.
GENERIC_NOZZLE_RANGES = {
    "PLA": (190, 240), "PLA SILK": (190, 240), "PLA MATTE": (190, 240),
    "PLA METAL": (190, 240), "ABS": (240, 280), "ABS MATTE": (240, 280),
    "ASA": (240, 280), "PETG": (220, 260), "PETG MATTE": (220, 260),
    "PCTG": (220, 260), "TPU": (200, 250), "PVA": (190, 240),
    "HIPS": (220, 270), "PA": (260, 300), "PA6": (260, 300),
    "PA12": (260, 300), "PC": (260, 290), "PP": (220, 250),
}
SLOTS = 4
DEFAULT_INI = "~/printer_data/config/tmt1.ini"


def parse_slot_materials(text):
    """Return {slot: material_index} from the `[slot]` section of tmt1.ini.

    Tolerant of comments (`;`/`#`), blank lines and unknown keys. Slots that
    are missing or unparsable are omitted.
    """
    result = {}
    section = None
    for raw in text.splitlines():
        line = raw.strip()
        if not line or line[0] in ";#":
            continue
        if line.startswith("[") and line.endswith("]"):
            section = line[1:-1].strip().lower()
            continue
        if section != "slot" or "=" not in line:
            continue
        key, _, value = line.partition("=")
        key = key.strip().lower()
        if not key.startswith("material"):
            continue
        try:
            slot = int(key[len("material"):])
            result[slot] = int(value.strip())
        except ValueError:
            continue
    return result


def material_name(index):
    if 0 <= index < len(MATERIALS):
        return MATERIALS[index][0]
    return "Unknown"


def material_temp(index):
    if 0 <= index < len(MATERIALS):
        return MATERIALS[index][1]
    return 0


def material_temperature_range(identity):
    """Use generic swap ranges; spool printing bounds are fallback only."""
    material = identity["material"].upper()
    fallback = GENERIC_NOZZLE_RANGES.get(material) or GENERIC_NOZZLE_RANGES.get(material_family(identity))
    if fallback is not None:
        return fallback[0], fallback[1], "generic"
    if fallback is None:
        recipe = dict((name.upper(), temp) for name, temp in MATERIALS).get(material)
        if recipe is not None:
            fallback = (recipe, recipe)
    low, high = identity.get("nozzle_temp_min", 0), identity.get("nozzle_temp_max", 0)
    explicit = bool(low and high)
    if fallback is not None:
        low, high = low or fallback[0], high or fallback[1]
    if not (0 < low <= high):
        raise ValueError("Set a valid nozzle temperature range for " + identity["material"])
    return low, high, "spool" if explicit else "generic" if material in GENERIC_NOZZLE_RANGES else "recipe-only"


def material_family(identity):
    """Group finish/filler variants without conflating distinct polymers."""
    name = str(identity.get("material", "")).strip().upper()
    if name in ("MATTE PLA", "PLA+"):
        return "PLA"
    return re.split(r"[\s-]+", name, maxsplit=1)[0]


def purge_base_type(identity):
    """The material test of openACE purge-rule v2 (PURGE-04): upper case, split
    on whitespace and '+', first word; empty or "Unknown" is no material."""
    name = (identity or {}).get("material")
    words = name.upper().replace("+", " ").split() if isinstance(name, str) else []
    return None if not words or words[0] == "UNKNOWN" else words[0]


def cross_family_purge(identity, previous):
    # Same test as openACE so hand-fed and openACE loads purge alike. Unknown
    # residue cannot establish that a same-material purge is sufficient.
    incoming = purge_base_type(identity)
    if not incoming or not previous or previous.get("unknown_residue"):
        return True
    residual = previous.get("materials", [])
    return not residual or any(purge_base_type(old) != incoming for old in residual)


def transition_temperature(identity, previous, default_target):
    """Return a target and explanation without inventing missing spool limits."""
    if previous is None:
        return default_target, "Previous nozzle material is unknown; using the incoming filament temperature."
    residual = previous["materials"]
    unknown_note = " Additional previous residue is unknown." if previous.get("unknown_residue") else ""
    # A same-material/color-only reload retains its normal service temperature.
    thermal_keys = ("material", "nozzle_temp", "nozzle_temp_min", "nozzle_temp_max")
    if all(all(old.get(k) == identity.get(k) for k in thermal_keys) for old in residual):
        return default_target, unknown_note.strip()
    ranges = []
    range_sources = set()
    for item in [identity] + residual:
        low, high, source = material_temperature_range(item)
        range_sources.add(source)
        ranges.append((low, high))
    low, high = max(r[0] for r in ranges), min(r[1] for r in ranges)
    if low > high:
        # No shared range: heat enough to melt the previous material too;
        # the cross-material purge then clears it.
        target = max(default_target, max(r[0] for r in ranges[1:]))
        return target, ("Previous material needs a different temperature; loading at %g C with a longer purge."
                        % target) + unknown_note
    recipes = dict((name.upper(), temp) for name, temp in MATERIALS)
    old_targets = [item.get("nozzle_temp") or recipes.get(item["material"].upper()) for item in residual]
    if any(t is None for t in old_targets):
        target = low  # Residue's required lower bound, not an invented incoming default.
    elif all(t is not None and t > default_target for t in old_targets):
        target = high  # Cooler incoming material: use the upper shared limit.
    elif all(t is not None and t < default_target for t in old_targets):
        target = low   # Hotter incoming material: use the lower shared limit.
    else:
        target = min(high, max(low, default_target))
    defaults_note = " Uses generic material ranges." if "generic" in range_sources else ""
    if "recipe-only" in range_sources:
        defaults_note += " A material has only a service-temperature default."
    return target, ("Material transition: %g C within the shared %g–%g C range." % (target, low, high)) + defaults_note + unknown_note




# Cool-down purge after a hotter, unrelated residue (owner spec 2026-11-30):
# purge at the hot start, then set the new material's top temperature and keep
# extruding small chunks until the nozzle is near it, then finish there.
COOL_DOWN_PURGE = {'hot_mm': 45., 'chunk_mm': 5., 'feedrate': 180., 'within': 5.,
                   'max_mm': 100., 'final_mm': 18.}


def material_transition(identity, previous, default_target):
    """Load temperature and optional cool-down purge for the nozzle's residue.

    Same family or unknown history: transition_temperature, unchanged.
    Different family with overlapping ranges: the middle of the overlap.
    No overlap: start at the hotter material's lowest temperature; when that is
    above the new material's range, cool to its highest while purging.
    """
    if previous is None or not cross_family_purge(identity, previous) or not previous.get("materials"):
        target, note = transition_temperature(identity, previous, default_target)
        return {"target": target, "note": note, "ramp": None}
    try:
        new_low, new_high, _ = material_temperature_range(identity)
        old = [material_temperature_range(item)[:2] for item in previous["materials"]]
    except (KeyError, ValueError):
        target, note = transition_temperature(identity, previous, default_target)
        return {"target": target, "note": note, "ramp": None}
    unknown_note = " Additional previous residue is unknown." if previous.get("unknown_residue") else ""
    names = ", ".join(sorted({str(item.get("material", "")) for item in previous["materials"]}))
    low = max([new_low] + [r[0] for r in old])
    high = min([new_high] + [r[1] for r in old])
    if low <= high:
        target = int(round((low + high) / 2.))
        return {"target": target, "ramp": None,
                "note": "Changing from %s: loading at %g C, the middle of the shared %g–%g C range."
                        % (names, target, low, high) + unknown_note}
    if low <= new_high:
        # The incoming material is the hotter one: its own lowest temperature
        # also melts the old residue.
        return {"target": low, "ramp": None,
                "note": "Changing from %s: loading at %g C." % (names, low) + unknown_note}
    ramp = dict(COOL_DOWN_PURGE, to=new_high)
    return {"target": low, "ramp": ramp,
            "note": ("Changing from %s: purging at %g C, then cooling to %g C while still purging."
                     % (names, low, new_high)) + unknown_note}


class FilamentCancelled(Exception):
    pass
