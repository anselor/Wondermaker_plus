# R5 release notes (preview)

R5 targets vendor System **1.1.13**. The list below covers user-visible changes
compared with R4 (`fw-1.1.13/r4`).

## Fixes to R5 features (dev preview, 2026-12-07)

These correct behaviour that shipped in R5.

- **Filament editor notice:** with Gradient or Co-extrusion colours, or a
  profile list, the notice under the editor form showed only its first line
  ("Unsaved changes") and could not be scrolled into view. The whole notice
  now shows when the form is scrolled to the bottom.
- **Time left on Home:** time left is now the slicer estimate (scaled by the
  speed factor) times the part of the file still to print. Before, the start
  of the print (homing, heating, mesh) was counted as printing, so a short
  print could show almost no time left at 0 %. Estimates of 100 hours or more
  read as days and hours, for example "7d 0h left".
- **Start notice:** a print start from the screen that ended before it was
  confirmed (for example cancelled during preparation) no longer leaves a
  "start_print · unknown · ..." notice on every file's preview. Notices
  belong to the file they were started from.
- **Quiet cancel with openACE:** a cancel you request ends quietly (one
  console line, no error notification) with openACE installed too.
- **Button captions:** **STOPPING...** and **VIEW PROGRESS** no longer wrap or
  run over the header line. Every WM+ button caption is now checked to fit on
  one line.
- **Calibration result after a save:** once Klipper has restarted, the
  result page shows **DONE** right away under "Calibration settings saved."
  instead of **BACK** for a few seconds.

## Fix: filament editor stuck after saving (2026-12-06)

- After saving a Standard or Translucent hand-fed filament (brand, colour,
  material or temperature), the filament editor stayed waiting and every
  head's editor refused edits until a restart. Saves now finish normally.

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
- **Colour opacity:** the colour picker has an opacity slider from **Clear**
  to **Solid**, with stops at Clear, Translucent (50%) and Solid, between the
  colour families and the shades. Shades are drawn at the chosen opacity over
  a grey checker, and every swatch on the screen shows its opacity. Colours
  are saved as `#RRGGBB` when solid and `#RRGGBBAA` otherwise; Gradient and
  Co-extrusion colours carry their own opacity. Filaments saved with the old
  Translucent appearance become 50% opacity. Opacity does not change the
  purge.
- When Load or Unload can use several filament sources, each choice shows its
  colour swatch next to its name.
- **Purge spot:** `save_variables` `purge_position` `[x, y]` (default
  `[-13.0, 80.0]`) sets where filament service and power-loss Continue purge.
  A purge spot behind the dock lane is reached by first moving forward to
  `dock_lane_y` (default `260`), so the head never crosses the dock lane
  sideways. `dock_lane_y` must be a number within the Y travel.
- Hand-fed unload withdraws the filament 50 mm past the shaped tip so the tail
  clears the drive gears. While the tip is formed the screen shows "Form tip,
  don't pull yet"; the extruder holds the filament until then. Every hand-fed
  Unload ends with "Pull the filament out": it waits up to 3 minutes for the
  head sensor to read empty, and **Stop** ends the wait. If filament is still
  there, the result adds "Please remove filament." Pulling the filament out
  no longer prints the stock "runout/broken" error to the console.
- After an idle hand-fed Unload the nozzle stays hot through "Pull the
  filament out" and for 3 minutes after, and the result offers **LOAD** for the
  same head with the time left. **LOAD** loads the next filament without
  reheating; **DONE** turns the heater off. The heater also turns off when the
  time runs out, a print starts, the head changes or another operation starts.
  **Stop** during the pull turns it off at once. An Unload during a paused
  print turns the heater off before the pull, as before.
- Load and Unload act on the head as it is when you press the button.
- Settings are saved as entered, without review steps.
- **Auto pre-load:** push filament into an empty hand-fed head and the
  extruder grips it. The screen opens the filament settings for that head on
  Settings > Filament (or shows "Filament in Head N" on the status bar when
  something else is open). **Release** lets the filament go. With several
  gripped heads, **Previous** and **Next** step through them; **Load** on the
  last page loads them all, the mounted head first. Nothing is released on its
  own; the status-bar reminder stays until you load or release. During a pause
  only the paused head grips. openACE external (hand-fed) heads need openACE
  int-12.

## Bed and calibration

- **Homing check:** after X homes, the Y check measures how far Y moved. If Y
  shifted by more than 1 mm (a sign that X ran into the frame and the motors
  skipped), the printer says "Y moved N mm during X homing; homing X again.",
  homes X again and repeats the check once. A second shift stops homing with a
  message to check that nothing blocks the carriage or belts. Every X homing
  move logs how far it ran past the switch in `klippy.log`, with a warning above
  1 mm.
- **Bed mesh at print start:** the print option is labelled **Adaptive mesh**.
  - On: the printer measures only the area the print covers, taken from the
    file's object outlines or the slicer's mesh bounds.
  - Off: the printer loads the mesh saved in Maintenance, or prints without a
    mesh if none is saved.
  - A print start never measures the whole bed. A file without object outlines
    uses the saved mesh instead.
  - A print that runs without a mesh cannot be continued after a power loss.
- **Bed mesh per bed temperature:** Maintenance Bed Leveling measures at a bed
  temperature you choose (55 C unless you pick another; `G29 BED=<C>` from the
  console), up to 5 C below the bed heater's maximum, and keeps one mesh per
  temperature.
  - With the print option off, a print loads the mesh measured closest to its
    bed temperature, and says which one. When none is within 5 C, it uses the
    closest and names the temperature to measure.
  - A mesh saved before this update counts as measured at 55 C.
  - A `default` mesh measured outside Maintenance (for example from Fluidd) is
    not used once temperature meshes exist, and the print says so.
  - **Discard** after Bed Leveling drops the new mesh at its temperature too.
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
- Bed tramming is the first item in the Maintenance calibration list and runs
  first when selected with others. It starts with nozzle cleaning, then probes
  the four screw corners. A corner whose three probes disagree is probed again
  in place, up to three sets; a corner that never agrees shows "Inconsistent
  readings" and the other corners still show their turns. Each turn is shown
  as a fraction of a turn with degrees and a direction arrow (clockwise lowers
  the bed). Turns under 30 degrees show "No adjustment". When a screw needs
  turning, the bed lowers 50 mm and the head moves to the bed centre so the
  plate can be removed. It runs with openACE installed too, and refuses while
  an openACE operation is running. The side-probing
  height is shown in offset calibration.
- With openACE installed, a Maintenance bed mesh is saved per bed temperature,
  vibration and PID results save right away, and the screen's Home buttons
  (and a console `G28`) use the WM+ homing panel with STOP. Each refuses
  while an openACE operation is running.

## Screen and printing

- When the screen refuses a tap, the reason shows in the open page (for
  example inside a filament editor), and the screen writes it with any
  internal error to `printer_data/logs/wmp-screen.log` (kept to about 256 KB,
  with one older copy as `wmp-screen.log.1`). Include that file with
  `klippy.log` when reporting a screen problem.
- Lower background load: WM+'s status work on the printer takes about half the
  time it did when the printer is idle, and the screen no longer re-reads the
  whole printer status on every refresh. The screen also writes a timing line
  to `wmp-screen.log` once a minute and a line for any refresh slower than
  100 ms. While printing, the attention light and LED alerts can start up to
  1 second after the printer starts waiting (0.5 seconds otherwise).
- The print file scan at print start pauses every few milliseconds so it never
  holds up homing.
- A filament settings save that the screen could not confirm no longer stays
  pending forever. After 10 seconds with nothing running, the screen reports
  it as not confirmed and asks you to check and save again. Before, such a save
  kept the screen busy (most of one CPU core, even when idle) and could block
  auto pre-load and the pause prompt.
- `_WMP_STATUS_COST [COUNT=20] [PROFILE=1]` times the WM+ status objects from
  the console without changing anything, for performance reports.
- After a print ends or is cancelled, the motors stay locked so the next action
  needs no re-homing; they turn off with the heaters when the printer has been
  idle for 10 minutes (not during a pause).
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
  greyed-out **STOPPING** instead of disappearing.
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

## Dev preview updates (2026-12-07)

Changes on the dev preview since the 2026-12-04 update and auto pre-load.

### Installing and updating

- The `material` component adds two Klipper helpers, `wmp_preload.py` (auto
  pre-load) and `wmp_attention.py` (attention alerts). No settings need to be
  changed on upgrade.

### Attention alerts

- When WM+ waits for you, the case light flashes, the waiting head's LED
  flashes amber, and the mounted head buzzes twice every 2.5 seconds, in step
  with the light, until the alert stops. This happens:
  - when a hand-fed Load has heated the nozzle and waits for filament;
  - when a hand-fed Unload waits for the filament to be pulled out;
  - at a pause from `M600`, a head change fault, or with the paused head
    empty (a runout); a pause you start with filament in the head does not
    alert;
  - when openACE asks for attention;
  - when a calibration has waited for review for 10 seconds;
  - when a blocked bed clearance or a platform stall waits for you;
  - at the nozzle scrub prompt.
- Any action stops the alert: a tap anywhere on the screen, opening or
  closing a door, pushing filament into any head, or doing what the printer
  waits for. If the printer is still waiting 5 minutes after you stopped the
  alert, it alerts again; each stop restarts the 5 minutes.
- When the alert ends, the head LED shows blue with filament at its sensor,
  red without. While openACE runs an operation it drives the head LEDs, and
  no head LED flashes.
- The buzz is two 0.25-second bursts of a 34 Hz shake along X, about
  ±0.27 mm, run at 10000 mm/s² regardless of the printing acceleration limit
  and restored afterwards; input shaping stays on. The head ends where it
  started. It runs only when X and Y are homed, a head is mounted and
  locked, and nothing is moving; never while printing or paused, during a
  head change, homing, calibration or openACE operation, or near the end of
  an axis.
- About WonderMaker+ has two switches: **Flash the case light to get
  attention** and **Shake the head to get attention** (both on). From the
  console: `SET_CASE_LIGHT_ATTENTION ENABLE=0|1` and
  `SET_ATTENTION_SHAKE ENABLE=0|1`. `SET_ATTENTION_SHAKE STRENGTH=low|normal|high`
  sets how hard it buzzes (8000, 10000 or 12000 mm/s²; normal by default),
  saved across restarts.
- **Try again after a Load timeout:** when a hand-fed Load stops because no
  filament arrived within 3 minutes, the result shows **TRY AGAIN** next to
  **DONE**. It runs the same Load again, heating first; the heater stays off
  until then.

### Filament

- **Purge between kinds of one material:** a change between different kinds
  of the same filament, such as PLA-CF to PLA, now purges the extra amount.
  Load decides the extra purge the same way openACE does: the first word of
  the material name, ignoring "+" (PLA Matte, PLA Silk and PLA+ are PLA; PLA-CF
  and PLA-S are not), and a filament marked Unknown always gets the extra
  purge. Temperatures are chosen as before.
- **Filament tab:** each ACE unit is a tray of four slot tiles filled with
  the filament's colour, showing the slot, brand and material and the head as
  the stock circled head number. A slot with no head shows an empty, struck
  through circle (⦸). The unit name, dryer and **Edit unit** are under the
  tray. Hand-fed heads have their own tray with **Load** or **Unload** on each
  tile. A slot tap opens one row of buttons: **Edit**, **Load**, **Unload**,
  **Cancel**. Slots no longer show "at hub", and the trays use the strip at
  the bottom of the tab that stayed empty before.
- ACE units are named by letter, name or position ("ACE 2"); internal unit
  ids no longer appear on the screen.

### Tools tab

- The head selector is a row of 48 px chips with the circled head numbers;
  the mounted head's chip is orange.
- The selected head's filament is a tile like the Filament tab's, with the
  edit pencil in its corner; a tap on the tile edits a hand-fed head. A tap
  on an ACE-fed tile says where to edit it, for example "Edit A1 on the
  Filament tab."
- Controls are 48 px tall.

### Printing

- **Mapping cards:** the print preview shows one card per file tool: the
  file colour and material, the chosen source in its colour ("A1" or
  "Head 2"), and the head. A tap opens the slot chooser, which shows the ACE
  trays and hand-fed heads as tiles.
- **Re-print** fills in the filament mapping of the last print of the same
  file, and its **Adaptive mesh** and timelapse choices, when every head and
  filament still match; the preview says "Using the filament mapping from the
  last print of this file." Otherwise the normal choices apply.
- With openACE, a file whose body uses tools above T3 shows a card for each
  tool (up to openACE's tool count) and can print once each has a usable
  slot. A card that cannot be used says why in place of **Choose** ("No slot",
  "Empty", "Offline", "Busy", "No tool"), with the full sentence on the
  notice line, for example "B3 is empty." or "T40 is outside the 32 tools
  this printer has." A file whose filament information cannot be read says so
  instead of asking for a refresh. Standalone printers stay at T0-T3.
- A Local file opened during an openACE operation shows its setup with
  **Start** disabled and "Wait for the current openACE operation to finish."
  until the operation ends.

### openACE

- A refused openACE command shows its message in the tab pane with **DONE**,
  not in the stock warning popup with **RESTART**.
- While openACE redoes a filament change to resume a print, the print page has
  one **STOP** (it ends the print). The openACE card no longer shows a second
  **STOP** that only stopped the change.
- During print preparation, a start-up load shows in one panel with one
  **STOP**.
- A Stop pressed while openACE shapes a tip reads "Stopping after the tip"
  until the tip is done.
- When an openACE Load or Unload fails with no print running, **DONE** on its
  result also clears openACE's alert for that head. To try again, press
  Load or Unload. A paused print is unchanged.
- Clear filament that openACE records shows as a grey checker on the
  Filament, Tools, Home and print setup screens. The screen sends openACE the
  colour with its opacity. Current openACE builds keep Clear and store other
  opacities as solid, so a Translucent choice on an openACE head reads back
  solid until openACE supports it.

### Bed and calibration

- A calibration waiting on you (the scrub prompt, the offsets re-check, or
  **Save**/**Discard**) keeps the motors on; the 10-minute idle timeout no
  longer turns them off under it. The nozzle scrub homes first when the
  printer lost its home position.
- Bed Leveling at a chosen bed temperature works from the screen;
  `G29 BED=<C>` was refused before.
- After **BACK** or **DONE** on a calibration result, the bed temperature
  field under Bed Leveling works again without reopening Maintenance.
- A refused calibration shows only the reason, for example "Choose a bed
  temperature from 40 to 115 C.", without Klipper's error wrapper.
- A new calibration starts normally after a cancelled calibration whose head
  stayed with openACE; the repeated "Calibration stopped" banner is gone.

## Dev preview updates (2026-12-04)

Changes since the first R5 preview (`fw-1.1.13/r5`). Nothing is released until
the planned R5 tasks are finished.

### Installing and updating

- Updating from the first preview uses `tools/deploy.py` as before. The
  install adds one Klipper helper, `wmp_m600.py`, with the `material`
  component.
- No settings need to be changed on upgrade.

### Filament

- **Loading after a different material:** Load no longer refuses when the nozzle
  last held a material from another family (for example PLA after PC). The load
  temperature follows both materials' ranges:
  - Ranges that overlap: the load runs at the middle of the overlap (PETG after
    PLA loads at 230 C).
  - The new material runs hotter: the load runs at the lowest temperature
    both can share, which is the new material's lowest (PC after PLA loads at
    260 C).
  - The old material runs hotter: the load starts at the old material's lowest
    temperature and purges 45 mm, then sets the new material's highest
    temperature and keeps purging in 5 mm steps while the nozzle cools. It stops
    when the nozzle is within 5 C of that temperature, or after 100 mm, and
    finishes with an 18 mm purge (PLA after PC starts at 260 C and cools to
    240 C).
  - Same family, or nothing known about the nozzle: unchanged.
  The Load page states the temperature and the reason.
- **Hand-fed M600:** a print that sends `M600` pauses and the pause prompt reads
  "Filament change for Head N". The prompt offers **UNLOAD** while the head is
  loaded and **LOAD** once it is empty, plus **RESUME** and **CANCEL**. Load
  and Unload use the same purge position and dock-lane route as at idle, and
  the cross-material purge above. **RESUME** continues the print when the head
  sensor shows filament; there is no other check. The console line is
  "Filament change for Head N. Load the new filament, then press Resume."
  - `M600` outside a running print is refused: "M600 only works while a print
    is running."
  - A plain `M600` from any slicer gets this prompt. Without the header below,
    the prompt does not name the expected filament.
  - A versioned `M600 V1 P<id> F<id>` reads the filament the slicer planned
    from the file's `OPENACE_MANUAL_V1` header. Only the modified OrcaSlicer
    build with the "openACE manual file tools" button writes that header and
    the versioned `M600`. That build is a local Linux preview, not a public
    release. The prompt shows it as
    "name (material) colour", and the Load editor's notice starts with
    "Slicer filament: ...". Choosing a different material or colour adds a
    warning line to the Load page; the load runs with your choice. A header
    that cannot be read still pauses the print, with a line saying why.
  - With openACE or AFC installed, they handle `M600`. A `[gcode_macro M600]`
    in your configuration is kept and used instead.

### Bed and calibration

- **Paper Z offset:** when the probe calibration reaches the paper step, the
  nozzle moves once to the saved Z offset above the measured contact, so only
  small adjustments are usually needed. With no measured contact or no usable
  saved offset it stays at the stock clearance.
  - The page shows "Gap above contact: N.NNN mm" under the Z line.
  - **RE-PROBE** in the header (while adjusting Z) runs the probing again.
  - A jog that would go below the measured contact is refused: "This move would
    go past measured contact. Use a smaller step or re-probe."
- Calibrations no longer re-home axes that are already homed. Probe calibration
  after a bed mesh skips the X/Y/Z re-homing (about 30 s). Axes whose motors
  were turned off still home, an explicit **Home** always homes, and the stock
  bed mesh (G29) homes as before.
- Nozzle scrub **Re-check**: **CLEAN AGAIN**, **SAVE ANYWAY** and **CANCEL** are
  header buttons and act on one tap. The body shows only the text and the
  per-head readings.

### Screen

- **Tab pane and full screen:** WM+ pages now open in the current tab's content
  area, next to the tab icons, as the stock Maintenance calibrations do. This
  covers calibrations, the probe and nozzle editors, bed leveling, Load and
  Unload, the colour picker, print preparation, refusal notices, the running
  operations list with **Save**/**Discard**, openACE activity, and the
  recovery Stop result. Only alerts cover the whole screen: power-loss
  **Continue** at start-up, the dock-fault rehome prompt, the bed-lowering
  fault and **Raise bed** prompt, and the pause prompt.
  - The nozzle scrub fills the Settings tab pane and keeps running when you
    switch tabs. Its entry in the running-task list returns to it in the
    stage it has reached. A yellow badge on the running-task icon shows when
    the scrub is waiting for you (brushing, reheating or the Re-check
    choice). An unattended hot nozzle is switched off after 10 minutes.
    Started from the setup guide, the scrub still fills the screen.
- Page titles use the same bold title font across WM+ pages, and header button
  captions use the same bold caption font.
- **Colour picker:** each colour family has seven shades ordered light to
  dark, including the pure red, green, blue, yellow, cyan, magenta and black.
  Teal is now "Teal / cyan" and Pink is "Pink / magenta". Family tiles keep the
  shade they showed before.
- **Saved print:** the screen no longer shows "PLR". The recovery page title is
  "Saved print" and its discard card reads "Discard saved print", both in the
  page title font. Summaries and messages say "saved print" or "recovery".
- Klipper messages use the same words, for example "A saved print is being
  continued. Wait for it to finish." and "This print will not be saved for
  continuing later: ..." A saved print that cannot be read is described as "The
  saved print record ...", and a print file changed since it was saved reads
  "The print file changed after the print was saved. Start the print again."

### openACE

These need openACE R1 pre-release (int-2 build, 2026-12-03) or later. The
screen turns each one on only when openACE reports it (`step_message`,
`start_hold` and the `config_notice` key). With an older openACE the screen
behaves as before.

- **Step line:** while openACE runs an operation, the screen shows openACE's
  own sentence for the current step as the progress heading, with no WM+
  motion wording or attempt count beside it.
- **Settings notice:** when openACE reports settings it ignored or could not
  use, About WonderMaker+ shows an "openACE settings: ..." line with the
  details. It shows during a print too.
- **Start-up hold:** when openACE holds a print at start-up, the hold card
  shows **RESUME** and **CLOSE**. **RESUME** releases the hold. Outside a hold
  the same button retries the tool as before.
- **Heaters and jog during a hold:** heater targets set on the screen, and
  Extrude/Retract on the held head, are passed to openACE and run during the
  hold. A refusal shows openACE's reason. Dock, Pick up, Load, Unload and
  Nozzle, and jogging another head, are refused with "Head N is held at
  start-up. Press Resume or Stop."

### Removed in this update

- The refusal to load across material families with no shared temperature.

## Known / still being verified

- Waking the screen by opening a door.
- Power-loss **Continue** with openACE installed.
- A Head 2 swap problem seen with openACE; the cause is on openACE's side.
- The XY rehome offered after a dock fault.

## Known limitations

- Requires vendor System 1.1.13. Other firmware versions are not supported.
- openACE screen support is limited to the items under Dev preview updates.
- Advanced and custom calibration work is deferred to a later release.
- The stock bed mesh writes the mesh to `printer.cfg` when it finishes, so
  **Discard** applies only to a mesh that has not been saved yet.
