# R4 guarded bed clearance

A standalone touchscreen Home Z or Home All request opts into clearance
recovery. Only a clean first bottom seek that returns no switch trigger can
offer the recovery panel. The other paths retain normal fault handling.
The panel confirms that there is sufficient upward travel and an unobstructed
carriage path, then homes XY if necessary and centers the attached nozzle.

Klipper guards each 2 mm lift with the armed nozzle probe at 2 mm/s and
reports completed segment travel. The first request targets 150 mm from the
reported near-bottom obstruction. After a Stop, Raise More finishes the
remaining distance toward 150 mm. After 150 mm, it requests another 25 mm
with renewed clearance confirmation. Probe contact ends the lift. Z remains
unreferenced until an explicit Home Z succeeds. Ticket and sequence checks
bind Start, out-of-band Stop, and Home Z to the current recovery.

The confirmed upward distance is a user observation. There is no absolute Z
measurement after a failed seek. Standalone qualification must verify carriage
clearance, probe arming across repeated segments, contact and overshoot, user
Stop boundaries, and normal homing after removing the obstruction.

For the vendor **ZRU-C016** platform-lowering stall, Klipper shuts down as
usual. On an idle standalone printer the touchscreen offers **RESTART**.
An explicit firmware restart carries a one-use, short-lived hint into the new
Klipper instance and presents the same guarded lift for review. The new
instance first offers a 25 mm lift, followed by a separate review to continue
toward 150 mm. The operator stays at the printer, watches the bed, and has
Stop available during the lift. The printer must pass the normal idle, attachment, and confirmed
clearance checks before any motion. Active print stalls and unrelated shutdowns
keep their usual recovery behavior.

Run the backend host checks with
`PYTHONDONTWRITEBYTECODE=1 python3 -m unittest discover -s analysis/bed-clearance -v`.
The native lifecycle harness exercises the touchscreen command and status
round trip.
