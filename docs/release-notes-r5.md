# R5 release notes (preview)

R5 targets vendor System **1.1.13**. The list below covers user-visible changes
compared with R4 (`fw-1.1.13/r4`).

## Fix: filament editor stuck after saving (2026-12-06)

- After saving a Standard or Translucent hand-fed filament (brand, colour,
  material or temperature), the filament editor stayed waiting and every
  head's editor refused edits until a restart. Saves now finish normally.

## Fix: installing from Windows (2026-12-05)

- Installing from a Windows PC no longer fails with a printer path such as
  `G:\home\t13dp\printer_data\config\printer.cfg` "not in the subpath".
  Printer paths are always handled as Linux paths.
- The installer no longer warns on Windows that `screen.so` was built from
  different UI sources. The warning came from Windows path separators in the
  source check; the published screen was built from the published sources.
  The screen was rebuilt for the corrected check; its compiled code is
  unchanged.

## Fix: changed WM+ files (2026-12-05)

- Install always writes WM+'s own files: `wmp-screen-runtime.cfg`, the WM+
  Klipper helpers (`wm_material.py`, `wmp_*.py`), the screen preload files and
  the touchscreen files. Settings in WM+'s generated `wmp-screen-runtime.cfg`
  are no longer carried over, and its "Preserved user or unproven managed
  setting" notes are gone.
- When the printer's copy of one of these files is not what WM+ installed,
  install and uninstall save it next to the file as
  `<name>.bak-<UTC date and time>` before replacing, restoring or removing it,
  and print one line with the path, for example "Replaced
  wmp-screen-runtime.cfg; your previous copy is at <path> if you want to
  compare." Copies of touchscreen web files go to
  `/opt/wondermaker_plus/backups/www/`. A copy that cannot be saved stops the
  install or uninstall before anything is changed. Files that match are
  replaced with no copy and no message.
- These copies are yours: cleanup and uninstall never delete them, and
  uninstall lists the ones it finds.
- Unchanged: `wm_material.cfg` (your tuning) is written only when it is
  missing; edits in your own files (`printer.cfg` and the vendor `.cfg` files)
  are kept; a file at a WM+ path that WM+ did not write is still refused;
  edited Moonraker and input shaper files are still refused by name.

## Installing, updating and uninstalling

- Install, update and uninstall use `tools/deploy.py` only. The
  `scripts/install.sh` and `scripts/uninstall.sh` scripts are gone.
- Updates are supported from R4 or from a stock printer. A printer with an
  earlier WM+ build is refused, with a message to uninstall that build first.
- Selecting `config`, `material` or `preload` installs the matched group
  (`config`, `material`, `preload`, `moonraker`, `touchscreen`).
- Uninstalling a component also uninstalls what depends on it: `material`
  includes `config`, and `config` includes `preload`.
- An install or uninstall that was interrupted (for example, by a lost
  connection) is finished or undone at the start of the next install or
  uninstall. There is no separate recovery command to run.
- An install that fails part-way rolls every component back. A WM+ file you
  changed after WM+ installed it is saved as a copy next to it first, and the
  installer names the copy.
- Each component keeps one stock baseline on the printer. Per-install backups,
  journals and files left by earlier WM+ builds are deleted after a successful
  run.
- Uninstall returns the printer to stock:
  - Moonraker's patched files go back to stock 1.1.13. WM+ Moonraker patches
    found without an install record are taken over by install and removed by
    uninstall. A patched file that was edited afterwards is refused by name.
  - The input shaper files go back to stock from copies bundled for firmware
    1.1.13 when the printer's own copies are missing. Files that are neither
    stock nor the WM+ backport are refused by name.
  - A `START_PRINT` changed by an earlier WM+ development build goes back to the
    stock macro. Your own edits are kept.
  - Uninstalling and installing again leaves `printer.cfg` byte-identical.
  - A "Touchscreen" webcam defined in `moonraker.conf` is left as found.
  - Filament data (`wmp_filaments.json` and related files) is kept for a later
    reinstall.

## Filament

- **Heads loaded from the sensor:** when a head sensor sees filament while the
  printer is idle, the head shows as loaded and offers **Unload**, even if WM+
  did not load it. The brand and colour show as unknown until set.
- **Multi-colour spools:** Gradient filaments take up to 5 colours and
  Co-extrusion up to 3, added with **+** and **Remove**. Swatches show the blend
  or the colour sectors on filament cards, Home, the print preview and the Tools
  head card. Colours are cosmetic; they do not change temperatures or the load
  recipe.
- When Load or Unload can use several filament sources, each choice shows its
  colour swatch next to its name.
- **Purge spot:** `save_variables` `purge_position` `[x, y]` (default
  `[-13.0, 80.0]`) sets where filament service and power-loss Continue purge.
  A purge spot behind the dock lane is reached by first moving forward to
  `dock_lane_y` (default `260`), so the head never crosses the dock lane
  sideways. `dock_lane_y` must be a number within the Y travel.
- Hand-fed unload withdraws the filament 50 mm past the shaped tip so the tail
  clears the drive gears.
- Load and Unload act on the head as it is when you press the button.
- Settings are saved as entered, without review steps.

## Bed and calibration

- **Discard a new bed mesh:** `WMP_DISCARD_BED_MESH` discards an unsaved bed
  mesh without a restart. The saved mesh becomes active again, or compensation
  turns off if there is none. The screen's **Discard** uses it and shows the
  reply.
- **Raise bed after a lowering fault:** **Raise bed 25 mm** is offered only after
  the bed failed to lower (a ZRU-C016 Platform lowering error during Z homing, or
  the bottom switch not reached). It appears on the XYZ tab, left of the XY down
  arrow. After a full lift the panel reads "Bed raised N mm. Clear the debris
  below the bed." Until Z is homed again, Home Z homes to the bottom only.
- Calibration runs and saves without extra confirmation steps. Stop acts on what
  is running now.
- A bed mesh started from the screen turns the bed heater off when it ends,
  fails or is stopped, together with the nozzle. A print's own mesh is not
  affected.
- A calibration result that has already been written to `printer.cfg` no longer
  shows a **Save** badge.
- After a calibration saves and Klipper restarts, the result reads "Calibration
  settings saved." with a single **Done** button.
- A calibration stopped while homing reads "Calibration stopped. Home the axes
  before the next run."
- Nozzle offset calibration scrubs at `wipe_position`.
- Assisted bed leveling and the side-probing height are shown in Maintenance and
  offset calibration.

## Screen and printing

- Stop and Cancel act on the operation that is running now. Print Stop sends a
  plain `CANCEL_PRINT`.
- Running operations are reached from one status-bar icon: a running Load,
  Unload or swap, filament procedure, mount or dock, or calibration. A red badge
  marks a failed operation you have not seen yet; an orange badge marks
  calibration results waiting for **Save** or **Discard**. During a calibration
  the icon returns to the calibration page.
- Home shows the estimated print time left.
- Print filament mappings are prefilled with the closest colour matches.
- The print preview lists every tool the file actually selects (its T commands
  and the start tool), even when the file's header lists fewer.
- A print is refused before any heating or motion if a tool it uses has no head
  assigned: "T2 in this file has no head assigned; choose one and start again."
  It never runs on another head by default.
- A cancel you request ends quietly: the console shows one line such as "Print
  cancelled while heating Head 3" or "Calibration cancelled before Y homing",
  with no error notification.
- Home keeps showing loaded filament after a print is cancelled.
- Messages and refusals use plain words and say what to do.
- A paused dock fault offers XY rehome after you confirm the head is clear of
  the dock. The rehome acts on the current fault and needs no other input. The
  prompt shows again if the fault clears and comes back, and the "X and Y
  rehomed" and "XY rehoming failed" messages always appear.
- Heater controls and Stop stay available at all times.
- While a Load or Unload is stopping, its right-hand button stays in place as a
  greyed-out **STOPPING...** instead of disappearing.
- When Klipper shuts down, reports an error or disconnects, WM+ panels close so
  the stock Ignore/Restart screen can be reached.
- Header buttons on the print preparation, recovery and enlarged-preview screens
  are standard-size touch targets; disabled buttons show grey text.
- The power-loss recovery mesh is removed when a print ends or is cancelled.
- WM+ provides macros that openACE can call before homing and to resume a held
  print.

## Removed

- Extra confirmation and review steps for calibration, power-loss recovery and
  head identification.
- The `--files` and `--config-only` install options.
- Upgrading directly from builds older than R4.

## Known limitations

- Requires vendor System 1.1.13. Other firmware versions are not supported.
- openACE screen support is not in this preview.
- Advanced and custom calibration work is deferred to a later release.
- The stock bed mesh writes the mesh to `printer.cfg` when it finishes, so
  **Discard** applies only to a mesh that has not been saved yet.
