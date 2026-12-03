# Per-unit ACE environment and drying

Each ACE unit has independent temperature, duration, Start/Stop and environmental
readings. Orange sun means status confirms drying; gray means confirmed stopped.
Unknown or stale status is explicit. Stopped does not imply cool.

## Public contract

The supplied offline candidate exposes `printer.lookup_object('openace').dryers`.
WM calls only this public port, on the Klipper reactor without a G-code mutex:

- `start(request_id, unit, temperature_c, duration_minutes)`
- `stop(request_id, unit)`
- `lookup(request_id)`
- `status(unit)`

Start/Stop return JSON receipts with `request_id`, `unit`, `temperature_c`,
`duration_minutes`, `state`, `reason` and `session`. States are pending,
acknowledged, refused and unknown. Acknowledged means the device accepted the
command; it is not confirmation of heating or cooldown. Repeating the same ID
and parameters does not repeat the command; changing parameters is refused.
The producer retains 128 receipts. Missing lookup after eviction/restart cannot
justify recreating a Start request.

Status includes unit, session, supported, connected, limits, state,
temperature_c, humidity_percent, target_c, remaining_minutes, duration_minutes
and sample_age_s. States are stop, starting, keeping, stopping, ptc_error,
ntc_error and unknown. Missing, malformed, disconnected, obsolete or older than
15-second observations become unknown/null. UI limits come from this status.
The initial ACE2 contract accepts integer temperatures 15–65 C and durations
1–1440 minutes. ACE1 control is explicitly unsupported.

Start takes a fresh device reading and refuses running, transitioning, faulted
or unreadable dryers. Reconfiguring an active cycle is unsupported: Stop,
observe the result, then deliberately Start a new cycle. Stop is independently
available while a Start status read is pending and supersedes that Start.
Disconnect, replacement or timeout yields unknown without resend. A device may
continue its timer after host disconnection.

The owner never enables auto_roll, runs filament motion, changes printer heaters
or resumes printing through this API. WM must not access driver or hardware
codec internals.

## WM implementation and acceptance

The native per-unit dialog is connected through a dedicated asynchronous worker
and WM reactor endpoints. Start/Stop use independent request IDs, and missing
replies use lookup without reissuing commands. Stop supersedes an unsent Start;
already-dispatched requests precede Stop on the dedicated transport, independently
of filament movement and G-code. Repeated Stop clicks retain the same request.

Target and duration use the existing keypad with public limits, including the
four-digit 1440-minute duration. No material-specific temperature is guessed.
The view shows humidity, current temperature, reported target and remaining/total
cycle minutes separately from editable settings. The sun is orange only for
observed starting/keeping, gray for observed stop, and neutral for unknown.
Acknowledgement appears as a command result, never as a replacement for status.
Device/session changes clear drafts and obsolete receipts. Stale and unsupported
units cannot Start; Stop does not require Start's idle-state conditions.


The public packet is
`/home/anselor/openace-review-artifacts/dryer-binding-fix-20261114/README.md`, with
`pairing.py` and exact hashes in `receipt.json`. The factory uses the actual
producer host, driver and emulated serial transport. It does not model thermals
or establish hardware/deployment acceptance. Both candidates still require
matching release qualification and printer acceptance.
