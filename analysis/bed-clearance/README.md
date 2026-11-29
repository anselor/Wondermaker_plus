# R4 guarded bed lift prototype

The testable adapter uses the pinned vendor HomingMove contract and the nozzle
probe's endstop. It owns no printer commands. The caller must hold exclusive
motion ownership, confirm the bed is near the bottom and ensure the attached
nozzle is already over a clear plate. The prototype temporarily permits only its
own Z motion, samples the armed probe before every segment and clears Z homing
on exit. Stop is checked between segments. The prototype uses 2 mm segments at
2 mm/s. The caller may request a halfway lift (about 150 mm from the bottom
on stock travel) or higher, within independently verified upward travel. These
are relative distances because the starting Z coordinate is unknown. Travel,
speed, and sustained probe arming need physical qualification.

## Recovery flow

The offline controller exposes the messages, available actions, and distance
from completed lift segments. It covers the missed-switch prompt, explicit
clearance confirmation, lift/Stop, contact, Raise More and Home Z. It targets
150 mm on the first lift and offers another 25 mm afterward. A Stop before
halfway lets the user request the remainder. Each request rechecks the
upward travel budget from the current physical position.

## Remaining R4 integration

- Capture bottom seek outcomes at the native endstop wait boundary. Stock
  1.1.13 returns zero for a completed wait without a switch trigger and raises
  for a communications timeout. HomingMove can present both as ZRU-C003.
  Preserve shutdown for faults, ambiguous outcomes, and errors before or after
  a seek. Normal vendor G28 also disables motors on error, so retained XY
  position must be checked again before offering a lift.
- Design the attended recovery state and one-shot lift admission. Establish XY
  clearance after motor-off before allowing any carriage motion, and verify
  attachment without mounting a new head in unknown clearance. Clear the
  recovery state on restart, competing motion, or successful normal homing.
- Verify physical motion, probe arming, contact stop and overshoot, release
  after contact, and cancellation on a standalone printer. A completed lift
  leaves Z unreferenced and normal homing is required before printing.

Run the host checks with
`PYTHONDONTWRITEBYTECODE=1 python3 -m unittest discover -s analysis/bed-clearance -v`.
