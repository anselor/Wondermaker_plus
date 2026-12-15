# Printer configuration

`config/live/` contains the WM+ configuration you can install.
`config/stock/` contains the vendor baseline used to compare it. The current
baseline is **System 1.1.13** and requires that firmware's calibration modules.

Your printer's calibration and hardware identifiers stay on your printer.
The repository contains sanitized reference files, not another machine's
calibration to copy.

## XY homing

Y homing first establishes front clearance, then homes X. The carriage moves
10 mm away from the X-home corner before establishing a new slow Y reference and checking it with two more contacts.
Each contact follows a 5 mm backoff. A sensor that does not clear or inconsistent
contact positions stop homing; another explicit home can retry. Requesting Y
homing therefore also homes X. This sequence does not select or change a head.

## Install and compare

Set connection details using the [project README](../README.md), then run:

```bash
uv run python tools/deploy.py status config --diff
uv run --with paramiko --with jinja2 python tools/deploy.py install config preload --preflight-only
uv run --with paramiko --with jinja2 python tools/deploy.py install config preload
```

For the **unified screen delivery package**, installation preserves the original
configuration files and adds `wmp-screen-runtime.cfg` as a managed behavior layer.
Preflight reviews the actual include tree; publication checks that its files and
wildcard matches have not changed. It installs all required backend helpers
before enabling their configuration, including when only `config` is selected.
Configuration writes retain backups and a journal. A confirmed configuration
rollback also restores the helper versions; an unknown publication outcome keeps
the matching new helpers and stops without restarting. Inspect the reported
backups before restarting after an interrupted installation.

New configuration journals retain both `.before` and `.after` bytes. Internal
recovery tooling can explicitly request
`reconcile_screen_config.remote_script(..., action='recover', backup=...)`
without reconstructing a plan from the current checkout. This route accepts only
interrupted journals, validates their retained evidence and refuses concurrent
configuration edits. It restores only the two configuration files; it does not
restore helpers or restart services. The next install or uninstall runs this
route for every interrupted journal before doing anything else. This is not
factory-reset or topology-change recovery.

Configuration is installed over SSH. Installation refuses changes during running
or paused prints or when the printer's state cannot be established.

Power-loss recovery also requires the `preload` component. Before updating an
interrupted print, read the [checkpoint upgrade limits](../client-preload/README.md#upgrading-with-an-interrupted-print).

## Configuration validation

Before proposing configuration changes, run:

```bash
uv run --with jinja2 python tools/validate_klipper_config.py
```

The default audit covers every Klipper `.cfg` in `config/live/` and
`klipper_extras/`, including macros in filament sensors, buttons, idle handlers,
and other `*_gcode` options. To validate a different config tree, pass its path;
include all referenced fragments. Historical `config/stock*` snapshots are
preserved unchanged and can be checked explicitly. Moonraker/crowsnest `.conf`
files use different schemas and are outside this Klipper validator's scope.

Checks cover config-file syntax, Jinja syntax, macro-variable Python literals,
include resolution/cycles, literal extended-command arguments and quotes,
UTF-8/hidden control characters, and suspicious Unicode punctuation in command
syntax. Diagnostics include the file, line, section, and error type; a failed
audit returns nonzero. Valid G-code comments and direct Jinja response messages
can contain semicolons. Quoted extended-command arguments cannot safely contain
`#`, `*`, or `;`: Klipper truncates at those characters before parsing quotes.
Use commas/ordinary words in `RESPOND MSG` strings instead.

The same checks run on the prospective configuration during full and HTTP-only
deployment preflight, before any helper/config upload. Direct `config_sync.py push`
also validates selected files before backing up or uploading them. The material
component's optional Klipper config is also checked. Deployment needs local `jinja2`;
add `--with jinja2` to `uv run`. The GitHub `Validate Klipper configs` workflow
runs the audit and its regression tests for pull requests and pushes to `main`.
Make that check required in branch protection if it should block merging.

This is static validation: it does not execute macros, connect to printer hardware,
validate every third-party option or MCU pin, or prove arbitrary runtime values
are safe. Normal Klipper startup validation and motion/heating tests still apply.

## What stays on your printer

| Data | How it is preserved |
|---|---|
| Bed mesh, input shapers, probe offsets | The target printer's `SAVE_CONFIG` block is retained when uploading `printer.cfg` |
| CAN bus identifiers in `wm_zru_*.cfg` | These files are excluded from comparison and upload |
| Tool offsets in `saved_variables.cfg` | Runtime file is excluded |
| Filament settings in `tmt1.ini` | Runtime file is excluded |
| Backups and recovery state | Runtime files and existing WM+ backups are excluded |

The historical installer treats the body of `printer.cfg`, above `SAVE_CONFIG`, as repository-owned.
Comparison ignores the printer-owned block. Upload joins the new body with the
printer's existing block. Set input-shaper values using
[the resonance tools](../utils/README.md), not a reference copy of `printer.cfg`.

The unified package does not replace that body. It adds one marked include before
`SAVE_CONFIG`; custom hardware settings, tuning, and custom macros remain in their
original files. Managed behavior overrides only its named commands and sensor
callbacks. Existing filament metadata and loaded-state files are preserved.

Earlier Git history contains one machine's calibration and identifiers. If creating
a sanitized public history, start from the current tree rather than assuming that
older commits are sanitized too.

## Current changes

### Probe with the first print tool

Enabled by default, this homes Z and measures a fresh bed mesh with the physical
head that will print first. It can avoid fetching and returning T0 unnecessarily.
The choice is saved per printer:

```gcode
PROBE_WITH_INITIAL_TOOL ENABLE=0
PROBE_WITH_INITIAL_TOOL ENABLE=1
PROBE_WITH_INITIAL_TOOL
```

The last command reports the setting. Existing opt-outs remain effective.
A saved-default mesh still uses physical T0, the head used to calibrate it.
`G29` explicitly selects physical T0 even if slicer T0 is mapped to another head.

A **logical tool** is a slicer's T0–T3 selection; a **physical tool** is a printer
head. WM+ resolves the vendor `box_modify_t*` mapping before choosing a probe head.
Tool offsets are applied relative to the head that probed the bed.

Fresh and saved-default starts both save a separate `wmp_print` mesh for recovery.
They preserve the normal `default` calibration. The
[recovery guide](../docs/print-mesh-recovery.md) explains the saved print information
and checks.

### Pause and resume

Before pausing, WM+ saves the current slicer-to-head mapping. Resume restores it,
so a Fluidd pause does not load a different color from stale touchscreen settings.
The screen can still deliberately remap a spool while paused.

Pause parks at Y20 instead of Y1 to leave more front clearance.
`REHOME` requests a deliberate X/Y rehome; it can shift the resumed print's
alignment. The old automatic paused-homing workaround was removed when vendor
1.1.04 changed its resume behavior.

Pause/resume heater restoration uses physical heater names.

### Tool changes and wiping

Successful tool changes wipe the new nozzle, then return to the saved print
position at 200 mm/s with a 2 mm lift before lowering to the printing height.
Startup, idle selection, paused changes, same-tool selection, and changes without
position saving do not use that print-return path. A failed change does not wipe
or return. See [the sequence and tests](../docs/toolchange-return.md).

T0–T3 calls preserve the slicer's feedrate so docking or wiping does not slow later
moves. The wipe saves and restores its local motion state. `wipe_speed` in
`live/fz-wipe-nozzle.cfg` controls wipe speed; the WM+ default is 200 mm/s.

Calibration and homed idle tool/wipe travel establish at least 7 mm clearance in
both G-code and physical coordinates, without lowering a higher position.
Print tool changes retain their separate 2 mm lift. These values follow the
existing printer geometry; they are not a guarantee of clearance for every part.
Firmware 1.1.13's collision monitor remains enabled around tool-alignment probing.

### Filament loading and unloading

Standalone filament settings include an **Appearance** selector: Standard,
Gradient and Co-extrusion. Existing profiles default to Standard. Gradient
takes up to 5 colours and blends them; Co-extrusion takes up to 3 and shows
them as sectors. Appearance is cosmetic: it does not change material,
temperatures, physical load state or recipe admission.

Colours are `#RRGGBB` or `#RRGGBBAA` (opacity). An alpha of `FF` is opaque and
is stored as `#RRGGBB`; any other alpha is kept as `#RRGGBBAA`: `80` is
translucent and `00` is clear (openACE "transparent"). The optional profile key
`appearance` accepts `standard`, `gradient` or `co-extrusion`;
`additional_colors` lists the colours after `color`, each `#RRGGBB` or
`#RRGGBBAA`. Standard clears `additional_colors`. A profile saved with the old
`translucent` appearance reads, and is saved, as `standard` with alpha `80`.
The opacity does not change the purge: WM+ decides its extra purge by material
only. Orca/AFC lane rows publish the opaque `#RRGGBB` part. The standalone
`SET_COLOR COLOR=` takes six or eight hex digits. From openACE, WM+ reads
`color_rgba` when it is published, else `color`, with `transparent: true` as
alpha `00`.

When a head sensor sees filament while the printer is idle, the head reads as
loaded even without a WM+ load record, so the screen offers **Unload**. The
identity comes from the head's profile or stock slot; with neither, brand and
colour show as unknown. Nothing is written to `wmp_filament_loaded.json`. During
a print, or while a filament or head operation is pending or running, filament
WM+ did not load still reads as empty.

Use **Load** on the screen to feed inserted filament. The insertion sensor reports
that filament is present rather than starting a second automatic load/purge cycle.

Managed load/unload homes only X/Y when needed and mounts the selected head
before moving to the purge position. It does not home or move Z. During a running
print, pause first; paused service retains the captured print/recovery context.

For external filament, console callers can use `LOAD_FILAMENT HEAD=2` or
`UNLOAD_FILAMENT HEAD=2` (Head 3 on the screen). `HEAD` is zero-based and physical;
it never follows the print's logical tool mapping. `T` and omitted head arguments
are rejected. Configure filament identity in Filaments before loading. Optional
`ID=your-request-id` makes a repeated request detectable within the backend
session. These aliases call `WMP_FILAMENT_SERVICE ACTION=load|unload HEAD=0..3`,
which uses the same planning, receipt, progress, Stop and completion handling as
the screen. It returns before long operations finish: observe
`wm_material.filament_operation` for completion. Do not put these asynchronous
commands in print G-code; guided in-print swaps are a separate feature.

With openACE, an external head uses its owning adapter. Loading an ACE-attached
head requires selecting its slot in Filaments; a head-only command never guesses
which slot to use. Unload uses the current owner's verified destination.
`EXTRUDE_FILAMENT`, `RETRACT_FILAMENT`, `filament_insert` and
`filament_insert_gcode` no longer run independent heating/motion sequences. They
report the managed alternative. For a prepared standalone head, use
`WMP_EXTRUDER_STEP HEAD=2 MM=10` (negative MM retracts) for manual movement.
Install the matching `config` and `material` components together.

Managed unloading shapes the tip ("Form tip, don't pull yet"), retracts the
tail clear of the gears, and then waits up to 3 minutes at "Pull the filament
out" until the head sensor reads empty. Managed loading feeds, purges and wipes.

After an idle hand-fed Unload the nozzle stays hot (`wmp_unload_hold.py`): the
heater stays on through "Pull the filament out", and when the Unload completes
it keeps the same target for 3 minutes while the screen offers **Load** for the
same head. The heater turns off on timeout, on **Done** or **Stop**
(`WMP_UNLOAD_HOLD_END`), and when anything else happens: a print running or
paused, another head mounted or the head unmounted, a head change, another Load
or Unload, homing or calibration, or an openACE operation. A Load of the same
head takes the hot nozzle over; a heater target changed by someone else is left
as it is. A Stop during "Pull the filament out" turns the heater off at once.
An Unload during a pause turns the heater off as before. `printer.wm_material`
and the `wmp_screen` field `unload_hold` report `active`, `head`, `target`,
`remaining_s`, `offer` (`"load"` while active) and `ended` (why the last hold
ended). The following table describes the
internal `_TIP_SHAPE_RETRACT` compatibility recipe, not the managed transition
temperature policy:

| Class | Materials | Temperature (°C) | Sequence source |
|---|---|---|---|
| `pla` | PLA, PVA, Marble, PA, PC | 250; PA 280; PC 300 | Snapmaker U1 1.6.0 |
| `abs` | ABS, ASA, HIPS, Wood | 280; Wood 250 | Snapmaker U1 1.6.0 |
| `soft` | TPU, TPE | 250 | Snapmaker U1 1.6.0 |
| `petg` | PETG, PCTG, PET | 235 for PETG/PET; unlisted names use the configured floor | Prusa MMU3 PETPG profiles |

PLA/ABS sequences alternate fast pulls, slower pulls, and reinsertion. Soft
filament uses a shorter sequence. PETG uses a push, fast pull, three cooling
moves, reinsertion, and extraction. Net retraction is 110 mm for PLA, 27 mm for
PETG, and 57 mm for ABS and soft filament. PLA's final extraction is 100 mm to clear
the extruder gears; the existing openACE rollback assist spans this pull when
openACE is present and handling the unload.
PETG withdraws 67 mm after its initial 40 mm forward ram; the cooling and stamping
cycles each return to their starting E position. Earlier comments incorrectly
called that 67 mm net retraction. The PETG push skipped some extruder steps on the test machine; its extra extraction
length accounted for that observation.

Install `material` to read the screen's slot materials:

```bash
uv run --with paramiko --with jinja2 python tools/deploy.py install material
```

`WM_MATERIAL_STATUS` reports them. Without that helper, the internal recipe guesses from the
hotend target: 225–235°C selects `soft`, at least 255°C selects `abs`, and other
targets select `pla`. PETG and ABS can both arrive at 250°C, so temperature alone
cannot distinguish them. Use the helper or an explicit `MATERIAL=PETG`.

Advanced controls in `_TIP_SHAPE_RETRACT` include `unload_temps`,
`unload_temp_min`, `MATERIAL=`, and `TEMP_MIN=`. A floor of zero disables temperature
adjustment. `_TIP_SHAPE_RETRACT DRY_RUN=1` reports its choice without movement.
`CLASS=pla|abs|soft|petg` goes directly to the movement sequence, skipping material
and temperature selection; use it only with the head prepared at temperature.
PETG movement controls are `cooling_moves`, `cooling_len`, `cooling_speed_list`,
and `stamp_len` in `_TIP_SHAPE_MOVES`.

During openACE unload, WM+ enables rollback assist just before the fast withdrawal
so the ACE takes up filament rather than pushing it against the head cover.
It turns assist off after the last pull, before cooling: an ACE 2 was observed
to error about one second after pulling stopped while assist remained active.
The hooks do nothing outside an openACE unload.

An optional `REPORT_ID` preserves openACE's invocation-bound tip-shaping phase
reports. Reports describe commanded extruder distances completed before an
`M400` barrier, not measured ACE travel or proof that filament cleared the head.
Without `REPORT_ID`, the recipe emits no phase reports. The report helper updates
only the macro's in-memory status; it adds no movement or recovery action.

### Case light preference, screen sleep, and printing

Calibration temporarily forces the chamber light on, including manual probe
adjustment, even when the saved preference is off. It does not change that
preference; the normal light policy resumes when calibration ends or is cancelled.
An already-open door suppresses attention blinking. Opening a door also
acknowledges an active signal; closing it does not restart that old notification.

The saved preference uses Klipper's `SAVE_VARIABLE` mechanism, under
`wmp_case_light_enabled` in the existing managed variables file. There are no
manual edits to that file or to the stock `tmt1.ini`. Screen settings are read
from `tmt1.ini` only. Moonraker's database is not required.

Use these commands from Fluidd or print G-code to change the saved preference:

```gcode
SET_PIN PIN=case_light VALUE=1
SET_PIN PIN=case_light VALUE=0
CASE_LIGHT_TOGGLE
```

`CASE_LIGHT_ON` and `CASE_LIGHT_OFF` are also available in Fluidd's macro panel.
On means illumination is allowed when needed; Off keeps the light off regardless
of print/screen state. Toggle changes the **saved preference**, even when an On
preference currently has the physical light off. The stock circuit is digital;
fractional values are rejected. The commands follow Klipper's
[SET_PIN format](https://www.klipper3d.org/G-Codes.html#output_pin).

With the preference On, the physical light stays on whenever:

- A print is active, including paused prints.
- The last print finished less than one screen-sleep delay ago.
- The physical screen backlight is on.

Otherwise it turns off. Waking the screen turns it on again; automatic changes
never overwrite the preference. `START_PRINT` honors the preference and clears
old print grace. `PRINT_END` and `CANCEL_PRINT` start a fresh grace interval after
cleanup. The controller also observes actual print-state transitions, including
errors and jobs started outside these macros. A new print cancels previous grace.

The grace interval uses the current `[screen] screen_off_delay` from the stock
`tmt1.ini`, stored in **milliseconds** (`300000` = 5 minutes). It follows changes
made through the stock Screen Sleep setting. Screen blanking may be disabled;
as long as the backlight stays on, the On preference keeps the light on.

Install both components for screen choices and G-code to share the preference:

```bash
uv run --with paramiko --with jinja2 python tools/deploy.py install config preload --preflight-only
uv run --with paramiko --with jinja2 python tools/deploy.py install config preload
```

The `case-light` screen bridge forwards explicit stock light clicks to
`POST /printer/wmp_case_light/set` through local Moonraker, using the same saved
preference implementation as `SET_PIN`. This bypasses the G-code queue so Off
can take effect during long heater/dwell waits. The bridge falls back to
`SET_PIN` when the direct endpoint is unavailable and preserves the vendor GPIO
setter for initialization/manual fallback.
The screen button displays the saved preference rather than the physical GPIO,
so it stays On during automatic screen sleep. The bridge notifies Klipper before
enabling the backlight, turning on the case light without waiting for the next
poll. Wake never changes the saved preference; Off still wins. These requests
use local Moonraker and fall back to normal screen wake if the backend is down.
This records Off even when the GPIO was already off automatically. The bridge
checks the complete stock executable and all hooked functions before patching;
unknown or modified clients are skipped. Check `status preload` and the current
process log at `/tmp/wmp_case-light.log` after installation. Merely loading a
library does not prove its hooks applied. The preference survives Klipper restart;
post-print grace does not. First installation adopts the existing light state.

The helper uses host GPIO76 rather than an MCU pin; do not add an
`[output_pin case_light]` section. It polls the preference, print state and screen
at 0.5-second intervals. Its `wmp_case_light` status reports `enabled` (preference),
`value` (physical output), `available`, `print_active`, `policy_version`, and
`last_error`. Missing/invalid state prevents automatic writes and is logged
without aborting print startup or cleanup. Manual command failures are reported
as command errors. The helper never exports or resets GPIOs. The root-owned stock screen bridge
delegates ownership of only `/sys/class/gpio/gpio76/value` to the stock Klipper
user (`t13dp`) and restores that permission if the GPIO is re-exported. Direction,
export control, and other GPIOs remain untouched.

Stock 1.1.13 binary inspection identifies GPIO2_B4 at
`/sys/class/gpio/gpio76/value`, active high. The home-page light callback uses
`set_GPIO2_B4_high` / `set_GPIO2_B4_low`. `update_common_status` reads the GPIO
every 50 updates, changes `led_on`, and refreshes the icon, so the icon should
follow physical illumination on its next poll.

#### Attention signal

`wmp_case_light` provides an attention signal for features that wait on the
user. While requested, the light
is toggled away from its resting state in a repeating pattern: opposite for
0.5 s, resting for 0.5 s, opposite for 0.5 s, resting for 1 s. The resting
state is the state the rules above give at that moment, so a lit case blinks
off and a dark case blinks on. The saved light preference is not changed, and
the light returns to those rules when the request is released or Klipper
restarts.

The signal has its own saved setting, enabled by default, stored as
`wmp_case_light_attention` in the same managed variables file:

```gcode
SET_CASE_LIGHT_ATTENTION ENABLE=0
SET_CASE_LIGHT_ATTENTION ENABLE=1
```

When disabled, requests are ignored. The setting is not shown on the
touchscreen. `printer.wmp_case_light` reports `attention_enabled` and
`attention_active`.

#### Attention alerts

`wm_material` (wmp_attention.py) uses the attention signal whenever WM+ waits
on the user:

| Wait | Alert starts |
|---|---|
| Hand-fed Load | the nozzle is hot and filament is expected at the head sensor |
| Hand-fed Unload | the tip is formed and the filament is to be pulled out |
| Pause | M600, a runout on the paused head, or a head change fault |
| openACE | `openace_ui.attention` is set |
| Calibration | an attempt has waited for review for 10 s |
| Bed clearance | a platform stall or a blocked bed clearance waits for the user |
| Nozzle scrub | the scrub prompt (`_WMP_SCRUB_ATTENTION VALUE=1`) |

While a wait alerts, the case light blinks, the waiting head's RGB LED
(`T<N>_RGB`) flashes amber, and the head shakes (below). When the alert
ends the LED shows the vendor colour for that head's filament sensor: blue
with filament, red without. While `printer.openace.operation` or
`openace_ui.busy` is set, openACE drives the head LEDs, so no head LED flashes
and a running flash stops at once, leaving the LED to openACE.

Any user action ends the alert: a door opening or closing, filament pushed
into any head, a screen tap (the screen posts `wmp/attention/ack`), or the wait
ending. `_WMP_ATTENTION_ACK` does the same from the console. A wait still
active 5 minutes after an ack alerts again; each ack restarts the 5 minutes.
The ack only stops these signals; openACE's own attention record is unchanged.
While a print runs, the waits are read every 1 s instead of every 0.5 s.
`printer.wmp_attention` and the `wmp_screen` field `attention` report
`active`, `owners` (waits alerting), `waits` and `shake`.

The head shake moves the mounted head back and forth along X (Y when X has
less than 1 mm margin to its limits) at 34 Hz in two bursts of 16 strokes
(about 0.25 s each) with `M400` and a 200 ms dwell between them; each burst
ends where it started. Each stroke is `accel / (16 × 34²)` mm, run with
`MINIMUM_CRUISE_RATIO=0`; the acceleration and cruise ratio in use are restored
straight after, also when a move fails. Input shaping is left on. The owner
chose 34 Hz and the pattern by ear (2026-12-09); at 45 Hz the frame resonates
and the whole printer shakes. The shake acceleration is above the printing
`max_accel` and never above 12000 mm/s².

| Strength | Acceleration | Stroke |
|---|---|---|
| `low` | 8000 mm/s² | 0.43 mm (±0.22 mm) |
| `normal` (default) | 10000 mm/s² | 0.54 mm (±0.27 mm) |
| `high` | 12000 mm/s² | 0.65 mm (±0.32 mm) |

The shake repeats every 2.5 s, once per case-light flash cycle, until the
alert stops; a shake that cannot run within 1 s (another command holds the
G-code queue) is skipped, not made up. Each shake has `M400` before and after
and is logged. It does not run unless X and Y are homed, a head is mounted and
locked, and no print is running or paused, no head change, homing, calibration
or openACE operation runs, and no Load or Unload is moving.

```gcode
SET_ATTENTION_SHAKE ENABLE=0
SET_ATTENTION_SHAKE ENABLE=1
SET_ATTENTION_SHAKE STRENGTH=low
SET_ATTENTION_SHAKE STRENGTH=normal
SET_ATTENTION_SHAKE STRENGTH=high
```

The settings are saved as `wmp_attention_shake` (on by default) and
`wmp_attention_shake_strength` (`normal` by default). `printer.wmp_attention`
reports `shake` and `shake_strength`.

A hand-fed Load that times out waiting for filament (3 minutes) turns the
heater off and reports `reason: "insert_timeout"` and
`retry: {head, action: "load", source}` in `filament_operation`; Retry sends
the same `WMP_FILAMENT_SEQUENCE` again, which reheats.

### Guided nozzle scrub

The [guided nozzle scrub](../docs/nozzle-scrub.md) mounts and heats each head
and moves it to a fixed position for cleaning with a wire brush before offset
calibration. Its position and temperature are optional settings of the
`[wmp_recovery]` section in `printer.cfg`, read by
`klipper_extras/wmp_nozzle_scrub.py`; `offset_centre_spread`, in the same
section, is read by `klipper_extras/wmp_nozzle_touch.py`:

| Option | Default | Limits | Meaning |
|---|---|---|---|
| `scrub_x` | 150 | none | X of the scrub position, mm |
| `scrub_y` | 2 | none | Y of the scrub position, mm |
| `scrub_z` | 100 | 20 to 250 | Z of the scrub position, mm |
| `scrub_temp` | 160 | 0 to 170 | Nozzle target during the scrub, °C |
| `offset_centre_spread` | 0.030 | 0 or more; 0 disables | Largest accepted span of a head's measured gauge centres during offset measurement, mm: the best five of the six `Calibrated XY` centres on the worse axis (with three to five centres, the best all but one); a larger span flags the head |

```ini
[wmp_recovery]
scrub_z: 120
```

`scrub_x` and `scrub_y` are not range-checked when the configuration is read;
a position outside the axis limits is refused by Klipper when the move is
made, which stops the scrub. The move uses absolute coordinates with G-code
offsets set to zero. The scrub requests the [attention signal](#attention-signal)
while it waits for the user. The installed `printer.cfg` baseline sets none of
these options. Klipper must be restarted after a change.

The scrub's backend modules (`wmp_nozzle_scrub.py`, `wmp_nozzle_touch.py`,
`wmp_calibration_progress.py` and `wmp_calibration_outcome.py`) are part of
the backend helper set that unified-package installation of `config` and
`material` installs. The historical configuration installer does not install
them.

### Purge spot and dock lane

Filament service (standalone, hand-fed and openACE-owned load and unload) and
power-loss Continue purge at `save_variables` `purge_position` `[x, y]`, default
`[-13.0, 80.0]`. To use a bin elsewhere, change `purge_position` (and
`wipe_position` if the wiper moves too):

```gcode
SAVE_VARIABLE VARIABLE=purge_position VALUE="[-13.0, 285.0]"
```

A purge spot behind the dock lane is reached by first moving forward along Y to
`save_variables` `dock_lane_y` (default `260`) with X unchanged, then moving X,
then moving straight back along Y. Wipe moves go to the wipe Y before X. With the
default purge spot the moves are unchanged. A malformed `purge_position`, or a
`dock_lane_y` that is not a number within the Y travel, refuses the service with
a message naming the setting.

### Discarding a new bed mesh

`WMP_DISCARD_BED_MESH [PROFILE=default]` drops an unsaved bed mesh result without
a restart. It restores the saved `[bed_mesh <profile>]` from `printer.cfg` in the
pending `SAVE_CONFIG` data and leaves other pending changes queued. If the
discarded mesh was active, the saved mesh becomes active; with no saved mesh,
compensation turns off. It replies "There is no unsaved bed mesh to discard." when
nothing is pending and "This mesh is already saved." when the pending values equal
`printer.cfg`. Nothing is written to disk. The screen's **Discard** uses it.

### Startup, print end, and cooling

The startup purge runs on the plate's left edge at X0, Y100–150. The previous
front-edge position could strike the front panel. The earlier Y2 workaround is
superseded by this left-edge route.

After Finish or Cancel, the bed moves to the configured physical Z target,
with at least the configured downward clearance, capped at the bottom endstop.
It never raises the bed as part of print cleanup. The defaults are target
**Z125 mm** and minimum drop **50 mm**: Z2 finishes at Z125, Z100 at Z150,
and Z275 at Z300.

Add these variables to your own included configuration file, or edit your
existing user overrides. Do not edit the generated `wmp-screen-runtime.cfg`:

```ini
[gcode_macro PRINT_END]
variable_bed_drop_target_z: 125.0
variable_bed_drop_minimum: 50.0
```

Updates preserve explicit user values. For an immediate, nonpersistent change
from the console (no restart):

```gcode
SET_GCODE_VARIABLE MACRO=PRINT_END VARIABLE=bed_drop_target_z VALUE=125
SET_GCODE_VARIABLE MACRO=PRINT_END VARIABLE=bed_drop_minimum VALUE=50
```

Both settings must be finite, nonnegative millimetres. Setting both to zero
turns automatic lowering/parking off.

Both paths clear the old mesh before calculating physical clearance. After
lowering has drained, a homed, confirmed attached head parks beside the left
scrubber using the shared hot travel rate. Finish retains its wipe; managed
Cancel performs no wipe, extrusion, pickup or homing. Unreferenced axes,
unconfirmed attachment, active coupling/fault flags or no available downward
clearance skip parking. Z-only clearance remains available when X/Y are unhomed.
`PRINT_END` leaves its SD reader to reach EOF; cancellation resets the file and
clears native pause flags. Cancelling before an actual SD print dispatches
performs no cleanup movement.

Final cooldowns in `NOZZLE_PREPARE` and `POP` wait only until temperature falls
below their upper limits (102.5°C and 104.5°C). An undershoot does not require
reheating. Other heating, probing, and wipe-temperature waits retain their bands.

The auxiliary-fan cooling detour was removed after measurements found no benefit
over the part fan alone. See [the experiment](../docs/cooling-assist.md).
For standalone WM+, `START_PRINT CHAMBER=<temperature>` uses the slicer's chamber
target. A zero or omitted target skips chamber preparation. With a positive target,
startup waits before meshing until the chamber is within 1°C and the bed within
2°C of their requested temperatures, with both doors closed, for 60 continuous
seconds. A temperature deviation or opened door restarts that hold. If door sensing
is unavailable, the progress screen asks you to check the doors manually.

Set `START_PRINT.variable_chamber_stability_seconds` to change the default hold,
or pass `CHAMBER_HOLD=<seconds>` for one print. `CHAMBER_HOLD=0` skips the timed
hold but still waits for temperature and closed-door conditions. The touchscreen
shows numbered preparation steps; closing that view does not cancel the print.
Separate `M141`/`M191` chamber commands remain available.

### Motion limits and bottom-Z recovery

The WM+ maximum acceleration is 5,000 mm/s², reduced from the vendor's 20,000.
The test printer's shaper fits suggested roughly 2,600–4,400 mm/s² limits; those
results are specific to that machine. Its historical X/Y shaper values are not
installed on other printers because saved calibration is preserved.

The required `wmp_recovery` helper tracks actual Z homing. It invalidates that
reference when the Z motor is disabled or Klipper restarts. Assigning software
coordinates cannot mark Z as physically homed. Tool selection with no valid Z
reference homes the bed to the bottom before X/Y homing and pickup.

When the bed fails to lower during Z homing (a ZRU-C016 Platform lowering error
during the homing seek, or the bottom switch not reached by the WM+ bottom seek),
the XYZ tab offers **Raise bed 25 mm** after Klipper is Ready. It is not offered
just because Z is unhomed. While that clearance record is open, `G28 Z` and `G28`
home Z to the bottom only. A completed Z home clears the offer. Clear the
obstruction, often purge filament on a Z screw, before homing.

Recovery restores the exact print mesh, probing head, offsets, and tool mapping.
It shuts Klipper down if required saved information is missing or mismatched,
blocking later touchscreen motion requests. The vendor's later return still has
clearance and checkpoint limits; see the [recovery guide](../docs/print-mesh-recovery.md).

## Direct configuration transfers

Prefer `tools/deploy.py install config`, which also checks required helpers.
`utils/config_sync.py` is the lower-level transfer tool and does not install Python
modules or run the deploy tool's full installation checks:

```bash
uv run python utils/config_sync.py diff
uv run python utils/config_sync.py diff --patch
uv run python utils/config_sync.py pull /tmp/printer-config
uv run --with jinja2 python utils/config_sync.py push
uv run --with jinja2 python utils/config_sync.py push macros.cfg
```

Push backs up replaced files as `<name>.wmp-backup-<timestamp>`, uploads changes,
and checks that Klipper returns to Ready after restarting. `--no-restart` uploads
only. Direct push checks for a running print; use the deploy wrapper for its
stronger paused-print and uncertain-state checks.

If Moonraker is unavailable, SFTP can transfer files:

```bash
uv run --with paramiko --with jinja2 python utils/config_sync.py --ssh push --no-restart
```

Put `--ssh` before the subcommand. Restart and readiness checks still need
Moonraker. Review the target state yourself before using this fallback.

## Firmware updates and baseline maintenance

The baseline is a sanitized installed-model snapshot with verified vendor changes
applied. It preserves model-specific includes and reference files absent from
factory packages. Earlier baselines remain in `stock_1.1.12/`, `stock_1.1.08/`,
`stock_1.1.04/`, and `stock_1.0.71/`.

For a future update, archive the old stock directory, compare the vendor package,
then merge verified changes into stock and WM+ live configuration. Keep WM+ edits
in live with markers:

```text
# >>> wondermaker+ begin: <change-id> (<origin>)
# Why: <reason>
...
# <<< wondermaker+ end: <change-id>
```

Vendor-macro patch inventory (re-check each on every firmware re-baseline):

| Change id | File and macros | Purpose |
|---|---|---|
| `stop-points` | `macros.cfg`: `START_PRINT` | `_WMP_STOP_POINT PHASE=<phase>` calls at eight phase boundaries and `_WMP_STOP_WAITS ENABLE=<0 or 1>` around the probe-nozzle preheat, bed wait and purge-position nozzle wait, so a pending print Cancel stops there instead of after the macro finishes |

The `stop-points` lines patch only the vendor `START_PRINT` body. Heat-wait
interruption is not a macro patch: the `TEMPERATURE_WAIT` wrapper in
`klipper_extras/wmp_stop_points.py` acts inside the `_WMP_STOP_WAITS` region. Bed mesh
interruption is not a macro patch either: the same module wraps `_move_next` on the
vendor `ProbePointsHelper` owned by `bed_mesh` (`extras/probe.py`). After a
re-baseline, confirm `bed_mesh.bmc.probe_mgr.probe_helper` still exists and
`ProbePointsHelper.start_probe` still raises the head before `_move_next`. Also, confirm the marked blocks still sit at the same phase boundaries in
the new vendor `START_PRINT`, confirm vendor `M190` and `M109` still wait through
`TEMPERATURE_WAIT`, confirm no macro overrides `TEMPERATURE_WAIT` (the managed
loop re-implements it inside the open region), and re-run
`uv run --with jinja2 python tools/validate_klipper_config.py`. A changed vendor
`START_PRINT` also changes the digest pinned in
`klipper_extras/wmp_recovery_file_envelope.py`; requalify it.

Compare changes with `diff -r config/stock config/live`. Klipper rewrites
`SAVE_CONFIG`, so saved calibration cannot use these comment markers.

The migration helper creates a candidate for review:

```bash
uv run python tools/update_config_base.py OLD_STOCK NEW_STOCK LIVE --output /tmp/wmp-candidate
```

The output directory must be new. The tool excludes machine-owned data and reports
conflicts, file additions/removals, and lost change markers. It does not modify
stock/live or install firmware. Exit 1 means review remains; exit 2 means an input
or tool error and no candidate is published. A clean text merge does not verify
printer motion.

Firmware records: [1.1.13](../docs/firmware-1.1.13.md),
[1.1.12](../docs/firmware-1.1.12.md), [1.1.08](../docs/firmware-1.1.08.md).

## Touchscreen actions that can replace settings

The vendor's toolhead-count setup replaces `printer.cfg` with a factory template
and blanks tool-board CAN identifiers. Restore your own identifiers and calibration
from backups before reapplying WM+; its sanitized references cannot recover them.

Screen resonance calibration replaces saved input-shaper values. Other calibration
flows also rewrite `SAVE_CONFIG`; compare configuration afterward.
Tool-offset calibration disables X/Y motors, so those axes need homing again.
The screen's resume flow can override saved nozzle temperatures.

Firmware analysis also found plain-HTTP update downloads, an unattended boot-image
update triggered by USB `boot.img`, and a connectivity check to a personal Gitee
repository. These are vendor behaviors, not WM+ configuration changes.

## Earlier contributions and proposals

The vendor has incorporated the older load-wipe and print-end changes, and changed
the resume behavior that required the old paused-homing gate. WM+ retains the later
print-end clearance/wipe improvement described above.

The community WonderSync filament-sync module remains separate and experimental;
it was not imported. Historical proposals and decisions are in
[the design record](../docs/design-ideas.md).

### Failed docking and release

WM+ stops a tool change when docking or release fails (`fail_flag = -3`).
It preserves the failed head and refuses automatic retry homing and subsequent
Home/Take/Park commands until the physical situation has been checked and
reconciled. The dock settling dwell is drained before reading its switch;
release is checked while stationary before carriage retreat. This prevents
a failed release from turning into an X/Y homing attempt with a constrained
carriage. It does not replace mechanical inspection or dock calibration.

### Standalone tool-change failure retries

In the local standalone candidate, any nonzero tool-change fault stops the outer
change/park retry before it clears the fault or rehomes. Direct LOCK and its
nested checks also refuse an existing fault. A new coupling failure records -2
and stops before another stroke; failed pickup stops before the stock UNLOCK
recovery action. Successful travel and feedrates remain unchanged. These guards
apply with wm_material loaded and neither openACE nor AFC present; they do not
replace either other owner's recovery policy. The existing -3 trapped-dock guard
continues to apply to all owners. Standalone LOCK/UNLOCK also use the WM+ actuator helper, which propagates homing
failures before a post-stroke and verifies fault persistence. The installer requires
that helper command. Mechanical and installed qualification remain tracked in the
UI completion checklist.

### Normal homing with a mounted head

Ordinary full G28 uses the sensor-confirmed mounted head as its Z reference,
avoiding a tool change just to home. With an empty carriage it uses the existing
probe reference (normally Head 1). START_PRINT sends an explicit physical
P parameter to G28 so its configured first-print-tool selection takes priority.
The saved probe_tool tracks the chosen datum for later relative tool offsets;
ambiguous attachment stops homing before motion. Print recovery retains its
separate bottom-Z and restored-mesh path.

### Status cost

`_WMP_STATUS_COST [COUNT=20] [PROFILE=1]` times `get_status` of `wm_material`,
`wmp_screen`, `wmp_recovery`, `wmp_attention`, `openace` and `openace_ui` (the
installed ones) and reports milliseconds per call and the JSON size of each. It
only reads status; it moves nothing and changes nothing.
With `PROFILE=1` it also runs Python's profiler over `wm_material`, logs the
25 functions with the most cumulative time to `klippy.log`, shows the top 8, and
times the filament settings read (`_profiles()`, and a bare read with sha256 of
`wmp_filaments.json`) on its own. It also times the `wmp_screen` 0.25 s tick work
(`observe`, in a fresh status publication each call, as the timer runs it) and,
with `PROFILE=1`, profiles it the same way. `PROFILE=1` also logs who calls `deepcopy` in that tick and
reports how many of its keyed caches missed.

The `wmp_screen` tick runs every 0.5 s at idle and every 0.25 s while anything
is happening: a filament or head operation, a print running or paused,
preload holding or loading, an attention alert, calibration or homing, an open
door, or within 2 s of a filament sensor change or a screen command.
