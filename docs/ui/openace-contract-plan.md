# WM+ and openACE integration plan

WM+ owns the printer controls and physical printer procedures. openACE owns ACE
unit control, filament assistance and its material tracking. Their API exchanges
only what one side needs to request work and understand its outcome. Neither side
needs access to the other's internal records, journals or recovery machinery.

The [release readiness inventory](openace-release-readiness.md) records current
wiring, source evidence and remaining work. This document defines the agreed
boundary and delivery plan. It supersedes the earlier expanded service protocol
proposals, including shared acknowledgements and internal tracking exchanges.

The [WM+ software design](wmplus-openace-software-design.md) defines the local
module boundaries, shared movement path and migration of the unfinished draft.

## User experience

- Every WM+ build includes openACE support. No separate WM+ variant or integration
  switch is required.
- Without openACE, show standalone capabilities and hide ACE-specific UI.
- Installing openACE reveals its management UI, including setup with zero units.
- Plugging in an ACE makes it available for adoption and configuration. Discovery
  does not automatically adopt it or change its routes.
- A temporary backend outage is not proof that openACE was removed. Show its
  unavailable state rather than silently switching filament control to standalone.
- Basic Take/Dock and other printer controls remain available, subject to actual
  conflicts and their normal physical prerequisites.

## Three communication directions

| Direction | Request | Result needed by the caller |
|---|---|---|
| WM+ UI to openACE | Discover/adopt/configure units; edit slots/routes/materials; request ACE actions | Supported/permitted action, status, saved configuration or operation result and useful reason on refusal |
| WM+ printer procedure to openACE | Coordinate an action involving ACE-supplied filament | Whether the action can proceed, relevant assistance and its completion/interruption result |
| openACE to printer software | Mount/position/heat a head or execute a bounded physical filament procedure | Accepted/refused, progress where useful, completed physical work when known, and failure/interruption |

Existing general capabilities should serve multiple UI actions. Neither side
needs a separate command named after every button. A missing like-named API is
not evidence that the physical capability is missing.

## Public service boundary

For bounded Extrude/Retract, exchange:

| Information | Purpose |
|---|---|
| Request ID | Correlate the request, query, stop and result; do not repeat an uncertain move |
| Physical head, action and distance | Identify the requested bounded printer work |
| Supported limits and availability | Let the caller present supported choices and explain unavailable actions |
| Status, result and reason | Distinguish refused, running, complete, interrupted and unknown |
| Completed motor work, when known | Preserve actual completed work after interruption without claiming measured filament travel |
| Query/stop request | Observe or interrupt that request without selecting an unrelated operation |

Implementation may use a shared Klipper base and local typed provider adapters.
Keep printer-specific head translation, attachment and mechanics in the printer
target. Generic code must not depend on WM+ command names or numeric head layout.
Any session/version detail needed for compatibility or stale-request rejection
belongs in the adapter contract; it does not expose internal tracking as authority.

WM+ privately owns its procedure, UI and persistence. openACE privately resolves
the actual loaded source, manages assistance/resources and records its outcomes.
WM+ does not read coordinator records. openACE does not read WM+ journals. No
shared acknowledgement scheme or second recovery engine is required.

## Extrude and Retract

1. WM+ validates the requested physical head and bounded distance.
2. openACE determines whether that head needs ACE assistance, using its own state.
3. WM+ performs the physical E move through the printer provider.
4. openACE stops assistance acquired for the move and preserves unrelated work.
5. WM+ displays the result. A timeout or crash never automatically repeats the move.

No new user confirmation or workflow is added. Purely manual heads may move
without a known spool identity when physical checks pass; the move must not invent
identity or loaded readiness. An ambiguous ACE source must not be guessed from a
default map.

WM+ accepts signed integer distances up to 50 mm at the existing
300 mm/min feed. The physical procedure requires confirmed attachment and a nozzle
that can extrude; it does not heat, home, mount, dock or move XYZ. It preserves
parser/E/override state and waits for queued motion to settle. Failed cleanup or
state restoration must not erase known completed E movement.

These mechanics are the provider's responsibility, not a recipe duplicated in
openACE. The existing standalone path remains supported. Reverse availability
uses an observational public plan for the mounted head; a forward-only backend
does not enable Retract, and unavailable coordination never falls back to an
unassisted move.

Record request intent before movement and the result afterward using each side's
own persistence. If a crash leaves the outcome uncertain, report unknown and do
not replay it. Exact completed distance after every crash is not promised. WM+'s
extruder-service journal persists both standalone and coordinated requests;
public lookup reconciles an uncertain coordinated result without re-executing it.

## Physical Take/Dock

`HeadServiceRequest(client_session, request_id, head, action)` uses the existing
public plan/execute/lookup/status/cancel family. The provider declares
`head_change_capabilities`, observes `head_attachment`, and performs the
synchronous `execute_head_change`. No dummy extrusion distance is involved.
openACE coordinates affected assistance/resources; WM+ owns mechanics and reports
fresh physical attachment. Neither implementation calls the user command again.

The version-1 result envelope contains `backend_session`, `client_session`,
`request_id`, `operation_id`, `head`, `action`, `state`, `reason`, `attachment`,
`dispatch`, `barrier`, `parser`, `motion_settled` and `assist_cleanup`. Physical
fields remain null until known. A missing lookup is an uncorrelated unknown,
not evidence that the request never moved.

Completion requires settled motion, valid parser restoration, the requested
attachment and confirmed or unnecessary assist cleanup. A successful no-op has
`not_submitted/not_needed/not_needed`, matching attachment and settled motion.
An achieved attachment alone cannot turn interruption or failed cleanup into
success. Same-head Take still reaches the physical provider: activation and
calibration may be required even when attachment already matches. Native errors propagate; lookup retains correlated partial facts.
An independently confirmed target barrier may settle motion after a failed
provider barrier. Keep that result interrupted, with the original barrier
failure intact; failed parser restoration or unconfirmed cleanup remains unknown.
Take retains the new head's activation, offsets and flow calibration. Paused
file intent must survive service independently; the initial provider declares
`paused=False` until that behavior is implemented and qualified.

## Load/Unload and physical naming

Reuse the existing physical Load/Unload procedures with relevant ACE cooperation.
A direct source needs no ACE motor movement. Prime once; reconnecting must not
repeat completed work. Stop must interrupt the relevant request and report the
outcome, not just acknowledge that a stop was requested.

Withdrawal complete and filament removal complete are different outcomes. If a
strand remains detected, show removal pending and retain its history; do not claim
an empty head or infer a spool identity from presence. Readable clearance can
settle the head record, but does not prove the entire path or hotend clear.

Preserve a paused print's coordinate frame. Do not implicitly home XY during a
paused service; refuse positioning when the required frame cannot be established.
Completion does not automatically resume printing. See the
[external-unload hand-off](openace-external-unload-handoff.md).

Use `move_to_purge_position` for moving the mounted head to the purge area.
Reserve Dock/`dock_head` for physically docking it. Preserve compatibility with
installed macro/configuration names; a naming change alone must not invalidate
calibration or path qualification.

## Remaining delivery work

| Area | WM+ work | openACE work |
|---|---|---|
| Activation/install (C01/C12) | Detect availability; show/hide appropriate UI; admit supported installation/update; preserve configuration | Publish supported capabilities/status; cooperate with installation detection |
| Unit setup (C02) | Connect discovery, adoption, replacement and settings UI | Qualify existing lifecycle/settings results |
| Routes/removal (C03/C04) | Review and save assignments; explain removal prerequisites | Support atomic reviewed edits or explicit recoverable transaction behavior; preserve unrelated tool IDs |
| Materials (C05) | Field-preserving edits and agreed profile UI | Validate/persist values and apply material policy |
| Printer services (C06–C09) | Connect button, helper and physical provider; show result; never auto-repeat uncertain movement | Relevant assistance, admission, stop and result through the supported API |
| Print/recovery (C10/C11) | Exact-file/frozen-map start, Cancel and permitted recovery UI | Job/recovery behavior and same-file continuation through supported requests/results |
| Maintenance (C12) | Coordinate nozzle/calibration/config saves and restart; preserve unrelated settings | Handle affected physical configuration and readiness |
| Drying (C13) | Connect per-unit controls and confirmed status | Supported readings, limits, Start/Stop and no unintended spool motion |

The detailed W01–W15 backlog and C01–C13 topics remain in the readiness inventory.
PA, profile import/catalogues, Spoolman, power-loss continuation and new feeder-only
controls need explicit scope and evidence. They do not delay fixing existing
Load/Unload/Take/Dock. Metadata fields alone do not implement those features.

## Acceptance cases

| ID | What must be demonstrated |
|---|---|
| A01 | Standalone installation hides ACE UI and retains printer controls |
| A02 | Installing openACE activates the same WM+ build; zero-unit setup and unavailable states are correct |
| A03 | Plug/unplug/replacement updates discovery without automatic adoption |
| A04 | Adoption/rename persist once; activation failures and lost replies are truthful |
| A05 | Replacement/settings apply to the intended device and read back correctly |
| A06 | Route Save/removal preserves unrelated routes and never presents partial edits as complete |
| A07 | Identity/profile edits preserve unedited fields and do not invent loaded identity |
| A08 | Supported feeder-only controls act on the intended path and stop correctly |
| A09 | Take/Dock/heater controls remain available except for actual conflicts |
| A10 | E and Load/Unload use the right assistance; direct sources cause no ACE movement; prime is not repeated; removal-pending and paused-frame behavior are correct |
| A11 | Stop preserves completed work, stops acquired assistance and reports unresolved cleanup |
| A12 | Lost replies, restart and changed source/provider never cause automatic motion replay |
| A13 | Drying reports confirmed per-unit state and causes no unintended spool movement |
| A14 | Print start/re-print/recovery preserve the reviewed file, routes and paused job; no automatic resume |
| A15 | Both installation orders, update/rollback and the native screen work with matching versions and preserved configuration |

Test the real button-to-helper-to-provider path with the backend, not just isolated
schemas. Include relevant route edits, unrelated changes, both plugin startup
orders, failed assistance, partial movement and lost results. Physical acceptance
is separate from host tests and requires the selected candidate.

openACE also owns its existing recovery acceptance queue: link loss, hub
obstruction, incomplete tip removal, partial capture, real runout/replacement,
different-colour M600 and all-manual operation. Recovery needs correction and
same-file continuation, not only a pause. Automatic verification-driven reload
still needs a qualified negative detector; successful integration does not prove it.

## Review and implementation status

The openACE agent reviewed the architecture, acceptance cases and first Extrude
slice. Matching provider/port reviews resolved the identified consumer issues.
The public `OpenACE.printer_services` API now exists in its local working tree.
Matching consumer review found it sufficient for the first forward button, and
an independent run of its API tests passed all 10 cases. This does not yet
establish a wired WM+ button or installed capability. No WM+ source or printer changes were
made by this planning task. The openACE agent owns backend implementation and is
coordinating ownership of the WM+ connection under the overall integration goal.

The backend review and design are in its repository at
`docs/analysis/2026-11-13-wmplus-contract-review.md` and
`docs/design/2026-11-13-scoped-printer-service.md`. Internal implementation details
in those records do not become additional public API requirements.

### Settled interruption result

The public printer-service result uses `assist_cleanup` values `not_needed`,
`confirmed`, or `unconfirmed`. An `interrupted` result with
`motion_settled=true` and cleanup `confirmed` or `not_needed` is terminal for
that request. WM+ can retire its busy indicator, retaining the reason and
settled distance; it must never replay the request. `not_needed` can represent
pre-existing assist that the request deliberately reused, so it does not claim
all assist is off. Terminality does not grant permission for another movement
or print resume: the next action must pass its normal admission checks.

Five paired public-boundary tests passed with the actual WM+ consumer and
openACE backend on 13 November 2026: manual duplicate suppression, parser
restoration failure retaining the settled 10 mm, and ACE-assisted movement with
confirmed cleanup, and Stop during movement retaining the settled distance
without duplicate motion, plus lookup after a lost reply and consumer restart
with no additional G1. Physical Klipper execution was simulated and ACE used its
emulator; this is not hardware release acceptance. The test receipt and log are
in `/home/anselor/openace-review-artifacts/paired-printer-service-20261113/`.

### Unit replacement acceptance

Use `OPENACE_UNIT_ACCEPT UNIT=... EXPECT_CONTEXT=...` only with the displayed
`management.units[unit].accept_context` and advertised
`unit_accept_expect_context=1`. Bind the review to the accepted and observed
identity objects and the backend session. Do not replay a lost request.

Readback requires the same logical unit, `accepted_identity` exactly matching
the reviewed `observed_identity`, and `accept_context=null`. A new different
`observed_identity` invalidates that conclusion. Top-level
`printer.openace.identity_persistence` must be `saved`; `failed` is not durable
success. This establishes identity acceptance, not readiness to print:
acceptance can invalidate affected loads, so normal connected, loaded and
recovery/readiness status still controls subsequent actions.

### Atomic slot mapping

The local openACE candidate exposes
`printer.lookup_object('openace').tool_maps.apply(expected_revision, changes)`.
Detect the optional callable independently of printer-motion services and call
it under the G-code mutex. Each change is `{tool, head, unit?, slot?}` or
`{tool, remove: true}`. The backend validates the whole final table and saves
once, returning `{ok, state, reason, config_revision}`; state is `committed`,
`refused`, or `unknown`. Rename is outside this transaction and needs a separate
save. A successful no-op may increment the revision; empty changes refuse.

Bind review to the backend session and configuration revision. Public status
provides `default_tool_map` and `capabilities.max_virtual_tools`; tool IDs are
zero through limit minus one. Preserve existing IDs, retarget every alias of an
edited slot, remove only explicitly unassigned routes, and leave unrelated
routes untouched. Allocate an unused ID for a newly assigned slot.

A lost reply must not trigger a repeat with a newer revision. Observe the
revision and whole table to reconcile the requested final table. An explicit
`unknown` response means storage uncertainty and must not be presented as a
successful save merely because live routes match. After storage repair and
restart, the operator can review the current whole table and submit a new
deliberate save using its current context. A new committed save establishes
that reviewed configuration; it never rewrites the old unknown result. An old
mapping receipt must not block unrelated printer controls.

WM+ now provides `WMP_TOOL_MAP_APPLY` and observational
`WMP_TOOL_MAP_REFRESH`, with durable request/result storage. The adapter and
helper have 25 passing contract-double checks, including lost reply, duplicate
suppression across restart, write failures, explicit storage uncertainty and
new deliberate review after repair. The native slot-to-tool planner preserves
aliases and unrelated IDs and allocates unused IDs; its host test passes.
Native Save now sends the typed helper command through the existing management
worker. Delivery rechecks the reviewed backend session, revision and whole
table. Completion requires the correlated persisted helper result and current
whole-table readback, even after a lost command response. A refreshable uncertain
result exposes a read-only refresh action. Name and routing edits save separately;
an uncertain routing result permits reopening a new review without blocking
unrelated physical controls.

Four paired tests passed against the actual WM+ helper and openACE runtime:
multi-slot/all-alias atomic save with unrelated IDs retained, stale revision
refusal, retained storage uncertainty, and lost-reply readback plus duplicate
suppression after consumer restart. The receipt in
`/home/anselor/openace-review-artifacts/paired-tool-map-20261113/` records the
tested WM+ Python source hashes, before the signed-movement extension below.
Hardware was simulated; neither project is
deployed or jointly frozen by this evidence. The native lifecycle harness now
passes the actual stock Save-button path through typed command submission and
matching readback after a lost response. Transport, projection and planner
checks also pass. The editor displays every tool addition, reassignment and
removal, including all aliases. Save independently rebuilds the plan from fresh
backend status and refuses any difference from the displayed review. Native
review tests pass; target acceptance and the frozen release gate remain.

### Signed manual extrusion

WM+ declares physical forward and reverse capability through the same bounded-E
provider. Negative movement uses `ServiceRequest(kind='bounded_e')`; positive
movement retains `forward_e` compatibility. Both use the same request journal,
physical executor, Stop and observational lookup. Signed settled distances are
preserved, including native-error partial evidence when lookup is unavailable.

For discovery, WM+ performs an observational plan of a valid negative request
for the currently mounted head. The public `supported`, `allowed` and `reason`
fields determine that head's Retract availability. The probe does not persist
or execute a request. It refreshes with status rather than treating temporarily
missing source prerequisites as permanent lack of support. Older public types,
unavailable APIs and refusals do not permit standalone movement under openACE.

Focused WM+ tests and native host projection, button eligibility and signed
delivery/readback checks pass. Ten paired tests passed against the actual WM+
consumer/provider and a corrected isolated openACE candidate: manual/ACE forward
and reverse, acknowledged rollback, duplicate/lost-reply handling, Stop retaining
signed completed work, native restoration failure retaining its signed prefix,
and missing verified ACE source refusal before G1. The log is
`/home/anselor/openace-review-artifacts/paired-printer-service-20261113/staged-ten-results.log`.
This is simulated hardware on moving sources, not a release freeze. Target
qualification and the producer's corrected full regression gate remain pending.
This contract covers bounded
manual movement; it does not establish composed Load/Unload or Take/Dock support.


## Reviewed unit removal (C04, proposed public port)

The existing `OPENACE_UNIT_REMOVE UNIT=<id>` command supports operator removal of
an unmapped idle registration. It refuses active/paused jobs, mapped tools, loaded
sources, relevant live or held work, unconfirmed stops, nonidle connected slots,
read-only storage and configuration overrides. It does not accept the caller's
expected session, revision or registration identity. WM+ therefore cannot use it
for a queued, reviewed removal confirmation.

The proposed public `unit_management` port supports:

- `preview_remove(unit)`: backend session, configuration revision, selected unit,
  exact affected tool IDs, opaque identity context, admission and refusal reason.
- `remove(unit, expected_backend_session, expected_revision, tools, context)`: remove the
  selected registration and exactly the reviewed affected routes in one atomic
  save. Return committed/refused/unknown, resulting revision, removed unit and
  removed tool IDs. Preserve every unrelated tool number and route.

The backend must invalidate the preview when registration identity changes.
Device identification/replacement evidence can change without advancing the
configuration revision, so an opaque context must bind the selected identity and
be revalidated across persistence yields; revision alone is insufficient. Both
owners agreed to versioned, correlated results and canonical integer tool ID
lists. The exact published schema and implementation remain pending; this port
is not yet implemented or qualified.

WM+ will show the actual affected routes, retain the reviewed session/revision,
and invalidate the confirmation on changes. A lost transport reply must not cause
an automatic resend. Same-session registered-unit and whole-map readback may
resolve a lost reply only under the agreed persistence semantics. An explicit
backend unknown result remains uncertain even if in-memory status appears to
match; a screen acknowledgement cannot turn it into committed removal.

The agreed context is exactly 64 lowercase hexadecimal characters, retained and
echoed without interpretation. Detect the optional port by callable
`preview_remove` and `remove`; require returned version 1. A committed result
advances the reviewed revision by exactly one, returns the reviewed revision,
unit and backend session for correlation, and reports the exact removed IDs.
Missing units refuse rather than producing a no-op commit. Lost-reply readback
requires the same session and exactly the expected next revision, unit absence
and the complete expected tool map. A later revision or recreated unit remains
uncertain. Producer implementation is in an isolated candidate pending pairing.


WM+ consumer preview/removal translation is implemented in the optional adapter,
with 25 local contract tests passing. It validates preview identity/context and
result correlation, never retries a mutation, and distinguishes lost transport
from explicit or malformed uncertain replies. This is consumer-only evidence:
producer pairing and native dispatch/readback have now passed focused host
checks; frozen candidate and hardware qualification remain. The durable WM+ helper is now implemented and packaged: it records the
exact review before dispatch, retains request identities across restart, and
refreshes only eligible lost replies without repeating removal. Its adapter,
receipt and installer checks pass 109 tests.

The removal backend session is the exact integer public `status.session_id`;
booleans are invalid. It is separate from the printer-service session token.
When no valid review exists, a preview may return `context: null` with
`allowed: false`; preserve its reason and do not enable confirmation.

Unexpected in-process removal exceptions, including a bare timeout, are not
positive evidence of transport loss. They retain unknown outcomes without
live-status promotion. A lost native HTTP reply is resolved by observing the
helper's durable receipt, never by resubmitting removal. Eligible transport-only
readback is tested separately from producer invocation exceptions.

Native confirmation now uses the durable helper and exact reviewed affected
routes. An identity-token change disables the existing confirmation instead of
rebinding it. Native HTTP delivery alone never completes removal; the correlated
helper receipt and exact unit/map readback do. Four producer/consumer tests and
native host event/transport/readback tests pass. Older producers without the
optional port keep removal unavailable.


## ACE Load/Unload and hand-fed metadata (C06–C08)

ACE-backed operations use the agreed `host.filament_services` interface:
plan, execute, lookup, status, cancel and operation-bound continuation. Source
choice IDs and review contexts are opaque. Requests retain caller/session,
physical head and action identity; results also identify the backend and
operation. The public DTOs define waiting offers, continuation acknowledgements,
nullable loaded/empty facts, temperature readiness and settlement/cleanup facts.
An allowed already-empty Unload still executes and revalidates through the owner.

WM+ implements the adapter, durable helper, command/control dispatch and native
slot dialog against this contract. Load, Unload and Save and load select the
reviewed source; Continue uses the offered context; Result reopens the retained
operation without executing again. Component and native runtime checks pass.
The ready producer's offline ACE factory passes WM consumer Load, same-head
slot switching and Unload. Actual print admission/printing acceptance remains
required; the emulated pairing does not establish printer hardware acceptance.

Hand-fed operations have a different responsibility boundary. WM+ retains the
complete physical procedure and user interaction. openACE owns filament metadata
but does not perform preparation, prime, withdrawal or continuation for this path.
No direct-operation facade or duplicate physical recipe is required.

The public metadata exchange is `openace.manual_filament`: call
`begin(request_id, head, role)` before WM preparation, then
`finish(handle, outcome)` after physical settlement. `lookup(request_id)` retrieves
the correlated observation. Roles are load/unload/retract; terminal outcomes are
complete/failed/cancelled/unknown. Records carry handle, request_id, head, role,
state, metadata and reason. Only the producer assesses loaded/empty/unknown from
its current qualified presence and assignment. This grants no purge or RESUME
credit. Handles are local to the producer lifetime; missing lookup never permits
physical replay.

WM journals the request before begin and the chosen physical outcome before
finish. Repeated dispatch cannot repeat motion. Metadata report failures preserve
physical completion separately, and reconciliation only retries the original
report. WM Load and Unload passed offline pairing against the supplied actual
metadata producer with emulated printer motion. WM retains preparation, head
coordination, heating, insertion, prime, withdrawal and completion checks.

The earlier direct-withdrawal provider prototype is recorded in the
[hand-fed ownership note](openace-external-unload-handoff.md). It is not a
requirement to transfer the hand-fed workflow to openACE. Existing physical
recipe work remains reusable within WM+.

## Installation compatibility (C01/C12)

Both runtime preflight and configuration reconciliation currently reject openACE;
replacing only one check does not enable installation. Admission must use an
agreed offline package compatibility declaration plus runtime protocol evidence,
without requiring an ACE device or a manual enable switch. The shared v1 owner
declaration now includes product, printer target, supported public API versions,
owned surfaces, offline discovery and the public runtime `compatibility()` query.
WM+ validates the declaration without importing openACE: the installed file is
`<klippy>/openace/compatibility.json`, including an installer-maintained package
symlink. Preflight reports recognized contracts and outstanding qualification;
it does not turn producer flags into WM+ installation approval.

Ownership covers the `openace` section, space-delimited `openace_head`,
`openace_unit` and `openace_path` section prefixes, `_OPENACE_ZRU_` macros,
the package/configuration files and the `openace_state` saved-variable key.
The shared saved-variable file is not manager-owned. The declaration separately
records vendor `box_modify_t<n>` keys restored on Resume. WM+ rejects broader
or unrecognized ownership rules rather than treating them as authority to edit.

WM+ keeps its executable configuration in its managed include and preserves
machine settings, other manager files and the SAVE_CONFIG calibration tail.
openACE owns its package, configuration and persisted manager state. Include
placement and shared command registration must be qualified in both install
orders, including native temperature aliases and namespaced helpers; simply
appending an include after SAVE_CONFIG is insufficient. Existing broad refusal
must remain until the positive compatibility and ordering checks are implemented.
The openACE owner has verified that its existing installer already inserts the
include before SAVE_CONFIG and preserves the tail, with a round-trip test. No
change to that placement behavior is required; both-order command registration
still needs joint qualification.

Helper publication and rollback alone pass 68 installer tests, including fresh
and existing WM+ installs with another manager's package/configuration/data and
exact include bytes retained. This does not qualify top-level installation with
openACE, which remains outstanding.

Mapping and unit-removal adapters now both retain unexpected in-process
exceptions as uncertainty. A matching live table cannot turn such an exception
into durable success. Seventy-three focused management adapter/receipt tests pass
with this rule; native HTTP loss is reconciled through the persisted helper result.

### C10 consumer contract supplied (2026-11-14)

The public `cancel-api-20261114` packet exposes
`printer.lookup_object("openace").print_control` on the reactor thread:

- `status()` returns `active`, `state`, and an opaque `context`.
- `cancel(request_id=..., context=...)` records the selected cancellation without
  waiting for the G-code mutex. Receipts contain `request_id`, `context`,
  `state`, and `reason`.
- `lookup(request_id)` observes the original receipt; missing lookup is not
  permission to recreate the request.

WM must bind the displayed print to that context and bypass stock
`quick_stop`/`reset_plr_files` and duplicate `CANCEL_PRINT` dispatch. Completion,
held, superseded, failed, and no-op outcomes remain distinct. Pending and
dispatching are nonterminal. A fresh deliberate request is required after
resolving a held outcome; polling must never initiate it.

An offline probe of the supplied actual-host/PTY factory returned
`printing/active`, then a matching `pending` receipt, then `complete` from
lookup. This verifies the public data shape only. WM helper/native integration now consumes this contract through the existing
review/cancel endpoints and independent native worker. The actual-host pairing
passes through the WM endpoints. Combined candidate acceptance, held-result
recovery, backend restart reconciliation, and hardware cancellation remain
outstanding. A screen restart restores the helper's retained receipt through
status alone; it does not submit another cancellation.
