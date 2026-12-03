# Hand-fed filament ownership and prior integration prototype

WM+ owns the complete physical Load/Unload workflow for hand-fed filament,
including preparation, prompts, withdrawal, purge and completion checks.
openACE owns filament metadata. Installing openACE, including with zero ACE
units, does not transfer the hand-fed workflow to an openACE operation facade.
The remaining WM+ change is to reuse its existing physical workflow and report
metadata through the public interface, replacing the legacy
`OPENACE_LOAD_DIRECT` delegation.

The remainder of this document records an earlier direct-operation prototype.
Its owner-driven direct facade and associated handoffs are superseded and are
not release requirements. Existing physical recipe work can be reused within
WM+. Current delivery scope is maintained in
[release readiness](openace-release-readiness.md).

## Public interface gap

The existing Load/Unload entry points do not yet provide the complete correlated
owner-operation contract needed by the WM+ screen. In particular, direct
insertion waits, withdrawal-complete/removal-pending outcomes, operation-bound
Stop and reconnect lookup need supported public semantics. Command completion,
human-readable operation labels and inlet presence alone are insufficient.

The openACE owner is preparing a thin public facade over its existing workflows.
Reuse the declared printer operations for physical head selection, service
positioning, temperature, unload preparation, purge and wipe. No duplicate
whole-recipe provider or action-specific coordination engine is required merely
to match WM+ button names. The published API is the implementation boundary.

Preparation alone is insufficient for direct unload: the owner needs a receipt
for completed physical withdrawal. The proposed narrow printer operation runs
the existing tip-shaping/withdrawal recipe on a prepared mounted head. Its inputs
are physical head, execution identity, actual loaded material and applicable
temperature limits. Planning accepts an optional reviewed temperature and returns
the required target; execution requires that resolved positive target. Recipe
class and distances remain printer policy. Existing scoped ownership and Stop checks apply.
The public leaf invocation/result schema is agreed and implemented by the WM+
provider. The owner facade and screen path are not yet wired.

The shared `_TIP_SHAPE_MOVES` recipe now accepts `ACE_ASSIST=0` for this direct
source path. It suppresses both ACE assist hooks while retaining every physical
move, barrier and optional invocation report. The default retains coordinated
ACE behavior. This parameter is a physical recipe detail, not admission or proof
of unload: the forthcoming provider must still verify the prepared head,
temperature, owner context, completion report, motion settlement and parser
restoration. It reports inlet present/clear/unknown separately; openACE retains
responsibility for authoritative material state and provenance.

WM+ now shares a single unload material/temperature policy between standalone
planning and the internal read-only withdrawal planner. The latter checks the
installed physical head and recipe, material limits, heater margin and minimum
extrusion temperature without mounting, heating, moving or writing state. Unknown
materials and invalid/conflicting temperatures are refused rather than guessed or
clamped. Seventy-one focused planner and existing filament-sequence tests pass.
The public adapter now returns the typed plan and executes the typed withdrawal
request with the target-supplied checkpoint. Execution revalidates the reviewed
temperature and current hardware/context; this read-only plan is not permission
to move. Older printer recipes without the checkpoint capability refuse before
motion.

The shared public leaf contract now defines `ManualWithdrawalPlan`,
`ManualWithdrawalRequest` and `ManualWithdrawalResult`, with
`execute_manual_withdrawal(request, checkpoint)`. The target supplies an ephemeral
no-argument checkpoint that raises when the scoped operation must stop. WM+ must
preserve that error and attach the correlated result while still attempting
independent motion drain and parser cleanup. The callback never enters a journal
or status payload.

The existing recipe has optional checkpoints before each extrusion command and
after its final post-barrier completion report. Default callers retain their
existing behavior. The new evidence reader accepts only a matching invocation,
recipe and internally consistent post-barrier phase report. A known completed
prefix supports `partial`; an issued command, unknown prefix or stale report
supports only `unknown`. Full recipe completion remains recorded even if later
cleanup fails; neither outcome establishes an empty inlet or grip. Provider
registration and checkpoint-command binding are implemented. The provider
normalizes overrides for the existing recipe, drains submitted work and restores
the parser independently of cancellation. It latches callback failures so vendor
macro exception swallowing cannot turn Stop into success. Inlet readings use WM+
sensor freshness checks; an unavailable reading remains unknown.

The current focused gate passes 121 physical/provider/adapter tests against the
explicitly shared public leaf contract. It covers all four recipe classes,
zero ACE assistance, typed request/result correlation, Stop before the final
pull, swallowed checkpoint errors, later barrier/parser failure, temperature and
head checks, unknown inlet readings and paused-file replacement. Existing macro
checks also pass. The full owner facade, native screen
integration and physical qualification remain required; these tests do not prove
the whole Load/Unload workflow is ready.

The explicit public pairing factory is frozen at
`/tmp/wmp-manual-withdrawal-pairing-20261114`, with source and harness hashes.
It exposes the actual registered provider and test controls for temperature,
inlet presence, Stop after the completed prefix and cleanup faults. Three smoke
tests pass. The openACE owner can invoke this provider through the agreed target
interface without inspecting WM+ fixture internals. The command runner remains
modeled. Actual target/provider pairing subsequently passes seven cases, recorded
at `/home/anselor/openace-review-artifacts/paired-manual-withdrawal-20261114` with
source hashes and `test.log`: present/clear/unknown inlet, Stop before dispatch,
Stop after a completed prefix (ordinary and swallowed exception), and parser
cleanup failure retaining full withdrawal evidence. Neither side issues ACE
assist or Resume. The two modeled printer ports establish callback compatibility,
not shared real reactor/parser mechanics or the owner material workflow.

## Required cooperation

This hand-off follows the current [contract plan](openace-contract-plan.md).
WM+/printer software retains the physical unload procedure. openACE supplies
only relevant resource coordination and authoritative material/recovery state.
A general scoped service interface can satisfy this contract; extending the
existing unload command or adding a direct-unload command is not mandatory.

Bind the explicit physical head, actual direct source, session and request to the
existing mounting, positioning, heating and tip-shaping procedure. Support a
direct-only installation with zero ACE units. Direct unload must not issue ACE
feeder/assist motion or reinterpret the head as a virtual tool. Report physical
completion or partial failure through the agreed material-state boundary.

Required UI-visible outcomes:

1. Named stages for mount/position, heat, retract, and remove filament; actual and
   target temperatures during heating.
2. Separate completion of extrusion retraction from inlet sensor clearance.
   After confirmed withdrawal, show “Withdrawal complete. Please remove filament.”
   If the inlet still sees a strand, publish withdrawal complete/removal pending,
   with released or unattributed strand state and retained original identity/history.
   Do not set `HeadLoad.empty` while presence remains. Readable clearance or an
   applicable explicit backend attestation settles removal; presence never identifies
   or promotes a source to verified loaded.
3. An explicit STOP and terminal result bound to the operation, with unresolved
   motion or persistence failures retaining the owner's recovery hold. Status
   polling and reconnect must not repeat motion or implicitly resume a print.
4. No Z homing for filament service. Preserve a paused print's coordinate frame
   and material-change context. Do not implicitly permit XY homing while paused;
   the current target refuses service positioning when printing/paused and unhomed.
   Refuse movement if the required frame cannot be established safely. Independent
   idle homing policy remains WM+'s. Head selection and purge-area travel remain
   printer/WM+ procedures coordinated with relevant work. Completion must not resume printing.
5. Durable identity and outcome reporting usable by WM+ after client/backend
   restart. A successful command acknowledgement alone is insufficient evidence
   of completed unload or filament removal.

## WM+ implementation work

Bind the existing physical procedure and numbered service screen through the
agreed cooperation boundary, using actual head/source/session and supported
capabilities. Map physical stages, settlement and loaded-state results back to
the UI. Remove presence-based standalone restrictions once their replacement
checks cover actual conflicts; do not bypass unresolved owner obligations or
create another physical unload implementation.

Acceptance must cover direct-only and mixed ACE/external configurations, successful
unload/removal, cancellation, stale owner/session, disconnect, lost acknowledgement,
and restart with an unresolved result. Confirm no ACE feeder movement for the
direct source, no automatic resume, and no lost filament identity. Qualify only
these changed owner interactions; do not repeat unrelated stock UI behavior.

Consumer acceptance must explicitly verify that a present strand after withdrawal
remains removal-pending with provenance/history retained, and that an unhomed
paused service refuses movement without homing or changing the retained frame.
