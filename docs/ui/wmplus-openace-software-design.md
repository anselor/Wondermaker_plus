# WM+ software design for openACE support

## Decision

Existing operations that do not require ACE hardware remain WM+ responsibilities,
including hand-fed Load/Unload and printer preparation. Installing openACE does
not transfer those operations. Filament metadata is the explicit exception:
openACE manages identity/material metadata for both ACE-backed and hand-fed
sources. WM+ reports its hand-fed results through a metadata interface; openACE
does not add a second physical workflow, prime or continuation gate.

The MVP order is adoption, ACE/head assignment, slot configuration and working
Load/Unload/swaps, then restoration of demonstrated printing and shared-head
switching. Recovery and exception paths follow those normal flows. Existing
safety checks remain in place.

Keep one WM+ implementation of printer operations. Put the decision to request
openACE coordination behind those operations, not in buttons, macros or each
recipe. Keep physical execution separate so openACE can invoke the same WM+
procedure without recursively requesting coordination.

This is a WM+ design, not another cross-project protocol. The agreed public API
is the knowledge boundary: requests, capabilities, status, results and Stop.
openACE privately determines the relevant source and feeder behavior. WM+ privately
owns printer mechanics, user interaction and its request persistence.

## What needs changing in the current code

| Current location | Problem | Design change |
|---|---|---|
| `wm_material.py` | Combines configuration, material data, planning, physical recipes, owner dispatch, status and recovery | Keep it as the Klipper registration/composition entry point; extract responsibilities as their callers migrate |
| Draft `wmp_extruder_service.py` | One class handles files, requests, public openACE types, registration, policy and physical G-code | Split coordination from physical execution; reuse a small request-storage utility rather than copying persistence for each operation |
| `run_standalone_extrusion_sequence` and draft `move` | Separate save/restore/barrier/error handling around E movement | Share execution/cleanup support with explicit recipe modes; preserve their different override and logical-E behavior |
| `StandaloneBackend` / `NativeBackend` | Physical operations route by owner; adding a feature adds owner/action branches | Route by responsibility: printer actions to one WM+ operation client, ACE management to its management adapter |
| `screens.hpp`, native projection | Controls infer direction/availability from `owner == openace` | Render normalized capabilities and per-action reasons; keep ACE-specific visibility separate from printer-action availability |
| `_execute_filament_impl`, cancellation handlers | Mix workflow stages with openACE commands and inspection of operation strings/state | Keep stages in the WM+ recipe; move supported public request/result translation into the integration adapter |

The original draft audit identified mixed responsibilities and incomplete result
handling. Physical motion, optional API translation and shared atomic storage are
now extracted. Manual E, physical Take/Dock, mapping and unit removal use those
boundaries. ACE slot Load/Unload now uses the correlated public operation
interface through the WM helper and native client. Its advertised availability
depends on that service, independently of legacy Load/Unload command support.
Hand-fed Load/Unload still needs the metadata-only integration; WM recipe
planning and manual physical execution are separated for that migration.

## WM+ responsibilities

Use four focused components. These are module boundaries, not a general plugin
framework or a new workflow engine.

| Component | Owns | Must not own |
|---|---|---|
| `PrinterOperations` (`wmp_printer_operations.py`, proposed) | Public WM+ operation entry points, caller policy, one operation's progress/Stop/result, recipe composition | ACE source selection, raw ACE state, hardware driver commands |
| `PrinterMotion` (`wmp_printer_motion.py`) | Physical head/thermal checks, bounded E execution, state preservation, motion settlement; calls existing physical macros for other recipes | UI, journals, openACE imports, installing assistance or identifying spools |
| `OpenAceAdapter` (`wmp_openace_adapter.py`) | Optional backend discovery/registration, public API calls and DTO translation, capability/status normalization | Backend internals or a second physical recipe |
| WM+ request storage (small utility extracted from current persistence) | Write-ahead intent, correlated result, restore-as-unknown, atomic storage and bounded retention | Motion execution, recovery decisions or backend records |

`wm_material.py` constructs these once and exposes existing G-code/status entry
points. Existing command names remain thin compatibility wrappers. Avoid a large
constructor refactor unrelated to this work; migrate functions incrementally.

Small local value types describe a move request and result. The adapter translates
those to/from public openACE types. Optional openACE imports live only there, so
WM+ can load without openACE installed. The physical provider registered with
openACE is a thin adapter over `PrinterMotion`, not `PrinterOperations`.

## One movement entry point, two execution directions

Illustrative WM+-internal call:

```python
operations.move_filament(head, distance_mm, *, request_id, purpose="manual")
```

Positive distance means extrude; negative means retract. UI buttons, remote
commands and legacy manual macros call this entry point. It validates the caller's
policy and chooses the available execution path in one place:

- openACE absent: invoke the physical provider with standalone bookkeeping.
- openACE available: request coordinated execution through the public adapter;
  openACE invokes the registered physical provider when appropriate.
- openACE configured but unavailable: report unavailable; do not silently switch
  filament authority to standalone.

The adapter does not decide which ACE slot is loaded or whether its motor needs
to run. It asks the backend to service the physical request. A manual-only head
can be handled without ACE movement even when openACE is installed.

```mermaid
flowchart TD
  U[Buttons / manual macros / remote commands] --> O[WM+ PrinterOperations]
  O -->|standalone| M[WM+ PrinterMotion]
  O -->|openACE available| A[WM+ OpenAceAdapter]
  A --> API[openACE public API]
  API --> P[Registered WM+ physical provider]
  P --> M
```

The callback path ends in physical execution. It must never call the top-level
movement entry point again. This avoids double assistance, recursion and duplicate
request records. An openACE-initiated printer action uses this same physical path.

The manual move's 1–50 mm choices and fixed speed are caller policy. They are not
universal limits for capture, purge or tip shaping. Do not split a longer recipe
into many manual requests merely to fit the button contract.

## Load/Unload share mechanics, not manual-button policy

Load/Unload remain one operation with preparation, heating, insertion/withdrawal,
movement and completion stages. A recipe uses internal movement phases within
that operation; it does not create a fresh public request for every G1.

Manual E movement and existing recipe execution share `wmp_printer_motion`
physical state/cleanup
helper but retain explicit behavior differences:

- Manual steps compensate for current flow/speed overrides and preserve parser
  state without resetting logical E.
- Current shaping recipes temporarily normalize overrides, may use G92, and must
  restore the original logical E after restoring the saved flow factor.

Extract that distinction as two named execution modes, not two copied wrappers
or a collection of unrelated booleans. Preserve the existing `_TIP_SHAPE_MOVES`
recipe and its speeds/distances. Common cleanup must retain completed work when
a later barrier/restoration fails and preserve the original native error.

Coordination spans the applicable procedure/phase. The public backend contract
must support a phase before WM+ enables that composition. A local WM+ operation
context prevents nested movement from starting another request; it stays private
and is never shared as backend tracking. Until phase support exists, retain the
working public Load/Unload path behind the adapter rather than copy its algorithm.

## Other features use the same boundaries

- **Direct withdrawal:** `PrinterWithdrawal` executes the existing physical
  recipe on a prepared head. The adapter exposes the agreed typed plan and
  execution methods; the ephemeral target checkpoint supplies owner admission
  and cancellation. WM+ verifies the command mutex, actual head/temperature and
  paused-file context before each further extrusion. Optional recipe checkpoints
  are capability-gated; older recipes refuse before dispatch. Matching post-barrier
  phase reports establish full or partial recipe completion independently from
  motion drain, parser cleanup and fresh inlet presence. Callback failures remain
  latched across vendor macro error swallowing. No ACE assistance, mounting,
  heating or Resume is performed by this prepared-head primitive. The owner
  facade still owns removal-pending/material outcomes and the UI operation.
- **Take/Dock and heaters:** WM+ owns their physical implementation. Check normal
  printer conditions and actual conflicts; installed openACE is not a prohibition.
  `PrinterHeadMotion` now contains the physical Take/Dock procedure shared with
  the standalone command. Its receipt records dispatch, motion settlement,
  parser restoration and fresh attachment independently. Cleanup retains the
  first native failure and attempts each remaining restoration step. Take keeps
  the selected head's activation, offsets and flow calibration while restoring
  caller modes, travel feed/override and acceleration. Coordinated paused service
  validates the open file/offset, native pause return states, Resume recipe and
  known XYZ frame before motion and across yields. It never recreates stale
  paused intent after drift. User requests retain that original paused context
  while queued and across coordination waits. A private, synchronous
  physical execution context enables the existing coupling/fault guards during
  the provider call. It binds session, cancellation generation, command mutex
  and backend instance, expires on success or failure, and grants no permission
  to later user commands. The adapter exposes the agreed head capabilities,
  attachment and execution methods and translates their public DTOs lazily.
  The existing command journal also records coordinated requests and their original
  service session. Native controls use the helper session for dispatch/readback;
  unknown-result refresh only performs public lookup. Stop uses the independent
  control transport and public cancel API; the UI retains pending status until
  settlement and reconnects to running receipts without replay. Paused
  preservation is implemented. Shared-emulator provider pairing verifies original
  file/head restoration and the next XY line; resumed E-frame, user-command and
  hardware qualification remain required. No second
  workflow registry or recursive call to the user command is needed.
- **Discovery, adoption, settings, slots and routes:** keep the existing typed
  management adapter. These are backend-owned actions, not printer recipes. Reuse
  draft validation/readback UI rather than implementing another management model.
- **Print/recovery:** use supported public job/recovery requests and results. Keep
  existing physical continuation machinery; do not introduce a universal new engine.
- **Nozzle/calibration/configuration:** keep WM+ writers, coordinate affected work
  through the adapter where required, and preserve unrelated settings.
- **Drying:** a backend management capability. Reuse its existing UI once its
  public controls/status exist; never implement ACE hardware logic in WM+.

Only the adapter translates openACE-specific responses. Display projections may
consume published status, but cannot infer permission from backend internal
operation names or use direct coordinator/driver access.

## UI and transport

Keep the current `Backend` abstraction. Extract/rename its shared printer-action
implementation to reflect that it serves both standalone and openACE operation.
Do not build a second C++ motion service. It sends requests to the WM+ helper and
matches results; the Python operation layer makes the coordination decision.

Normalize separate forward/reverse availability, bounds and refusal reasons.
The screen binds to those values. Retract now uses head-scoped availability
from the optional adapter's observational signed-service plan; unsupported or
currently inadmissible reverse movement remains unavailable. No additional
workflow or confirmation is introduced.

ACE presence controls visibility of ACE management UI. It does not globally select
a different printer UI. Zero units still shows adoption/setup; transient backend
failure keeps the integration context visible. Reuse the existing runtime polling
and initialization lifecycle rather than adding a second connection manager.

Start, result lookup and Stop belong to the same WM+ request. Stop must be reachable
while movement is executing, using the existing independent request path rather
than waiting behind G-code. UI acknowledgement is not physical completion.

The native implementation uses `ManualCommandWorker` with separate command and
Stop transports, while the runtime keeps polling status. `StandaloneBackend`
retains request correlation and guards an in-flight delivery even if status
reports its terminal result before HTTP returns. The active Extrude/Retract
button becomes Stop only with matching, fresh running status. A late command
reply cannot overwrite a terminal result or trigger another movement.

For a retained uncertain coordinated request, Refresh result uses the adapter's
public lookup with the original session and request ID. The current helper
session binds delivery and readback, while the original session identifies the
historical request. It does not admit or execute a replacement request. A missing
result, mismatched identity, unsettled motion or unconfirmed assist cleanup leaves
the request unresolved. This lookup path does not replace physical recovery when
the backend has no conclusive result.

## Persistence and failure handling

One operation owns request intent and its result; physical primitives do no file I/O.
Extract the current atomic-write pattern for reuse, but keep operation-specific
records and standalone recovery compatible. Do not migrate all historical journals
as a prerequisite for this feature.

Persist before dispatch and after the result. On a crash or lost result, report
unknown and never automatically repeat movement. Query public backend results when
available. A completed move remains completed if later cleanup fails; show both
facts. Do not promise exact movement knowledge after every crash.

A standalone native step failure can be terminal interrupted when its own
correlated receipt proves barrier settlement and parser restoration. Keep unknown
movement distance and the native error; do not call it success. A new deliberate
request is distinct from replaying that attempt. Coordinated partial physical
receipts cannot by themselves clear backend assistance or recovery obligations.

For an unknown standalone attempt whose command returned in the current process,
Refresh can verify settlement with `M400` under the printer command mutex. This
requires the correlated native receipt to prove parser restoration, the same
helper session, no newly installed filament owner and an idle/fully paused print
file. Recheck after the barrier; persist the interrupted result before releasing
the hold. Preserve the original receipt, error and known or unknown distance;
record the later barrier separately. No E, frame restoration, heater change or
Resume runs. The native UI offers this only with explicit helper capability and
waits for correlated status after the refresh reply. Restarted attempts and failed
parser cleanup remain unresolved; this path cannot infer their missing facts.

Provide an actual existing supported reconciliation path for an unknown operation;
a permanent “inspect before continuing” lock with no way to resolve it is unfinished.
Never make a UI acknowledgement claim that a backend obligation has been cleared.
Storage limits must preserve unresolved requests and refuse additional work when
necessary, rather than silently losing the evidence needed to avoid a repeat.

## Migration and acceptance

The coordinated Load/Unload request layer is now implemented in
`wmp_openace_filament_service.py` and included in helper publication/rollback. It stores
WM+ request and continuation intent separately from the standalone journal;
public owner receipts remain the source of operation/material facts. Persist
before execute or continue, return retained receipts for duplicate IDs and use
lookup after restart or lost reply. A restarted waiting operation requires a
fresh owner lookup before an explicit continuation. Stop retains its local intent
and attempts exact-operation cancellation even when saving that intent fails.
An interrupted but unsettled owner result keeps the local recovery hold.

Reviews retain the exact public plan and its opaque context under one request
identity. A changed selection needs a new review; execution requires the token
for the displayed plan. Unsubmitted reviews expire on restart rather than being
silently recreated. Submitted identities retain their durable receipt.

The caller may defer execution after persisting intent. Its dispatcher acquires
the command mutex around the supplied callback, and its admission hook rechecks
printer/job context before owner execution. Refresh observes queued work without
dispatching it; Stop before dispatch refuses it without contacting the owner.
Repeated or reentrant callbacks cannot repeat execution. Restart does not rebuild
the execution queue: recovery looks up the original owner receipt.

WM+ now supplies a `FilamentCommandContext` when capturing a review. It checks
idle/paused job state, cancellation generation, recovery/setup holds, other
manual operations and journal health. Paused reviews capture the existing
printer-owned file, return coordinates and resume recipe through
`PausedHeadState`; they do not use the standalone-only paused admission path.
The context is rechecked after the public plan returns, on submission, and under
the command mutex before dispatch. The dispatcher must acquire that mutex.

The registered `wmp/filament_service/review` endpoint accepts `session`, `id`,
`head`, `action` and optional `source`, returning the captured public `plan` and
WM review `token`. `wmp/filament_service/refresh` accepts `session`, `id` and
`head`, returning the retained/observed receipt. Neither endpoint dispatches
physical work. `wmp/filament_service/cancel` accepts the same receipt identity and
requests Stop without acquiring the G-code mutex. Its reply is the current
receipt, not an assertion that cancellation has finished.

The durable caller exposes an unresolved hold for running, waiting or unknown
requests and journal errors. WM+ honors it in manual extrusion, head changes,
legacy Load/Unload, settings admission, print/recovery admission and controlled
restart. Only the exact in-process request's dispatch context excludes its own
hold; storage errors are never excluded. Status exposes the retained receipt,
hold and journal error separately from the legacy filament operation.

The native projection preserves this receipt separately, including an original
request session after helper restart. The head screen uses the existing distance
control area for a compact Load/Unload progress message while held, and disables
conflicting manual controls. Stale status says it is waiting for the printer;
Stop intent says stopping rather than stopped. Loaded/empty provenance remains
separate. Missing settlement/material facts or mismatched terminal receipts
cannot clear the UI hold.

ACE slot Load/Unload uses `FilamentServiceClient` on the native command worker.
The client translates the selected unit/slot into the opaque source choice from
the public plan. Unload uses the head's loaded source, including when several
slots share that head. Execution and continuation use the WM helper's command
mutex; Stop runs on the independent control connection. Status polling refreshes
the receipt without repeating execution.

Stop removes an unsent Load/Unload request from the native queue and suppresses
an unsent Continue. Once execution may have reached the helper, the client keeps
the operation-bound Stop intent until acknowledged. The independent control
connection can repeat that cancellation request after a crossed or lost reply;
it never repeats execution or continuation. A stopping operation does not offer
Continue, and a late reply for an older request cannot change a newer dialog.

Each WM receipt carries a persisted `receipt_revision`. Native command replies
and status polling may arrive out of order; the client ignores older revisions
of the same request. A delayed waiting snapshot cannot restore an acknowledged
Continue prompt or replace completion. Newer uncertainty remains visible. This
ordering belongs to the WM helper/screen exchange, not the openACE public API.

Save and load retains its explicit start request while the asynchronous source
review completes. It starts once after successful review; closing the dialog or
losing fresh status cancels that pending UI intent. Ordinary Load/Unload still
waits for the dialog's action button. Hand-fed sources retain the existing WM
dialog route and do not use this ACE operation client. The backend now runs
WM's manual preparation/feed/purge/withdrawal sequence against the openACE
inventory assignment. Head changes during preparation use the public head
coordination API and WM physical provider. No `OPENACE_LOAD_DIRECT` command is
emitted. Review binds the full assignment, while WM's recipe/history projection
contains only its existing physical-policy fields. The adapter encapsulates
`manual_filament.begin/finish/lookup`. WM journals the observation before physical
work and reports its terminal outcome afterward. `metadata_reported` records
acknowledgement independently of physical completion; failed reporting never
replays movement. The producer assesses material evidence, without granting
purge or RESUME credit. Actual-producer offline Load/Unload pairing passes with
emulated WM printer movement; hardware acceptance remains separate.

Print-cancellation handoff and hardware acceptance remain outstanding. The
offline producer factory now passes WM consumer Load, same-head slot switching
and Unload through emulated ACE transport. Native slot callback tests and WM
manual-procedure tests use simulated printer transport; they do not establish
an attended print or installed touchscreen acceptance.

1. **Separate the draft:** preserve its request identity and public API use; extract
   physical execution and openACE translation. Do not add more features to its
   current all-in-one class. Fix error cleanup and result persistence as part of
   this extraction, not by copying them into another service.
2. **One manual path:** make button, macro and remote manual movement use the same
   operation entry point in both modes. Keep the physical callback path separate.
   Verify standalone and ACE behavior with the same caller tests.
3. **Capabilities and lifecycle:** normalize direction/action support, zero-unit
   activation, unavailable backend and both initialization orders. Installer and
   package manifests must ship the new WM+ modules in every build.
4. **Compose procedures:** migrate Load/Unload's shared mechanics and supported
   coordination phases without changing recipes. Migrate Take/Dock and related
   physical controls with action-specific conflict checks.
5. **Complete management and delivery:** finish existing setup/route/profile/status
   screens using their public APIs, then installation/update and native acceptance.

Tests should demonstrate behavior and separation:

- The same manual request works standalone and with openACE; only the adapter test
  double changes. The physical provider has no openACE dependency.
- Button and macro reach the same operation function; openACE callbacks reach only
  physical execution, with one move and no recursive coordination.
- Manual and recipe modes preserve their respective E/parser/override behavior,
  with no added XYZ motion, homing or heating.
- Stop, partial work, failed cleanup, lost reply and restart never replay completed
  movement. A failed terminal write does not incorrectly publish durable success.
- Load/Unload preserves phase order, one prime, removal-pending state and paused
  coordinates. No artificial 50 mm chunking or separate operation per phase.
- Screens use capabilities rather than owner-specific movement branches. Missing
  backend, zero units and unsupported direction produce truthful UI.
- Run the public producer/consumer integration tests with openACE, then validate the
  actual native button path. Do not inspect backend internals to make tests pass.

The broader [contract plan](openace-contract-plan.md) and W01–W15 readiness list
remain the feature inventory. This design defines how WM+ implements that work
without distributing ACE decisions across callers. No source refactor is performed
by this design document.

## Print cancellation boundary

`OpenACEPrintCancellation` encapsulates the public `print_control` port behind
WM's existing print review/cancel endpoints. The native cancellation worker
selects a displayed opaque owner context, validates the review, and sends one
request over its independent transport. The helper retains that intent before
calling the public owner API on the reactor. It never takes the G-code mutex,
runs printer cleanup, or dispatches another `CANCEL_PRINT`.

Owner receipts retain their exact states and explanations. Lost replies permit
lookup of the original identity only. The result panel distinguishes completion
from held, failed, superseded, and no-op outcomes. The native stock confirmation
is intercepted before `quick_stop` and `reset_plr_files` for both owners.
Standalone cancellation continues to use its existing WM procedure.

The owner API and these consumer records have runtime scope. A screen restart
imports a valid current-helper receipt, displays unresolved progress once, and
allows reopening it without any request delivery. Newer observations update
that same identity; late pending replies cannot replace a terminal result.
Stale, malformed and different-session receipts are not imported. Cancellation
of a replacement print still needs a deliberate click with its fresh context.

Restarting the helper or owner is different: these public receipts are not
persistent across backend restart. Reconciliation after that restart and
deliberate recovery from held/unknown outcomes remain separate unfinished work.
