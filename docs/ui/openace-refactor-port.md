# openACE integration on r4

Branch: `feature/openace-refactor`. Current upstream base:
`a3720aa` (`origin/fw-1.1.13/r4`, 24 November 2026).
The pre-rebase branch is preserved at
`backup/openace-refactor-before-r4-20261124` (`b9d875b`).

The installed qualification candidate now incorporates status-poll trim
`f40e3d0`, with standalone and openACE service fields preserved. See the
[integrated status-poll audit](../validation/status-poll-audit-2026-11-24.md#integrated-openace-candidate)
for checks, hashes and live results. It retains the verified WM+ snapshot-reuse
patch. Idle status-response traffic fell from 30.7 to 16.2 KB/s; Klipper remains
at roughly 55–57% CPU. Compact publication prototypes remain uninstalled.

## Integration boundaries

WM+ retains the extracted r4 feature components and owns physical printer
movement. openACE coordination uses public contracts and registered providers.
Dedicated openACE modules keep the `wmp_openace_` prefix; shared printer motion,
service, storage and metadata components retain their generic names.

The rebase preserves r4's operation-bound deferred homing and cleanup, cooperative
Stop, durable calibration checkpoints, file-preparation cancellation and installer
ownership records. The common manual recipe follows r4's temperature policy for
both loading and unloading. Coordinated operations retain owner/session fencing,
receipt correlation and the prohibition on replaying uncertain physical work.

Standalone tool cancellation uses r4's service-owned operation checks. Coordinated
head cancellation uses the registered openACE interface. Pending standalone print
preparation has its own cancellation identity; it cannot borrow an active print
or an openACE cancellation context.

## UI conventions

openACE screens use the shared progress panel, header controls, font aliases,
widget lifetime conventions and stock colour picker. Standalone filament metadata
retains r4's appearance choices; openACE filament fields follow its public metadata
contract. ACE load-temperature drafts remain bound to their source and session.
Standalone and coordinated Stop controls retain their respective receipt rules.

## Verification

- Public openACE pairing: 28 passed in both load orders.
- Focused owner-service checks: 174 passed, two optional skips.
- Installer/configuration checks: 1,231 passed, two optional skips.
- Native UI checks: 57 passed, two optional skips; the one cancellation-cache
  failure in that run passes after its correction on focused rerun.
- Localhost transport and real stock-font fit checks pass.
- Complete backend rerun: 3,183 passed, eight optional skips, one missing-history
  reconciliation failure. Restoring r4's default for an absent historical flag
  fixes that case; all 22 focused recovery/boundary cases pass afterward. The
  complete suite was not repeated after this localized correction.
- Host backend tests use Python 3.11 with greenlet available; public producer
  pairing uses Python 3.8.

The pre-activation ARM candidate SHA256 was
`9eb06ca62b1a23bd5e3759404da08b60f93a8e7e84367279c87782e4972c6ed0`.
Its source/runtime-verified review archive is
`/tmp/wmp-openace-r4-20261124-review.tar.gz`, SHA256
`b373e5e8ae8688147a35d46b1f68719fe501b70627d640490a46ba6485cdd1a2`.
The final Python recovery correction leaves the compiled inputs unchanged. The
runtime manifest was refreshed after verifying those compiled inputs and the
artifact hash. This is a development review candidate, not an installed release
bundle.

## Release qualification

A source rebase and passing host tests do not replace native visual/touch and
printer integration qualification. No printer deployment, restart or motion was
performed for this rebase.

Development coexistence installation requires both `--qualify-unreleased-screen`
and `--qualify-openace-integration`. The latter admits only openACE with its
validated public package contracts; it does not admit AFC, qualify hardware or
change default release admission. Configuration planning and publication retain
their ownership, fingerprint and rollback checks. The exported installer includes
the public compatibility reader.

The qualification path passes 301 preflight/configuration tests and both public
installer pairing orders against the published `source-public-refusal` candidate,
including preservation and rollback of the producer contribution. Isolated
exported installer entry points pass against the current integration artifact.

The first combined activation reached Ready with `extruder_service_ready=true`
and metadata owner `openace`, but native synchronization failed. The selective
Moonraker query returned `identity_persistence: null` for an absent optional legacy
field; the consumer incorrectly required a string. The installer restored WM+
and restarted the prior generation. All 56 original helper hashes matched after
rollback, with no added helpers remaining. openACE's separately installed files
were retained.

The corrected projection treats absent/non-string optional persistence as unknown,
without granting replacement-save evidence. Exact public status replay and the
native projection regression pass. The rebuilt candidate SHA256 is
`a1b16d113fb1077581b2cb735e27a1f02461f08c9ecced2cd031a7f5fb8f8e86`.
Verified qualification delivery: `/tmp/wmp-openace-qualified-20261124-v4`.
The printer baseline backup is
`/home/t13dp/wmp-openace-backup-20261124/installed-wm-and-config.tar.gz`, SHA256
`ef1d1ec045b4e969cc41c6029e7737e58e29b8b4e303e80600476236661ad266`.

Corrected activation completed successfully: client PID `459719`, Klipper Ready,
exact installed artifact hash verified, required backend commands/protocols and
native GUI/status synchronization verified. Public status confirms metadata owner
`openace`, ready extruder service, available head/tool-map/removal services and
filament/dryer protocol 1, with no filament-service error. Print state is standby,
unpaused. Installation journal
`/tmp/wmp-openace-qualified-20261124-v4/.wmp-install-journals/2be5deaa4ed44562a6e49d2c2e33f943.json`
is applied. Configuration backup:
`/home/t13dp/printer_data/config/.wmp-config-backup-65059136e7514576bd7db438ce61df1a`.

The corrected review archive is `/tmp/wmp-openace-r4-20261124-fixed-review.tar.gz`,
SHA256 `3a449bea95976245247bdf431e7147bddfd025c4f0f0aa79199bce478ceadbf0`.
No heating or motion commands were issued during WM+ deployment. The openACE
owner has the handoff for current adoption/configuration checks. Physical
load/swap/print and attended touch acceptance remain unqualified. Print/resume
acceptance also awaits openACE's reviewed handling of the current WM+ RESUME
macro; WM+ did not revert that macro or alter the shared movement contract.

The first attended Green load stopped before ACE feeding during fixed-X Y
homing: contacts measured 5.73125, 5.9375 and 7.80000 mm at X=298. The final
contact exceeded both the 4–6 mm confirmation range and 0.25 mm repeat tolerance.
The installed homing helper hash matches the preceding WM+ installation exactly;
integration did not change it. WM+ invalidated the failed Y reference. The
operator reported a slight motor skip and requested one further home through
the normal WM+ path; the openACE owner is executing that retry with nozzle
target zero. That retry succeeded: initial contact 6.35625 mm, then confirmation
contacts 5.78125/5.91250 mm (0.13125 mm difference). The initial contact establishes
the replacement datum; the two later contacts verify it. No homing tolerance was
changed, no ACE movement occurred and no load retry was inferred.

The subsequent Green attempt failed during physical Head 2 pickup, before ACE
feeding. Dispatch review identified an integration gap: openACE's coordinator
selected the head through its target's native `_CHANGE_TOOL` command instead of
the registered WM+ `HeadChangeProvider`. The legacy lock retries therefore do
not establish a physical seating fault. The physical macro recipes match the
prior WM+ installation after normalizing the provider ownership predicate; that
predicate selects the managed checks only inside the qualified provider call.

openACE owns correction of this outbound dispatch. The existing public seam is
`head_change_capabilities`, `head_attachment`, and
`execute_head_change(HeadChangeRequest(execution_id, head, action))`. Validate
`HeadChangeResult.problem(request)` and preserve correlated exception receipts;
missing/uncertain evidence must not trigger a native fallback or replay. Keep
same-head Take on the provider path. Coordinator-origin selection needs paired
coverage in addition to the previously exercised UI-origin service requests.
Physical retries remain held; no WM+ motion or tolerance change was made.

Later operator-reported homing skips remain a separate blocker. One attempt
failed with native `ZRU-C002` before fixed-X verification; the next reached
6.88750/6.03125 mm and failed the confirmation range. Current read-only status
reports only X homed and nozzle target zero. This evidence does not identify the
physical cause and does not justify loosening tolerances or changing motor
settings. The legacy pickup attempt also performed an internal re-home/retry;
correcting coordinator dispatch must prevent bypassing WM+'s managed path.

Idle CPU investigation is also pending. A bounded five-second read-only sample
measured Klipper at 91.5% of one core and the client at 30.6%. Native status
polling is bounded to at least 700 ms between starts, with a 250 ms worker sleep
and cached object discovery. WM+ currently requests the public openACE snapshot
multiple times within a material-status publication (removal review and dryer
enumeration), which may amplify producer snapshot cost. Public query latency
alone did not isolate this: even the tiny webhooks response took 426–478 ms under
concurrent load. No profiling controls, polling intervals, services or motor
settings were changed. Profile evidence is needed before attributing the skips
to CPU load or making a live optimization.

Producer-owned low-overhead Python profiling subsequently identified repeated
WM+ status-reader calls as a substantial hotspot. The offline WM+ correction
shares one public snapshot across status readers within one publication, fences
owner replacement and returns independent trees. Commands remain fresh even
inside a publication scope. A two-unit test preserves output while reducing
snapshot construction from five calls to one. The backend gate passes 1,783
tests with three skips; the latest localized owner-change guard passes all five
focused tests. The repeated controlled comparison below subsequently qualified
and installed this optimization.

Review artifact: `/tmp/wmp-openace-status-reuse-20261124.tar.gz`, SHA256
`049b01b217d412e77acf89c8c6327fda785cc0a0c0542d992b10be87a98ba4ba`.
It contains five WM+ modules, exact baseline/updated hashes and tests. The
proposed controlled comparison keeps the producer and screen binary fixed,
restarts only Klipper after backed-up helper publication, and compares settled
CPU/profile windows. Native profiling did not run because the printer's `perf`
wrapper requires a missing `perf_5.10` binary; no tool was installed.

The current public physical head provider explicitly refuses a running print
stream. Idle/paused capability does not authorize coordinated running-print
selection. That contract and its paired coverage remain necessary before print
acceptance; neither raw native fallback nor an inferred idle capability closes
the gap.

The authorized WM-only CPU comparison was attempted, then rolled back. Baseline
Klipper CPU was 90.32/89.99/90.16% across three ten-second windows. Five helpers
and their ownership inventory were published using the standard receipted
material publisher; only Klipper was restarted. Backend Ready/protocol checks
passed, but the unchanged native process failed the fresh-status gate, so no
post-patch CPU window was accepted. All six resources were restored exactly;
the recovery journal is restored. Klipper is Ready/standby/unpaused, all heater
targets zero. Original-code settled CPU afterward was 86.74/83.39/83.34% for
Klipper and 30.28/29.66/28.88% for actual client PID 459719. The service wrapper's
zero CPU reading is not a native-client measurement.

Native process PID 459719/start ticks 9261446 and its binary remained fixed.
The old diagnostic entry did not establish a stalled worker: subsequent review
confirmed routine logging stops after 60 entries unless navigation/failure
changes. Passive traffic observation showed active screen queries. The original
verification gate was therefore unsuitable for a mature client across a backend
restart. The first comparison provides no post-patch CPU result.

Comparison evidence: `/tmp/wmp-status-reuse-comparison-20261124.json`; backup:
`/home/t13dp/wmp-status-reuse-backup-20261124-ddb6b11f`; recovery journal:
`.wmp-install-journals/153560fe92ce4314b08ff978802429aa.json`.

The repeated comparison validates complete HTTP response bodies from sockets
owned by the actual native client, rather than inferring liveness from the old
diagnostic line. A bounded passive capture verifies HTTP 200, complete JSON,
Ready state, current WM+/openACE sessions and unchanged query workload before
and after the WM-only change. Capture is separate from the three ten-second CPU
windows. The baseline capture validated 16 current-session responses; baseline
CPU was 84.04/83.10/87.30% for Klipper and 29.64/29.96/29.27% for the client.

The repeated comparison succeeded and the five-helper patch remains installed.
Post-change CPU was 56.41/56.03/55.88% for Klipper and 28.26/28.96/29.39% for
the client. Mean Klipper CPU fell from 84.81% to 56.11% (28.71 percentage points,
about 34% relative reduction). Client CPU remained about 29%. Sixteen complete
native responses were validated before and fifteen afterward, all HTTP 200 with
current sessions and identical query shape. Actual client PID/start time,
screen hash and the 174-file producer digest remained unchanged through final
verification. Klipper PID is 477283; it is Ready/idle/unpaused with targets zero.
No homing or filament movement was performed, and no fix for the skips is claimed.

Evidence: `/tmp/wmp-status-reuse-comparison-20261124-v2.json`; backup:
`/home/t13dp/wmp-status-reuse-backup-20261124-78338ea9`; applied journal:
`.wmp-install-journals/22346fe7a08c4ba9ac45499689b1b40f.json`.

An offline logging-only Y-homing diagnostic patch is prepared, **not installed**.
It records each CoreXY stepper's start/trigger/halt counts, step distance and
trigger/halt-derived signed Y delta per tap. Existing trigger acceptance,
thresholds, speeds, dwells and moves are unchanged; no extra MCU query is made.
All 77 focused XY/raw-homing/cancellation tests pass, including distinct halt
history and logging before an unchanged failed-contact refusal.

Installed `homing.py`, `stepper.py`, `mcu.py` and `stepcompress.c` match retained
1.1.13 firmware. Start is the pre-move nominal MCU position; halt is read after
homing-end synchronization with the MCU step counter; trigger is reconstructed
from queued step history at the endstop's converted timestamp. These are not
independent physical encoders. The installed shaper C source matches WM+'s known
backport. No retained compiled helper exists for binary comparison, so compiled
provenance and the cause of the discrepancy are not established by this audit.

Offline review: `/tmp/wmp-xy-homing-diagnostics-20261124.tar.gz`, SHA256
`24c402feb2dc8dfdf31bae91d6dafcef4d21191880fd9c048d84bbd7165d8e03`.

The independent traffic audit and offline WM publication draft are in
[`prototypes/screen_publication`](../../prototypes/screen_publication/README.md).
The native worker's full HTTP poll is separate from the stock client's existing
WebSocket delta stream. Passive ten-second windows observed 13 native full
queries/304,476 wire bytes versus 40 stock status notifications plus ten process
notifications/20,533 payload bytes. Initial stock subscription contents were
not captured. The draft includes standalone mode, a thin publisher, session-fenced
native delta reconciliation and revisioned page-demand metadata. Ten tests pass;
production readers, endpoints, subscription transport and UI wiring remain to
be implemented. No live publication or polling change was made for this draft.

The offline paired reader now consumes the public `openace_live` draft and its
exported manual/M600 and unit idle/unreadable/disconnected fixtures. Eleven
tests pass, including native C++ reconciliation. WM's observation heartbeat may
renew ACE display-delivery liveness only after both full snapshots on the same
healthy combined subscription epoch; it does not certify sensor/device freshness
or grant command permission. Stream/object loss and either session change require
resynchronization. Explicit null clears a prompt; unreadable slots remain unknown.
No inventory cache is enabled: the producer has no general inventory revision or
section-read API yet, and its live UUID is unrelated to the legacy integer session.


The [field-by-field installed polling audit](../validation/status-poll-field-audit-2026-11-25.md) identifies only six
changed scalar values in 27 idle replies. The target architecture is cheap
change-driven publication and a persistent subscription with incremental UI
updates. The compact HTTP successor remains an offline comparison build;
no further printer activation is authorized by this audit.
