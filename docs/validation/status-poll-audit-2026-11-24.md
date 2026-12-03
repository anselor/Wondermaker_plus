# Touchscreen idle status audit — 24 November 2026

Scope: WM+ at `a3720aa`. The openACE agent owns its provider implementation.
This is a source audit and local candidate, not a released or installed change.

## Evidence and attribution

The supplied passive screen capture recorded 15 HTTP reply bodies totalling
348,250 bytes in 12 seconds: 29,020.83 bytes/s. Its independent six-sample idle
comparison measured 23,216–23,218 bytes per reply. Per-object sizes reported there:

| Object | Reported bytes | Why WM+ requests it |
| --- | ---: | --- |
| `wm_material` | 8,789 | Loaded/present filament, attachment, operation and cancellation receipts, configuration and supported protocols |
| `openace` | 9,936 | Units/routes/identities, live loading/connection/blocked state, management, prompts and paused manual flow |
| `wmp_recovery` | 1,514 | Homing/calibration status, checkpoints, scrub/probe/identification progress and outcome receipts |
| Four extruders | 520 | Current/target temperatures and extrusion availability |
| Remaining objects | Small | Printer/job state, active head, door state, light preference |

Per-object JSON sizes use a different encoding/whitespace basis from whole wire
bodies; do not add these to claim an exact full response size. The two largest
objects account for about 81% of the reported complete response, or 83% of the
sum of reported per-object sizes. This is not solely an openACE issue.

Across those idle samples only heater temperatures, an openACE device ID counter,
and dryer sample age changed. This observation does not make presence, operation,
or recovery state static: another client or physical sensor can change them.
The older `activation-public-status.json` is suitable for a reproducible field
projection comparison, not for claiming the exact latest measured wire payload.

## WM+ request path

`native/runtime.hpp::worker_step` runs a combined objects query with a minimum
700 ms interval, even on idle Home. It requests the entire `wm_material` and
`wmp_recovery` objects. It explicitly selects a broad openACE field set, including
management/discovery/device diagnostics. `channel_.set_management_open(true)`
keeps the shared legacy consumer enriched even on Home.

The unified path calls `worker_.observe_status`, not `worker_.poll`: this source
path already shares one status response with legacy prompt/management models.
There is no evidence here of a second independent legacy status request. The
retained stock client's separate traffic is outside the supplied capture audit.
Object discovery is already cached with session/ownership invalidation. Metadata
lookups are background tasks bound to file selection, not an idle catalogue poll.

When Filament overview, procedure, or nozzle-editor content is visible,
`filament_details_needed_` also fetches `/printer/wmp/filament/details` each cycle.
Overview needs plans for Load/Unload buttons, so removing this request without
changing those consumers would disable them. The old endpoint returns full
material status, procedure plans and catalogue. The catalogue file is loaded once
and cached, but its contents are still copied and transferred each time. The R4
projection deliberately hides import/catalogue UI, so that transfer is unused.

## Field demand and cadence

The candidate's exact field lists are in `native/material_poll.hpp`.

| Data | Consumer / purpose | Candidate policy |
| --- | --- | --- |
| Backend session, owner, generation, identity revision/writability | Bind observations to backend/configuration; command admission | Every live observation |
| Attachment, filament presence and loaded state | Home filament panel, tool/filament controls, route eligibility | Every live observation; never supplied by configuration cache |
| Current/target nozzle temperatures, `can_extrude`, active extruder | Temperature display and extrusion controls | Every live observation, explicit heater fields |
| Job state and filename | Print/cancel/recovery admission and display | Every live observation, explicit `print_stats` fields |
| Filament/tool/print/cancel/recovery operation records and request sequences | Progress, resolving receipts, preventing conflicting actions, including externally started work | Every live observation in this candidate |
| Physical mapping, nozzle settings/save result, pause/resume/service positioning | Print routes and live service/admission state | Every live observation; these can change without an identity revision |
| Protocol capabilities, material choices, heater limits | Build available controls and bounded temperature editors | At initial bind, session/ownership change, nozzle-geometry change, or configuration rebind |
| Saved filament identities | Brand/material/colour and edit expectations | At initial bind or identity revision/writability change |
| Procedure previews / write permission | Load/Unload overview controls, procedure review, identity editor | Visible consumers only; 1.5 s maximum independent display cache while idle, invalidated by base-helper context changes |
| Catalogue/import choices | Deferred import UI | Never requested by the new screen-details endpoint |
| Calibration, identification, probe/scrub receipts | Progress dialogs, cancel admission, unresolved outcomes | Still live in this candidate; see remaining work |
| Door state and light policy | Calibration door acknowledgement and preference sync | Still tiny live fields |

Idle observations use a 1,000 ms minimum interval. Active work and detail demand
retain 700 ms. The existing 2 s action-freshness and 4 s display boundaries are
unchanged. This is a small cadence reduction, not a general multi-second delay
on operation/cancel observation. First observation, disconnected/rebind paths,
and unknown jobs remain on the faster path. External operation starts are still
observed through the global live query.

Configuration is never used to refresh presence, progress or timestamps. A new
session, owner, identity revision, writable state or active nozzle geometry requires matching configuration
before publishing the enriched observation. Config fetches validate their context
against the original live reply, and do not renew its receipt time. Disconnects
retire the configuration cache. Backend-side command validation remains in force.
A cached display plan expires independently and cannot be reused after context
changes; Begin still validates its plan in the backend. When the worker observes that no detailed view is requested, it retires the
display-plan cache. A rapid close/reopen between observations can retain only the
same independently bounded 1.5 s lease; it cannot extend it.

## Candidate changes / limitations

- Explicit initial/live/configuration `wm_material` fields instead of fetching
  all helper fields, including fields unused by this R4 UI.
- Per-session/revision material configuration cache; live observation cache stays
  separate. Capability flags with dynamic status overrides remain live where needed.
- Only `temperature,target,can_extrude` from heater objects and `state,filename`
  from `print_stats` on this UI path.
- Optional compact `/printer/wmp/filament/screen_details` endpoint; older helpers
  keep the existing endpoint. New endpoint does not read/copy the catalogue and
  returns only session/generation, preview readiness, plans/errors and write state.
- Idle bounded display-plan reuse; active work revalidates previews each cycle.
- No changes to motor scheduling, G-code, input shaping or openACE provider code.

A representative older supplied helper snapshot is 8,275 bytes compact-encoded;
the selected initial fields are 6,535 bytes, and live fields 4,954 bytes. This is
an offline projection, not a new passive wire measurement. It excludes the
openACE provider's future savings and does not claim the total 29 KB/s is fixed.

Klipper constructs an object's complete `get_status` result before field
selection. Narrow object queries reduce transfer/parsing, not all backend result
construction. Some active/terminal receipt bodies are still repeatedly sent;
a later compact revision/summary or delta transport can avoid those without
losing externally started operations or unresolved outcomes. A subscription design
should preserve independent live freshness and explicit invalidation rather than
silently treating cached metadata as recent evidence.

Every successful response still projects route/source models and sorts brands.
The Filament renderer has a comparison guard and retained widgets: it does not
rebuild every widget on every reply, though it still constructs/serializes a large
comparison key. Those are separate CPU opportunities, not the measured wire cause.

Three direct read-only queries against the currently installed printer returned:

| Query | Actual response body bytes | Fields returned |
| --- | ---: | ---: |
| Full `wm_material` | 9,571 | 125 |
| Candidate live field selection | 5,407 | 36 |
| Configuration (only on binding change) | 3,019 | 38 |

This confirms the selected query works with the actual provider and cuts the
WM+ response by 43.5% per routine observation. These are direct query sizes,
not a passive capture of a deployed candidate. No screen, backend, or services
were changed during measurement.

## openACE handoff

No provider edits are made in this branch. WM+'s current explicit openACE query:

```
session_id,management,heads,units,default_tool_map,inventory,loaded,devices,
blocked_tools,operation,config_revision,job,material_change_prompt,manual_flow,
unit_discovery,unit_settings
```

Consumer requirements:

- `projection.hpp`: session/config revision/job; management identity settings,
  units/source settings/add candidates; heads' contents; verified loaded identities
  and destinations; default tool routes; unit names; device unit `connected`;
  blocked tools; operation busy state. It does not need whole device diagnostics.
- Shared `ScreenWorker`: prompt model, loaded/manual-flow state, management model
  snapshots and expectations. The worker receives this same response.
- Management/settings views: current contexts and effective settings for editing,
  unit adoption/discovery/removal/assignment. Full detail is not required on Home.
- Preview: route eligibility and current job/configuration expectations.

Please define a compact always-live provider view and revision-bound configuration
view. Keep connection, presence, blocking, prompt/operation and loaded evidence
live; cache layout/identity/settings by revision. Do not assume `config_revision`
covers physical connectivity or discovery incarnations. Separate connection from
port/identity/raw transport counters, motion history and troubleshooting output.
Inventory, loaded identity and identity-settings payloads overlap; establish the
canonical representation rather than returning all forms every cycle.

Any new openACE UI fields must be added to the WM+ explicit demand contract when
integrating that agent's UI work. Both efforts touch the native runtime; coordinate
query/schema changes before merging. No unreviewed fallback may turn absent data
into affirmative physical evidence.

## Verification before installation/release

Run host material/projection/native lifecycle tests, verify all actual consumers
against the field contract, then rebuild/seal the paired screen package. No printer
restart or install is part of this audit. A future live check must capture real
screen traffic in idle Home, Filament overview/editor, and an active operation,
then report bytes/object/endpoint, request rate, and separate CPU/query latency.
Do not claim live savings from the offline field-size comparison alone.

## Local validation results

- Material/UI regression run: 1,747 passed, three skipped. Three additional
  native tests hit the same new test-fake formatting warning under `-Werror`;
  the warning was corrected.
- Final targeted native run: three passed, two factory-font checks skipped
  because this fresh worktree lacks their generated font fixtures. Includes the
  field-filtered HTTP lifecycle test, configuration/plan cache checks and runtime
  compilation. No UI geometry/artwork was changed. Counts overlap the earlier
  run; do not sum them as unique tests.
- Existing backend/screen protocol acceptance: 214 passed.
- Full and filtered projections match on the supplied integrated snapshot and a
  private live helper snapshot, including initial and cached-configuration paths.
- Final pinned offline ARM build passed; development artifact SHA-256:
  `745cab52048f9f8b0edad8b36d038af213686f37ea4934f60693ad27975a1115`.
- Delivery exporter verified the separate staging tree at
  `analysis/status-poll-audit/delivery-candidate-final`; scope remains
  `packaging-control-only`. The published screen package is untouched.

The development source checkout is not an ordinary deployable release: its
previous sealed release bundle intentionally remains unchanged. Use the separate
verified staging candidate only for coordinated qualification. No install, service
restart or push occurred. Before any live qualification, reconcile with the
openACE agent's installed WM+ additions; installing an older R4 baseline over that
work would invalidate the comparison. Actual screen-process passive throughput
remains to be measured after that coordination. No payload contents or credentials
are published with this report.

### Remaining idle traffic by field

The captured idle helper still carried four prior outcomes on the live path.
Their compact JSON values were 667 bytes for the failed filament operation,
485 for the completed print cancel, 390 for the completed toolhead operation,
and 282 for the superseded recovery retirement. Together these were 1,824
bytes before keys and separators. The first three included step or stage
information. A terminal failure can still require user attention. A compact
live summary should preserve the state, identity, and any actionable hold.
The full outcome can then be fetched on change or when its view opens. Such
a cache needs a revision that changes when the outcome changes within the
same operation ID, including cleanup and resolution.

The same snapshot carried 652 bytes of loaded-filament records and 562 bytes
of sensor-presence records across four heads. These describe different
evidence and should be audited at the nested-field level before combining
them. Nozzle records added 661 bytes. On the recovery object the largest
single value was the probe editor (375 bytes), followed by the calibration
save result (172) and identification (169). These figures are value sizes
from one snapshot, not measured savings or a second throughput capture.

The follow-up candidate implements a session-scoped screen_receipt_revision.
Klipper compares the four published records with an independent snapshot and
advances the revision on any nested change. The initial or active screen
request carries the complete records. At idle the screen asks for the
revision and fetches the four records only when session or revision changes.
A raced refresh invalidates freshness. Older helpers that omit the revision
continue to supply the records in each request.

Replaying the retained four-head helper snapshot gave 4,949 compact JSON
bytes for the prior live selection and 3,070 for the idle selection with
revision 1. These are helper object sizes from the same fixture. They exclude
the HTTP envelope and all other printer objects. The direct-query measurement
above predates this change.

### Integration preflight against the openACE working tree

A read-only git apply --check of the R4-to-dd09de6 patch against the
feature/openace-refactor working tree (HEAD eecf912 plus local edits)
reported conflicts in native/loopback_http.hpp, tests/test_unified_ui.py
and tests/unified_ui/native_lifecycle.cpp. A clean textual application
elsewhere does not guarantee equivalent behavior. In particular, that
tree's projection reads WM+ helper fields for dryers, dryer_operations,
dryer_protocol, unit_removal_available, unit_removal_operation,
unit_removal_previews and unit_removal_protocol. The R4 screen's selected
field lists omit these. The integrated screen must declare demand for the
additional views and preserve live operation/availability checks before
testing on the shared printer. The preflight did not edit that working tree.

### Integrated openACE candidate

The WM+ integration owner has now applied `f40e3d0` locally to the openACE tree,
resolving all three conflicts while retaining the existing transport allowlist
and service tests. Shared extrusion and filament-service observations remain
live in standalone mode as well as with ACE. ACE-only selections additionally
preserve dryer, removal, map, head-service, nozzle-editability and coordinated
cancel state. Coordinated pending work keeps the faster observation cadence.
The compact-details capability check also handles an absent field returned as
JSON null by Moonraker.

The integrated backend gate passes 1,770 tests with three skips. Native polling
and full lifecycle checks pass, including field-filtered standalone extrusion
and live ACE dryer/removal/map/filament-hold transitions. Full versus filtered
projections match for three captured public integration snapshots and a derived
standalone fixture. These are replay and host checks, not new printer evidence.

Integrated ARM SHA256:
`ca322bc9af57fb1dab3c312659f19ec056069639dd9fab92d6be49279a8b4fbd`.
Verified qualification delivery:
`/tmp/wmp-status-trim-integrated-delivery-20261124`.
Source-bound review archive:
`/tmp/wmp-status-trim-integrated-review-20261124.tar.gz`, SHA256
`93cafbff13a80ed790f1355f0b806d7c61fa0df3a374625f85461a94e30305e6`.
This delivery retains the verified installed homing helper and excludes the
separate uninstalled homing logging draft and publication/WebSocket prototypes.
It preserves the WM+ per-publication snapshot reuse already installed during the
earlier CPU comparison. These checks preceded the deployment below. No push occurred.

The earlier 3,070-byte result is the R4 helper-only replay result, not the size of
this integrated screen response with its additional live ACE services. The live capture below establishes the integrated throughput.


## Qualified idle polling deployment — 24 November 2026

The integrated polling trim is installed. Native SHA256 is
`ca322bc9af57fb1dab3c312659f19ec056069639dd9fab92d6be49279a8b4fbd`.
Producer files, installed homing helper and printer/openACE/saved-variable
configuration hashes are unchanged. Configuration preservation made zero changes.
Activation restarted the screen and Klipper. Ready, standby, unpaused, inactive
SD and zero heater targets were verified; no heating or movement was commanded.

Actual-client-owned HTTP sockets were captured passively. Baseline: 16 complete
replies in 12.105 seconds, 371,476 response-body bytes, **30,687.84 B/s**.
Post-install: fixed 30-second request window with reply draining, 27 requests and
27 complete valid replies, 486,877 body bytes, **16,229.23 B/s**, **47.1% lower**.
HTTP response headers plus bodies: 30,958.8 versus 16,413.73 B/s. Post-install
request traffic: 1,667.7 B/s separately. Stock persistent WebSocket traffic is
excluded from both. The preliminary 14.9 KB/s estimate missed a boundary reply
and is superseded by the complete drained capture.

Three ten-second CPU windows before/after: Klipper 56.1–57.9% versus 55.2–56.7%;
native screen 52.8–53.5% versus 47.7–49.1%. No material Klipper CPU improvement
is established. The deployed consumer still reads the legacy openACE object.
Compact publication/subscription prototypes remain uninstalled. These idle
checks do not qualify Load/Unload, swaps or printing.

Local evidence: `/tmp/wmp-status-trim-baseline-20261124.json`,
`/tmp/wmp-status-trim-post-20261124.json`, and
`/tmp/wmp-status-trim-post-drained-20261124.json`.
Installer journal: `5b7c6ec65a7140619e1a6c7a56ffd7fc`.
Printer rollback archive:
`/home/t13dp/wmp-status-trim-backup-20261124/installed-wm-and-config.tar.gz`.

A separate ten-second, 12 Hz nonblocking py-spy trace followed the CPU and
traffic windows (`/tmp/wmp-idle-post-trim-20261124.raw`). It collected 1,191
thread-stack samples without errors; blocked background readers dominate this
total. The 34 full openACE `get_status` stack samples split equally between
direct status queries and WM+ unit-removal status lookup. These are samples,
not invocation counts or CPU percentages. Compact integration must cover that
backend lookup as well as the native client's requested fields.


The [field-by-field installed polling audit](status-poll-field-audit-2026-11-25.md) identifies only six
changed scalar values in 27 idle replies. The target architecture is cheap
change-driven publication and a persistent subscription with incremental UI
updates. The compact HTTP successor remains an offline comparison build;
no further printer activation is authorized by this audit.
