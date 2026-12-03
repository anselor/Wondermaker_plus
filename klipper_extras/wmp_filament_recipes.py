# SPDX-License-Identifier: GPL-3.0-or-later
"""Unload recipe policy and the E-only extrusion sequence runner."""
import math
import uuid

try:
    from .wmp_filament_types import MATERIALS, material_family
except ImportError:
    from wmp_filament_types import MATERIALS, material_family


def withdrawal_recipe(material, min_temp_c=None, max_temp_c=None, target_c=None):
    """Printer-owned unload policy shared by standalone and coordinated service."""
    recipe_material = material.strip().upper() if isinstance(material, str) else ''
    if recipe_material in ('MATTE PLA', 'PLA+', 'PLA-CF'):
        recipe_material = material_family({'material': recipe_material})
    if recipe_material not in {name.upper() for name, _ in MATERIALS}:
        raise ValueError('No supported unload recipe for ' + str(material))
    base = recipe_material.split()[0]
    base = {'PCTG': 'PETG', 'PA6': 'PA', 'PA12': 'PA'}.get(base, base)
    recipe = ('soft' if base in ('TPU', 'TPE') else 'petg' if base in ('PETG', 'PET')
              else 'abs' if base in ('ABS', 'ASA', 'HIPS', 'WOOD') else 'pla')
    for value in (min_temp_c, max_temp_c, target_c):
        if value is not None and (type(value) not in (int, float) or not math.isfinite(value) or value <= 0):
            raise ValueError('Unload temperatures must be finite positive numbers')
    if min_temp_c is not None and max_temp_c is not None and min_temp_c > max_temp_c:
        raise ValueError('Unload temperature range is reversed')
    target = target_c if target_c is not None else {
        'PETG': 235, 'PET': 235, 'ABS': 280, 'ASA': 280, 'HIPS': 280, 'PA': 280, 'PC': 300}.get(base, 250)
    if min_temp_c is not None and target < min_temp_c:
        raise ValueError('Unload requires %g C; filament minimum is %g C' % (target, min_temp_c))
    if max_temp_c is not None and target > max_temp_c:
        raise ValueError('Unload requires %g C; filament maximum is %g C' % (target, max_temp_c))
    return {'class': recipe, 'target': target}


def run_standalone_extrusion_sequence(printer, sequence):
    """Execute a prevalidated E-only procedure, preserving vendor G-code state.

    Internal building block, not a public G-code command. The caller must check
    idle state, attachment, material and temperature before entering. Never pass
    user-supplied G-code here. This does not restore physical filament position.
    """
    if (printer.lookup_object("openace", None) is not None
            or printer.lookup_object("AFC", None) is not None):
        raise ValueError("Another manager owns filament operations")
    move = printer.lookup_object("gcode_move")
    status = move.get_status(printer.get_reactor().monotonic())
    old_e = float(status["gcode_position"][3])
    if not math.isfinite(old_e):
        raise ValueError("Invalid extrusion coordinate")
    gcode = printer.lookup_object("gcode")
    # A unique name avoids overwriting a caller's saved state.
    name = "WMP_FILAMENT_" + uuid.uuid4().hex
    gcode.run_script_from_command("SAVE_GCODE_STATE NAME=" + name)
    try:
        # Shaping distances and rates must not depend on print overrides.
        gcode.run_script_from_command("M221 S100\nM220 S100\nM83")
        gcode.run_script_from_command(sequence)
        gcode.run_script_from_command("M400")
    finally:
        try:
            gcode.run_script_from_command("RESTORE_GCODE_STATE NAME=" + name + " MOVE=0")
            # Vendor RESTORE omits base_position restoration. Shaping uses G92,
            # so explicitly restore logical E *after* the saved flow factor.
            gcode.run_script_from_command("G92 E%.17g" % old_e)
        finally:
            move.saved_states.pop(name, None)
