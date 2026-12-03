# Setting up openACE with WM+

This guide describes the integration candidate. It is not a release or installation
instruction. The current candidate includes first-swap clearance discovery;
the complete setup-to-print workflow is still awaiting hardware acceptance.
See [release readiness](openace-release-readiness.md) for the current build and limits.

WM+ includes its openACE integration in the normal UI. With openACE absent, the
Filaments page presents standalone controls. With openACE installed and reporting
status, it also presents ACE discovery, units and slots. Installing openACE does
not transfer physical printer settings, heating or head controls out of WM+.
openACE manages filament identity and coordinates ACE-backed filament movement.

## Adopt and assign a unit

1. Connect the ACE. Open Filaments and review the discovered device. Adopt the
   intended device using its stable USB identity. A saved registration and a
   connected, usable unit are separate states; inspect the resulting status.
2. Open the unit's settings. Choose a head for each slot, use the all-slots option
   when all four feed one head, or leave unused slots Unassigned.
3. Review the tool changes before saving. Tool numbers are slicer identifiers;
   unrelated tool numbers remain unchanged. Removing an assignment removes its
   corresponding route. Save unit-name changes separately from assignment changes.
4. Wait for saved assignments to appear. If the result is uncertain, inspect or
   refresh the existing result before attempting another edit.

## Set filament identity and use a slot

Open a slot to set its filament material, brand and colour. Save and check the
resulting identity before loading. These values are stored by openACE. Changing
material selects WM+'s default loading temperature for that material; editing only
brand or colour preserves the existing temperature and other profile fields.
The current source adds a Load temp field. It shows the saved temperature or the
material default; the keypad shows the permitted profile range. Enter a
temperature, then save the slot settings; this does not heat the nozzle. Values must be from 1 to 350 C and within
any existing profile temperature bounds. The owner still checks the physical
heater and operation requirements when loading. Choose material before entering
a custom temperature: changing material discards that draft temperature and uses
the new material's default. Imported profile selection and editing temperature
bounds remain WM+ UI work; openACE already accepts those settings. Physical nozzle diameter and nozzle material remain in WM+'s
head/nozzle settings and are separate from filament identity.

Use Load or Unload from the slot controls. Review the selected head and source,
then submit the operation. Choosing another slot on an already loaded shared head
requires unloading the departing source as part of the switch. Watch the retained
operation result; use Continue only when the operation offers it. Closing a dialog
does not stop movement. Stop and the later result refer to that same operation.

The ACE overview also shows head-specific notices for unfinished operations
reported by openACE. A notice explains the affected head; it does not clear the
condition or disable unrelated head controls. Load/Unload still obtains a current
review from openACE before starting. When status is unavailable, wait for fresh
status rather than treating an absent notice as a cleared condition.

The current backend candidate provides a normal first-swap withdrawal procedure
and learns clearance for later swaps. Preserve existing calibration and inspect
the actual operation result. If an installed version still refuses with “no
qualified withdrawal/park procedure”, check that the matching backend candidate
is installed; repeated commands or slot reassignment do not repair that mismatch.

## Advanced feed-path settings

The native unit editor currently handles names and slot-to-head assignments. It
does not yet edit advanced unit, source or capture settings. The public openACE
console interface is the available setup path for supported unit/source fields:

| Address | Command | Settings |
| --- | --- | --- |
| Unit | `OPENACE_UNIT_SET UNIT=<unit-id> <FIELD>=<value>` | `ASSIST_MODE`, `FEED_SPEED`, `RETRACT_SPEED`, `MAX_FEED_MM` |
| Slot | `OPENACE_SOURCE_SET UNIT=<unit-id> SLOT=<slot-index> <FIELD>=<value>` | `PATH_CLEAR_MM`, `UNLOAD_MODE`, `FEEDER_HOLD_MM`, `FEEDER_TO_INLET_MM` |
| Saved slot override | `OPENACE_SOURCE_RESET UNIT=<unit-id> SLOT=<slot-index> FIELDS=<field-list>` | Remove only the named saved settings |

The angle-bracket entries are placeholders, not commands to paste unchanged.
Console slot indexes are zero-based: screen Slot 1 is `SLOT=0`. Use the unit ID
shown in its settings, not its editable display name. Speeds use openACE's 1–100
scale; they are not printer extruder speeds in mm/s. Distance fields are in mm.
Use values supported by the actual installation and the openACE setup guidance;
adoption and route assignment do not measure these distances.

The published source-settings interface requires `FEEDER_TO_INLET_MM` to exceed
effective `FEEDER_HOLD_MM`. Declaring that geometry does not create qualified
measurement or completed-withdrawal history. `UNLOAD_MODE` accepts `pairs` or
`rollback_assist`; these settings do not substitute for successful withdrawal and clearance evidence.

Read back `printer.openace.unit_settings` and `printer.openace.source_settings`
through object status after a save. These expose effective values and origins.
Explicit configuration-file values override saved fields, so a successful saved
edit or reset need not change the effective value. Settings edits do not create
tool routes or load filament. Perform setup while idle; openACE can refuse changes
for loaded, held, stopping or job-owned resources.

## Prepare a print

Check that slicer tool numbers match the reviewed routes, review the file and
options in WM+, then start through its normal print controls. Print preparation
must complete for every required source, including any shared-head unload/switch.
A successful adoption, mapping save or individual Load does not establish that the
current candidate can complete preparation. Fresh setup, retained Unload, source
swap and a full print remain the joint acceptance sequence.
