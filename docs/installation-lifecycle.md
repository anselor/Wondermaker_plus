# Installation, updates and factory removal

This lifecycle applies to the R5 installer. Updates are supported from R4 or from a
stock printer. It restores factory software
and executable configuration while preserving machine geometry and calibrated
hardware settings. It does not flash MCU firmware or reset Wi-Fi credentials.
Uploaded G-code and user material/profile data are separate from installed code.

## Updating selected components

Use SSH and component selections with the unified package:

```sh
uv run --with paramiko --with jinja2 python tools/deploy.py install config --preflight-only
uv run --with paramiko --with jinja2 python tools/deploy.py install config
```

The unified `config`, `material` and `preload` components form one matched
installation group. Selecting any one automatically includes the others,
`moonraker` and `touchscreen` (the screen bridge at `/wmp-screen/`, used for
snapshots and remote taps). This also makes a partial config selection work on a fresh stock
printer, where the required light/screen patch does not exist yet. Independent
`touchscreen`, `shaper` and `moonraker` selections remain supported. The installer prints implicit additions and checks
the complete selection before publishing anything. Unchanged helper content is
not rewritten. Config is merged through a managed behavior include that keeps
hardware files, tuning, calibration and edited WM+ macros. A printer with
openACE or AFC configured is merged the same way.

A normal install needs no flags:

```sh
uv run --with paramiko --with jinja2 python tools/deploy.py install preload
```

The pipeline: refuse while `print_stats` is printing or paused (or when the
printer API cannot answer and Klipper is running); check every selected
component without writing; publish each component and keep an in-memory
rollback list; restart the screen and Klipper; check the head-config guard in
the running screen and wait for Klipper Ready; on any failure, undo the list in
reverse and restart. A screen.so older than its UI sources and a backend that
differs from the screen's contract are reported as warnings.

## What stays on the printer

WM+ keeps one stock baseline per component. It is captured on the first install,
carried unchanged through updates, and deleted only after that component's
uninstall has restored stock:

| Component | Stock baseline |
|---|---|
| `config`, `material` | `~/klipper/klippy/extras/.wmp-helper-ownership.json` (original helper bytes; shared) |
| `preload` | `~/wmp/.wmp-preload-ownership.json` (original screen service files) |
| `moonraker` | `~/wmp/backups/moonraker-<patch>-managed/` (`original.py`, receipt, service journal) |
| `touchscreen` | `/opt/wondermaker_plus-transactions/factory-baseline` |
| `shaper` | `~/wmp-shaper-backport/manifest.json` and the stock file copies |

Config has no printer-side baseline: uninstall rebuilds stock behaviour from
`config/stock` and `config/provenance/legacy-behavior.json` in the checkout.

An update replaces WM+ files in place. During one attempt the installer keeps an
in-memory rollback list plus that attempt's preload stage, config backup and
touchscreen journal on the printer. When the attempt ends, successfully or with
a confirmed rollback, it deletes them, together with these leftovers from
earlier WM+ releases:

- `~/printer_data/config/.wmp-config-backup-*` that are published or rolled back;
- `~/printer_data/config/.wmp-defaults-*.json` that are complete or rolled back;
- `~/klipper/klippy/extras/{wm_material,wmp_}*.wmp-backup-*` and `*.wmp-upload-*`;
- `~/wmp/preload-stage-*`, `~/wmp/preload-legacy-originals-*`, `~/wmp/preload-factory-restore-*`,
  `~/wmp/.wmp-preload-prior-*`;
- state files that `klipper_extras` no longer reads or writes, in
  `~/printer_data/config` and `~/TM_T1/bin`: `wmp_print_cancel.json`,
  `wmp_filament_operation.json`, `wmp_openace_filament_service.json`,
  `wmp_toolhead_operation.json`, `wmp_extruder_service.json`,
  `wmp_recovery_attempt.json`, `wmp_recovery_retirement.json`,
  `wmp_calibration_save.json` and `wmp_probe_save.json` (each with its
  `.<sha256>.ack` and `.<sha256>.record` files),
  `wmp_recovery_{attempt_original,retirement_archive,archive}_<sha256>.json`,
  `.wmp-head-migration-<32 hex>.json` and `.wmp-identification-<32 hex>.json`;
- copies made by hand during development deploys:
  `~/printer_data/config/*.wmp-resume-<32 hex>.bak` and `~/printer_data/config/wmp_*.json.stale-<YYYYMMDD>`;
- `~/wmp/backups/moonraker-*-managed/retired-*`;
- `/opt/wondermaker_plus-transactions/<id>.json` (applied or restored), `<id>.reconcile`, `<id>.retired`;
- `/tmp/wondermaker_plus-<id>/`.

State of an attempt that is still interrupted (a `prepared` journal, or a
rollback that could not be confirmed) is kept until the next install or
uninstall finishes or undoes it before doing anything else.
User files, the user edits that the config merge keeps, and backups of user
files made by older releases (`printer_data/config/*.wmp-backup-*`) are never
deleted. The cleanup code is `tools/printer_cleanup.py`.

## Removing components

Check the intended removal first:

```sh
uv run --with paramiko --with jinja2 python tools/deploy.py uninstall all --preflight-only
uv run --with paramiko --with jinja2 python tools/deploy.py uninstall all
```

Preflight does not remove components or restart services. It checks all selected
components before the first removal. An unresolved edited dependency or original
stops removal. Removing a component also removes what depends on it: `material`
includes `config`, and `config` includes `preload`.

After each component is back to stock, its baseline and every remaining WM+
record for it are deleted, and `~/wmp` is removed once it is empty. Filament
data (`wmp_filaments.json` and related files) and the commented `wm_material.cfg`
stay for a later reinstall.

The removal order restores configuration before restarting the stock screen.
Recognized legacy inline r3/r4 macro behavior returns to the vendor behavior;
hardware sections, extruder calibration and `SAVE_CONFIG` tuning stay intact.
Known published daemon configuration is restored and its daemon restarted.
Unknown user daemon configuration is preserved. Generated files with no custom
sections are removed, with their prior bytes retained in the recovery receipt.
Custom sections are preserved; active unproven WM+ dependencies cause an
incomplete result rather than silent success.

The screen bridge restores original files, service states, webcam identity and
recorded timelapse selection. Its explicit uninstall uses the same transaction
machinery as rollback. A "Touchscreen" webcam defined in `moonraker.conf` is left
as found, with one line saying so. A screen-bridge file changed after WM+
installed it is kept as it is and named in the output; the rest is restored.
An nginx backup is accepted only when the exact WM+ insertion explains the
current file. API failures stop removal.

The shaper restore verifies every backup against the supported vendor source
before replacing any source file, then rebuilds the helper and restarts Klipper.
Retired preload names are tracked and are not loaded into a new screen process.
Factory removal restores original resources rather than reinstalling an earlier
WM+ binary.

## Older releases

Uninstall rebuilds stock behaviour from an inert catalog of executable-option and
helper hashes from published R4 ancestry, including r3
(`config/provenance/legacy-behavior.json`). The vendor's active-config and
factory-reset macro variants are both recognized from the retained 1.1.13
payload. Unknown edits are not classified by a filename or WM+ marker alone.

Release maintenance regenerates the catalog from the last published R4 commit
before retiring previously shipped helpers:

```sh
python tools/build_legacy_config_catalog.py --published-ref COMMIT
```

A printer with WM+ libraries but no preload ownership inventory has an install
older than R4. The installer refuses it; uninstall that build with its own
checkout first. See [installation recovery](installation-recovery.md) for
interrupted runs.

## Verifying the factory motion baseline

Before comparison prints, while idle:

```sh
uv run --with paramiko --with jinja2 python tools/verify_factory_state.py --output factory-state.json
```

This sends no G-code, restarts no service and reads no MCU flash. It checks 23
retained vendor motion source hashes, 17 critical macro contracts, the stock
screen binary, absence of mapped WM+ libraries and active WM+ configuration,
and that the live helper matches the current rebuilt helper. It also checks
that Klipper started after source restoration. A failure means the comparison
baseline is unverified; investigate it before printing.

This verifies the stated motion/software scope, not every file in the operating
system. It preserves the distinction between vendor software and user tuning.
Inactive receipts, material data and archives do not mean WM+ code is running.
