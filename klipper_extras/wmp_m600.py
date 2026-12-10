# SPDX-License-Identifier: GPL-3.0-or-later
"""Standalone M600 for hand-fed heads.

M600 pauses the print through WM PAUSE and says which head needs a filament
change. Load and Unload on the paused screen then act on that head as it is,
and Resume stays a separate step. A versioned M600 (``M600 V1 P<id> F<id>``)
names the slicer's replacement filament from the file's OPENACE_MANUAL_V1
header; a different selection only adds a warning line to the Load plan.

When openACE or AFC is installed, they own M600 and this module stays out.
"""
import json
import os
import re
import stat


def install(material):
    printer = material.printer
    if any(printer.lookup_object(owner, None) is not None for owner in ("openace", "AFC")):
        return
    gcode = printer.lookup_object("gcode")
    handlers = getattr(gcode, "ready_gcode_handlers", None)
    if handlers is not None and "M600" not in handlers:
        gcode.register_command("M600", lambda gcmd: cmd_M600(material, gcmd),
                               desc="Pause for a hand-fed filament change")


def cmd_M600(material, gcmd):
    printer = material.printer
    sd = printer.lookup_object("virtual_sdcard", None)
    now = printer.get_reactor().monotonic()
    current = getattr(sd, "current_file", None)
    if (sd is None or not sd.is_active() or current is None or current.closed
            or printer.lookup_object("print_stats").get_status(now).get("state") != "printing"
            or printer.lookup_object("pause_resume").get_status(now).get("is_paused")):
        raise gcmd.error("M600 only works while a print is running.")
    params = gcmd.get_command_parameters()
    declared, note = None, ""
    if "V" in params:
        try:
            if not sd.is_cmd_from_sd():
                raise ValueError("A versioned M600 must come from the print file")
            declared = read_declared_target(current, params)
        except (ValueError, OSError, TypeError, RecursionError) as error:
            note = "Slicer filament not read: %s." % str(error).rstrip(".")
    printer.lookup_object("gcode").run_script_from_command("PAUSE")
    origin = getattr(material, "_pause_origin", None)
    if not origin or origin.get("file") is not current:
        gcmd.respond_info("Print paused for a filament change.")
        return
    head = int(origin["head"][1:])
    if declared is not None and origin["recipe"]["mapping"][declared["file_tool"]] != head:
        declared, note = None, "Slicer filament not read: its tool is not mapped to Head %d." % (head + 1)
    origin.update(filament_change=True, declared_filament=declared, declaration_note=note)
    parts = ["Filament change for Head %d." % (head + 1)]
    if declared is not None:
        parts.append("The slicer expects %s." % describe(declared))
    if note:
        parts.append(note)
    parts.append("Load the new filament, then press Resume.")
    gcmd.respond_info(" ".join(parts))


def describe(filament):
    text = "%s %s" % (filament["material"], filament["color"])
    return text + (" (%s)" % filament["name"] if filament.get("name") else "")


def opaque(colour):
    """#RRGGBBFF and #RRGGBB are the same colour."""
    return colour[:7] if len(colour) == 9 and colour[7:].upper() == "FF" else colour


def load_warning(origin, key, identity):
    """Warning line for a Load on the M600 head when the slicer named another filament."""
    declared = (origin or {}).get("declared_filament")
    if not declared or origin.get("head") != key:
        return ""
    same_material = (" ".join(declared["material"].upper().split())
                     == " ".join(str(identity.get("material", "")).upper().split()))
    same_color = opaque(declared["color"]).casefold() == opaque(str(identity.get("color", ""))).casefold()
    if same_material and same_color:
        return ""
    selected = ("%s %s" % (identity.get("material", ""), identity.get("color", ""))).strip()
    return ("Slicer filament is %s %s; the selected filament is %s. "
            "The print continues with the selected filament."
            % (declared["material"], declared["color"], selected or "unknown"))


def read_declared_target(stream, params):
    """Read the bounded OPENACE_MANUAL_V1 header without moving the SD stream cursor."""
    if (params.get("V") != "1" or set(params) - {"M", "V", "P", "F"}
            or any(not re.fullmatch(r"[0-9]{1,3}", str(params.get(key, ""))) for key in ("P", "F"))):
        raise ValueError("Unsupported M600 filament declaration")
    previous, target = (int(params[key]) for key in ("P", "F"))
    if previous == target or max(previous, target) > 255:
        raise ValueError("Invalid M600 filament IDs")
    fd = stream.fileno()
    before = os.fstat(fd)
    if not stat.S_ISREG(before.st_mode):
        raise ValueError("M600 requires a regular G-code file")
    data = os.pread(fd, 128 * 1024, 0)
    after = os.fstat(fd)
    if (before.st_size, before.st_mtime_ns) != (after.st_size, after.st_mtime_ns):
        raise ValueError("The G-code file changed while it was read")

    def unique_fields(pairs):
        if len(dict(pairs)) != len(pairs):
            raise ValueError("Duplicate M600 declaration field")
        return dict(pairs)

    begun = ended = False
    filaments, initial = {}, {}
    for line in data.split(b"\n"):
        line = line.strip(b" \t\r")
        if not line:
            continue
        if len(line) > 2048 or not line.startswith(b";"):
            break
        if line == b"; OPENACE_MANUAL_V1_BEGIN" and not begun:
            begun = True
        elif line == b"; OPENACE_MANUAL_V1_END" and begun and not ended:
            ended = True
        elif begun and not ended:
            prefix, _, payload = line.partition(b" {")
            row = json.loads(b"{" + payload, object_pairs_hook=unique_fields)
            tool = row.get("file_tool") if isinstance(row, dict) else None
            if type(tool) is not int or not 0 <= tool < 4:
                raise ValueError("Invalid M600 file tool")
            if prefix == b"; OPENACE_MANUAL_V1_INITIAL" and set(row) == {"file_tool", "filament_id"}:
                key, table, index = row["filament_id"], initial, tool
            elif (prefix == b"; OPENACE_MANUAL_V1_FILAMENT"
                  and {"id", "file_tool", "material", "color"} <= set(row)
                  and not set(row) - {"id", "file_tool", "material", "color", "name"}):
                _check_identity(row)
                key, table, index = row["id"], filaments, row["id"]
            else:
                raise ValueError("Invalid M600 declaration row")
            if (type(key) is not int or not 0 <= key <= 255 or index in table
                    or len(initial) + len(filaments) >= 256):
                raise ValueError("Invalid or duplicate M600 declaration ID")
            table[index] = key if table is initial else row
        elif line.startswith(b"; OPENACE_MANUAL_"):
            raise ValueError("Unexpected M600 declaration boundary")
    first, second = filaments.get(previous), filaments.get(target)
    if not ended or first is None or second is None or first["file_tool"] != second["file_tool"]:
        raise ValueError("M600 filament IDs do not describe a swap on one file tool")
    if set(initial) != {row["file_tool"] for row in filaments.values()} or any(
            filaments.get(fid, {}).get("file_tool") != tool for tool, fid in initial.items()):
        raise ValueError("Invalid initial M600 filament mapping")
    return second


def _check_identity(row):
    for field, limit in (("material", 64), ("name", 128)):
        value = row.get(field, "")
        if (not isinstance(value, str) or len(value.encode("utf-8")) > limit
                or any(not c.isprintable() for c in value)):
            raise ValueError("Invalid M600 filament label")
    if (not row["material"].strip() or not isinstance(row["color"], str)
            or not re.fullmatch(r"#[0-9A-Fa-f]{6}(?:[0-9A-Fa-f]{2})?", row["color"])):
        raise ValueError("Invalid M600 filament identity")
