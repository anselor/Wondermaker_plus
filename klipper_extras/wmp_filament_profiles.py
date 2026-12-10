# SPDX-License-Identifier: GPL-3.0-or-later
"""Standalone filament profile storage. No printer commands or motion ownership."""
import configparser
import copy
import hashlib
import json
import math
import re

try:
    from .wmp_persistence import atomic_write
    from .wmp_filament_types import MATERIALS, material_name
except ImportError:
    from wmp_persistence import atomic_write
    from wmp_filament_types import MATERIALS, material_name


# Colours are "#RRGGBB" (opaque) or "#RRGGBBAA". An alpha of FF is opaque and is
# stored as "#RRGGBB"; any other alpha is kept. 80 is translucent, 00 is clear
# (openACE "transparent"). The case of the digits is kept as given.
COLOUR = re.compile(r"#[0-9a-fA-F]{6}(?:[0-9a-fA-F]{2})?")
TRANSLUCENT_ALPHA = "80"
CLEAR_ALPHA = "00"
# openACE alpha contract (2026-12-09): color_rgba "#RRGGBBAA" beside color
# "#RRGGBB" and transparent (alpha 00); "" is unknown. Read when present.
OPENACE_FULL_COLOUR_KEYS = ("color_rgba",)


def normalise_colour(value):
    if not isinstance(value, str) or not COLOUR.fullmatch(value):
        raise ValueError("Color must be #RRGGBB or #RRGGBBAA")
    return value[:7] if len(value) == 9 and value[7:].upper() == "FF" else value


def colour_alpha(value):
    value = normalise_colour(value)
    return int(value[7:], 16) if len(value) == 9 else 255


def rgb_part(value):
    return normalise_colour(value)[:7]


def metadata_colour(value):
    """COLOR=RRGGBB or RRGGBBAA without '#' (SET_COLOR), upper case."""
    if not isinstance(value, str) or not re.fullmatch(r"[0-9a-fA-F]{6}(?:[0-9a-fA-F]{2})?", value):
        raise ValueError("COLOR must be six or eight hex digits without #")
    return normalise_colour("#" + value.upper())


def openace_colour(identity):
    """An openACE identity's colour as "#RRGGBB[AA]", or None when it has none.

    The full-colour field wins when present and readable; otherwise "color"
    with transparent true is alpha 00 (openACE COLOR-01)."""
    for key in OPENACE_FULL_COLOUR_KEYS:
        value = identity.get(key)
        if isinstance(value, str) and value:
            try:
                return normalise_colour("#" + value.lstrip("#"))
            except ValueError:
                pass
    value = identity.get("color")
    if not isinstance(value, str) or not value:
        return None
    colour = normalise_colour("#" + value.lstrip("#"))
    if identity.get("transparent") is True:
        colour = colour[:7] + CLEAR_ALPHA
    return colour


def migrate_identity(identity):
    """A saved Translucent filament is Standard with alpha 80 (WM-68)."""
    if not isinstance(identity, dict) or identity.get("appearance") != "translucent":
        return identity
    identity = dict(identity, appearance="standard")
    colour = identity.get("color")
    if isinstance(colour, str) and COLOUR.fullmatch(colour) and colour_alpha(colour) == 255:
        identity["color"] = colour[:7] + TRANSLUCENT_ALPHA
    return identity


def validate_identity(identity):
    if not isinstance(identity, dict) or (not {"brand", "material", "color"}.issubset(identity) or set(identity) - {"brand", "material", "color", "additional_colors", "appearance", "nozzle_temp", "nozzle_temp_min", "nozzle_temp_max", "bed_temp"}):
        raise ValueError("Filament needs brand, material and color")
    if identity.get("appearance", "standard") not in ("standard", "translucent", "gradient", "co-extrusion"):
        raise ValueError("Invalid filament appearance")
    for key in ("nozzle_temp", "nozzle_temp_min", "nozzle_temp_max", "bed_temp"):
        if key in identity and (type(identity[key]) not in (int, float) or not math.isfinite(identity[key]) or not 0 <= identity[key] <= (150 if key == "bed_temp" else 350)):
            raise ValueError("Invalid filament temperature")
    if identity.get("nozzle_temp_min", 0) > identity.get("nozzle_temp_max", 350):
        raise ValueError("Filament temperature minimum exceeds maximum")
    for field in ("brand", "material"):
        value = identity[field]
        if not isinstance(value, str) or not value.strip() or len(value) > 64 or any(ord(c) < 32 for c in value):
            raise ValueError("Invalid filament " + field)
    normalise_colour(identity["color"])
    validate_colors(identity)


# "color" is the primary colour; "additional_colors" lists the others, in order
# (contract agreed with openACE 2026-11-29).
MAX_COLOURS = {"gradient": 5, "co-extrusion": 3, "standard": 1, "translucent": 1}


def prepare_identity_write(identity, previous):
    """Apply the write rules: Standard/Translucent clear the extra colours; an
    omitted additional_colors keeps the saved ones."""
    if not isinstance(identity, dict):
        return identity
    identity = dict(migrate_identity(identity))
    for key in ("color",):
        if isinstance(identity.get(key), str) and COLOUR.fullmatch(identity[key]):
            identity[key] = normalise_colour(identity[key])
    if isinstance(identity.get("additional_colors"), list):
        identity["additional_colors"] = [normalise_colour(c) if isinstance(c, str) and COLOUR.fullmatch(c) else c
                                         for c in identity["additional_colors"]]
    appearance = identity.get("appearance", "standard")
    if isinstance(appearance, str) and MAX_COLOURS.get(appearance) == 1:
        identity.pop("additional_colors", None)
    elif ("additional_colors" not in identity and isinstance(previous, dict)
          and "additional_colors" in previous):
        identity["additional_colors"] = copy.deepcopy(previous["additional_colors"])
    return identity


def validate_colors(identity):
    extra = identity.get("additional_colors", [])
    if not isinstance(extra, list) or any(not isinstance(c, str) or not COLOUR.fullmatch(c) for c in extra):
        raise ValueError("Extra filament colours must be a list of #RRGGBB or #RRGGBBAA values")
    appearance = identity.get("appearance", "standard")
    limit = MAX_COLOURS[appearance]
    if 1 + len(extra) > limit:
        raise ValueError("A %s filament has one colour." % appearance if limit == 1 else
                         "A %s filament can have at most %d colours." % (appearance, limit))


def read_legacy(path, read_variables):
    """Project stock logical slots onto unambiguous physical heads."""
    if not path:
        return {}
    try:
        with open(path, encoding="utf-8") as stream:
            text = stream.read(65537)
    except FileNotFoundError:
        return {}
    if len(text) > 65536:
        raise ValueError("Stock filament settings file is too large")
    ini = configparser.ConfigParser(interpolation=None)
    try:
        ini.read_string(text)
    except configparser.Error as error:
        raise ValueError("Invalid stock filament settings: " + str(error))
    if not ini.has_section("slot"):
        return {}
    variables = read_variables()
    colours = ("#ffffff", "#e7ceb5", "#714623", "#97999b", "#0c0809", "#49c5b1",
               "#009cde", "#03257e", "#00b140", "#265b31", "#fce300", "#fe5000",
               "#f5b6cd", "#e10098", "#cd001a", "#5f249f")
    custom_colours = {}
    section = ""
    for line in text.splitlines():
        line = line.strip()
        if line.startswith("[") and line.endswith("]"):
            section = line[1:-1].strip().lower()
        match = re.fullmatch(r";\s*orca-color([0-3])\s*=\s*(#[0-9a-fA-F]{6})", line)
        if section == "slot" and match:
            custom_colours[int(match[1])] = match[2]
    profiles, ambiguous = {}, set()
    for slot in range(4):
        head = variables.get("box_modify_t%d" % slot, slot)
        if type(head) is not int or not 0 <= head < 4:
            continue
        key = "h%d" % head
        try:
            material = ini.getint("slot", "material%d" % slot)
            colour = ini.getint("slot", "color%d" % slot)
        except (ValueError, configparser.Error):
            continue
        rgb = custom_colours.get(slot, colours[colour] if 0 <= colour < len(colours) else None)
        if not 0 <= material < len(MATERIALS) or rgb is None:
            continue
        identity = {"brand": "Generic", "material": material_name(material), "color": rgb}
        if key in profiles and profiles[key] != identity:
            ambiguous.add(key)
        profiles[key] = identity
    return {key: value for key, value in profiles.items() if key not in ambiguous}


class ProfileStore:
    def __init__(self, path):
        self.path = path
        self.raw = {}
        self.errors = {}

    def read(self, legacy, validate):
        try:
            with open(self.path, "r", encoding="utf-8") as stream:
                text = stream.read(16385)
            if len(text) > 16384:
                raise ValueError("Filament settings file is too large")
        except FileNotFoundError:
            text = None
        legacy = legacy() if text is None else None
        cache_key = (text, legacy)
        # Read every time: external edits must invalidate admission revisions,
        # including same-size edits with unchanged timestamps. Cache only the
        # validation/serialization work, never the file or mutable caller data.
        cached = getattr(self, "_cache", None)
        if cached is not None and cached[0] == cache_key:
            self.raw = copy.deepcopy(cached[3])
            self.errors = copy.deepcopy(cached[4])
            return copy.deepcopy(cached[1]), cached[2]
        raw = legacy or {}
        if text is not None:
            raw = json.loads(text)
            if not isinstance(raw, dict):
                raise ValueError("Invalid filament settings file")
        profiles, errors = {}, {}
        for head, identity in raw.items():
            try:
                if head not in ("h0", "h1", "h2", "h3"):
                    raise ValueError("Invalid physical head in settings")
                identity = migrate_identity(identity)
                validate(identity)
            except ValueError as error:
                errors[head] = "%s: %s (entry preserved)" % (head, error)
            else:
                profiles[head] = identity
        # Bind Save to every entry, including unreadable entries. An unrelated
        # save must preserve those entries instead of silently dropping them.
        revision = hashlib.sha256(json.dumps(raw, sort_keys=True,
                                            ensure_ascii=True).encode()).hexdigest()
        self.raw = copy.deepcopy(raw)
        self.errors = errors
        self._cache = (copy.deepcopy(cache_key), copy.deepcopy(profiles), revision,
                                copy.deepcopy(raw), copy.deepcopy(errors))
        return profiles, revision


    def write(self, profiles):
        payload = json.dumps(profiles, sort_keys=True, ensure_ascii=True) + "\n"
        atomic_write(self.path, payload, ".wmp-filaments-")
