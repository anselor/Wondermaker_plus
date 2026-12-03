# openACE integration and joint release readiness

## Current release gates

As of November 29, the printer runs WM+ screen
`0d95605765f3bb709386ffb5c8c889d415fded736eff15001fb7ed8939d9fc89`.
The openACE agent confirmed `b5e2e0d` is installed and holds the printer
for a supervised Slot A1 load into Head 2. The paired test will then stop
during feed and load from the other slot to check shared-path recovery.
WM+ displays the backend's recovery message. The shared-path result and
the touchscreen check of the widened **Stop Now** caption are pending.

The second ACE has been adopted and its slot assignment verified. Its
load and removal flows still need live acceptance. Runout notices during
motion and power-loss recovery also need live acceptance. The installer
remains in qualification mode.

## Qualification history

The paired R5 qualification build was installed on November 28 with openACE
`f07ae2b` and WM+ screen SHA256
`f6fb984bd834eac0cc15aa848081c998a2f26bb3cb0f0f88a60149c8757af9c7`.
The qualification installer verified the loaded binary, native GUI and
status synchronization, and the running Klipper protocols. Passive
readback showed Ready, Standby, zero heater targets, idle openACE, and
unchanged filament state across all four heads. Installation involved no
motion or print start. The package remains qualification-only. The
single-checkpoint redesign is still local.

The second passive check confirmed Home rendered, the top bar was clear,
and the per-head filament colors appeared. Manual extruder and nozzle editor
services reported ready. The second supervised session started at 15:42 ET.

The first Moonraker-started print progressed through homing and bed heating
while Home showed only “Printing…”. The openACE agent captured active
`wmp_screen.print_preparation` status with a current operation ID and ordered
steps. The installed WM+ screen projected that status only in standalone mode.
The local correction projects the same printer-owned startup status in both
modes. The host projection test passes. The automatic panel and its step
transitions still need visual verification on the printer.

The same session showed only head dots on the Home filament tile despite a
connected ACE. The subscribed status carried the unit, slot colors and physical
assignments. The tile's projection read the previous management shape. The local
fix projects the subscribed inventory, shows connected ACE units, and keeps
direct spool indicators alongside them. The host test confirms the subscribed
unit, color, assignment and feed mode reach the projection. Layout on the
printer remains to be verified.

The isolated qualification bundle for these two regressions has screen SHA256
`b81af99c60a092dc8063614c5369f3851ae46a1dfa7f690d35877443b8d58280`.
Its runtime dependency hashes match the installed pairing. Local verification
passed the 24 delivery-export checks, the status projection test, and the
native widget lifecycle test.

The session also verified phase captions through a filament swap,
disconnect/reconnect prompt updates, paused nozzle heating and jog, and a
Pause/Resume cycle. Klipper returned to Standby after Stop during a swap,
but the cancel panel stayed open. Tools showed corrective Unload for the
interrupted filament and could not find its slot. The main Resume button
looked available during an active resume and while the unit was disconnected.

The reviewed combined follow-up bundle, SHA256
`e8e55997e051a9ed2e16c27fe207dc7911cdc099e37eadb713f8ebd3217c2acc`,
also uses the subscribed inventory for the Tools source label and corrective
Unload. It disables main Resume during an active resume. Both Resume controls
respect an explicit unavailable flag for a disconnected unit and keep other
attention messages actionable. The cancel panel consumes the job's terminal printer
status independently of filament and preview enrichment. Host tests passed
for the projection, widget lifecycle, and cancel transport. These changes
await the next supervised pairing.

The screen initially hid Adopt for a second, unclaimed ACE because its
loopback client declined the on-demand editor GET. Allowing that exact lookup
and projecting its editor revision restored the route in a subscribed host
replay. The replay passed from one adopted unit to discovery and then two
adopted units. The next live pairing is openACE `559fb4d` with screen SHA256
`7a77ccaf967bd70512a817d4222776d088b8446fd575a4a310f2cb135b87930a`.
The qualification installer verified the artifact, GUI and status
synchronization. Readback showed Ready and Standby with all bed and nozzle
targets at zero. The second unit was unplugged at handoff so discovery and
adoption from the screen can be observed.

The first screen walk on this pairing verified the idle Home tile with four
ACE slot colors and two direct spool dots. Filament showed the connected unit
and the four slot-to-head assignments. Tools Head 2 showed its current source
as `ace0 / Slot 2`. These observations cover the idle display portion of
S2-06. The in-transit Unload, disconnected and resumed print, and second-unit
adoption portions still need their own live evidence.

The Filament page showed the second unit's Adopt action when it was
reconnected on the new pairing. This verifies the discovery line of S2-10.
The owner tapped Adopt and the screen registered the unit. The new unit and
four empty, unassigned slots appeared without a restart or config edit.
Selecting Head 4 for all four slots then exposed a Save failure. The installed
screen preview used the subscribed inventory, but its write adapter rebuilt
the edit from the legacy management object. The local fix uses openACE's
physical slot-assignment service and shows Save result messages in the unit
editor. The assignment review uses two columns for the four slot rows,
allows scrolling when the panel is shorter, and pads the selector captions.
The command adapter test verifies a single request for four previously
unassigned slots, an unchanged reviewed tool table, and slot-by-slot status
readback. Assignment, text fit, Load and removal still need live verification.
The isolated Save and text-fit bundle is SHA256
`a30cbb9554b0a82d0315fe8a9e524268d6250ef0fc4b5c372ac45f3ea2da1af0`.
All 27 offline checks passed against the exact bundle. The installer verified
the running screen, backend and status synchronization with openACE `559fb4d`.
At handoff, the printer was Ready and on Standby with heater targets at zero.
Both ACEs were connected, the second unit's four slots were still unassigned,
and the backend advertised slot assignment. This verifies the installation.
The owner saved all four slots to Head 4 from the live editor. The helper
reported complete and openACE status confirmed all four assignments and
allocated tools T6–T9. The walkthrough then found an unnecessary banner
listing empty configured routes on the idle Filament page. The local UI
removes that derived banner while retaining producer attention and
print-specific mapping feedback. Load, removal and the updated banner
behavior still need live verification.
The same walkthrough found that a Save confirmation could reappear on a
later visit. The local editor now shows the result on the matching draft,
clears it on close, reopen or a new edit, and retains the saved assignments
in the editor. Native lifecycle checks pass on this follow-up.

For UX-01, the two agents agreed to use openACE's unit and slot labels in
Home, Filament, Tools, print mapping, the dryer, unit edits and the
discovery/adoption screen. Commands and persistence continue to use the
internal IDs. The openACE editor will supply the proposed letter for
unclaimed devices. Unit letters stay assigned to the same device across
restart and when another unit is removed. This work follows the current
pairing's second-unit verification.

The UX-01 and UX-02 follow-up is installed as WM+ screen SHA256
`7521b1778515ca2dbec7c27857979ceae075328811f23331d76cab473a5b1dec`
with openACE `7f4c60e`. It includes the scoped Save result, removal of idle
route banners, the edited-slot highlight, and a question-only removal
confirmation. Twenty-seven exact-bundle tests and five openACE producer
fixture replays passed. The installed pairing reported Ready, Standby, and
zero heater targets, with units A and B publishing labels A1–A4 and B1–B4.
The idle screen walkthrough verified Filament headings and all eight slot
labels, the A2 source on Tools Head 2, and the absence of an idle banner.
The ACE B editor showed Remove at the bottom right with no ID line,
clipping, or scrolling. The removal confirmation showed only the question,
Cancel, and Remove. The agent cancelled it, leaving both units registered.
Live acceptance still needs changed-selector highlighting, Save feedback,
Adopt wording, Load, Remove, and messages during a print.

The next UX-02 candidate is screen SHA256
`564e199565a16acb10a29a10177a55aee05f0afe55c3debdb6ef951ca46616a9`
(build ID `2331767b26686b39`). Confirmed unit and filament saves now close
the editor, Remove uses the shared confirmation, and explicit empty-slot
reports render as outlines. If the same unit’s settings changed while an
edit was open, Refresh lets the user discard the stale draft in place.
A changed registration or printer session still invalidates the review.
Ninety-one package checks, four candidate component tests, five openACE
`7f4c60e` producer fixture replays, and the integration worktree’s native
LVGL lifecycle test passed. Printer configuration, Klipper helpers and
device files match the previous delivery. Installed against openACE
`6b6332b`; the installer verified the artifact and GUI/status synchronization
for screen PID 363356. The printer reported Ready, Standby, and zero heater
targets. ACE A reported four present slots, ACE B four empty slots. The
openACE agent’s live walkthrough verified the Filament and Home empty
indicators and that Cancel left both units registered. The B1 unassignment
committed at configuration revision 1, but the editor stayed open. The
walkthrough also found the changed selector highlight was hard to see and
the Remove dialog used a different button order from Stop. The follow-up
keeps a Save pending while its matching helper receipt and assignment status
arrive, strengthens the selector highlight, and follows the Stop dialog’s
button order and colors. Follow-up screen SHA256
`cd55e7f34dd948d8539417ce379c8bab3e702361c9bb040ef7be3707acf0d2ad`
(build ID `4062adf32ab4088b`) passed native mapping and lifecycle tests,
four exact candidate component tests and 91 package checks. Installed
against openACE `6b6332b`, it passed artifact and GUI/status readback (screen
PID 368157). The printer was Ready and in Standby with zero heater targets
and both units connected. The openACE agent has the printer for the
follow-up walkthrough.
The follow-up walkthrough confirmed the changed B1 selector was visible,
confirmed Save returned to Filament without a success line, and Cancel on
the Remove popup preserved both registrations. B1 was restored to Head 4
after the check. The walkthrough identified a remaining visual difference
from Stop: left-aligned text and square buttons. The local source now
centers the text and restores the button radius. The native lifecycle test
and 91 package checks passed. WM+ screen
`6b5673e57c95aecdcfd77076e90d9a1eddb8dc1532cae43bb54c199b4bcb011c`
was installed as PID 380860, with artifact and GUI/status readback verified.
The openACE agent took the printer for dialog and print workflow testing.
The owner deferred loading from ACE B for this session. Door-open wake is
a separate reported regression. Both closed switches were visible in the
compact feed and the wake hooks were loaded. PID 408114 runs as root and
`/dev/input/event0` is the Goodix touchscreen. During the read-only check,
the requested and actual backlight levels were both 255 and the hook logged
no wake attempt. The host bridge and exact firmware 1.1.13 profile passed.
The subsequent idle trace confirmed actual and requested brightness at zero.
Both physical and published switches stayed closed during the capture, so no
door transition or wake attempt was observed. A physical door-open test with
the display asleep is still needed. The local R5 fix sends each fresh door
observation from the validated subscription to the wake hook before optional
UI metadata reads. No additional polling is required. The live check must
verify both the switch transition and the display waking on the same build.
On the follow-up installed screen `8f2972866042`, PID 479903 logged active
wake hooks. The one-minute passive trace saw both switches closed in both
the physical and compact status objects with brightness already at 255.
Five subsequent readbacks showed healthy status with reported producer age
between 0.14 and 0.90 seconds. The trace contained no door transition
and does not qualify physical wake.
The subsequent physical check on the same installed build saw both door
switches and compact fields transition from PRESSED to RELEASED. The wake
log recorded a successful injected touch on PID 479903 at 00:48:27.846 EST,
and the passive sampler saw actual brightness at 255 about a second after
detecting the opening. This verifies that the hook ran on the physical edge
after the coordinated screen and Klipper restart. The owner independently
confirmed the sleeping display woke without touching it.

The material-based dryer page (WM-14) is present in the earlier paired
artifact `7de826ad2282`. The 04:54 reconciliation and 11:33 subscription-base
source trees omit it. The 15:32 paired install `f6fb984bd834` is a confirmed
affected artifact: it contains the manual minutes field and omits the
material chooser. The regression predates the later inventory projection
changes. The current producer projection and command worker already carry
policy, countdown seconds and the material token. The local consumer restores
the policy page, hour entry, countdown, press/release review. It also displays humidity when
reported and shows the actual target while a print is feeding.

The idle Dock/Mount backend from the earlier paired patch remains in the
current tree. The compact nozzle editor's Filament entry again replaces the
card contents and suspends the WM+ Filament refresh until close. Native replay
verified restoration of the visible controls in both owners. Local ARM
qualification artifact `b7a7675acb22` passed build identity and staging
verification. The follow-up
hides confirmed disconnected units while retaining their widgets. Native
replay verified no action fires when the unit disconnects during a press
and the same card returns on reconnect. The restored dryer must be
checked on the paired printer, including Start, Stop and temperature change
while feeding. The scoped ARM qualification artifact `94a0262c9c2c` passed
source binding, glibc floor and packaged dryer-control checks. Native replay
passed for the policy page, countdown, Start gesture and MATERIAL dispatch.
The artifact is installed with openACE `f889fe3` and screen PID 466659.
The installer verified the exact artifact and GUI/status synchronization.
Live backend readback shows 23% for ACE A and 46% for ACE B, and confirms
that START_PRINT accepts the per-job PRIME=0 option. The live ACE A page
showed 23% humidity, 30 C, the recommended PLA profile at 45 C, the
limiting spool A1, an 8-hour duration and the profile chooser. During
the coordinated PRIME=0 run, reported filament usage stayed at zero
through the prime move and into the body. Screen Stop during the next
change displayed Print cancelled and the printer returned to standby
in 21 seconds. Then the second R0-01 soak row on the same pairing
passed Pause and Resume at all five tested filament-change stages and
completed the dry print. Visual inspection of the bed and physical door
wake remain pending. Screen `8f2972866042` is now installed as PID 479903.
It retains the dryer and wake changes and adds the compact nozzle editor
and disconnected overview behavior. The installer verified the binary,
GUI and status synchronization, Klipper Ready and zero configuration
file changes. The printer was released for a physical walkthrough.

The owner confirmed that the dryer page looks good and that the bed was
clear after two PRIME=0 dry runs. The owner is performing the physical
wake check on `8f2972866042`. The live trace confirmed brightness zero
and closed physical and published switches before the test.

UX-07 addresses the observed 25 to 163 seconds that stock Pause could
wait behind a filament change. The WM+ Home button uses the scoped openACE
operation ID and pause intent during a running print-time selection or
Resume redo. The WM+ client revalidates the current operation before
dispatch. Ordinary printing and START_PRINT preparation retain the stock
Pause path. The native lifecycle, seven subscription request-count replays,
117 packaging/helper checks and ARM source binding passed. The sealed WM+
artifact `46910db57c1f` is installed alongside the openACE build containing
`832f0cd`, as screen PID 494382. The installer verified the exact binary,
GUI and status synchronization, and Klipper Ready. Door wake on the
new pair remains pending. During the Home Pause hardware walk, a press
during tip shaping reached the scoped stop in 16 seconds and the printer
reported paused in 20 seconds. The pause dialog showed the specific
openACE message. Resume re-selected T2, loaded A2 and continued the dry
print. The earlier queued Pause at that stage took 163 seconds. The
remaining Home Pause stages still need their physical walkthrough.
The local feedback follow-up shows Pausing and disables repeat presses
while the scoped stop is pending. An explicit refusal restores the button
and provides an inline status message.
The feedback-only candidate `b48ac852c3b6` is installed as screen PID
507676. Exact binary, native GUI/status synchronization and Klipper Ready
were verified. The passive restart trace observed about 41 seconds from
the first unavailable sample to Ready and healthy publication. Fresh
native diagnostic status was sampled 6.46 seconds after Ready.
These are sampled diagnostic times. On the live feedback build, pressing
Pause during feed displayed Pausing in about one second. The selection
stopped at four seconds and the print paused at six. Resume selected T2,
loaded Teal A2 and continued. The run exposed an obsolete factory
ZRU-M005 runout warning after a managed change with a temporarily clear
head sensor. The local follow-up filters the four factory runout codes
during managed change and redo states, and clears a stale idle line only
when the matching unit-fed head is loaded and its sensor confirms
filament. openACE's own alerts are unaffected. Native lifecycle and
projection replay passed. The openACE agent verified by screenshot that
the stale warning cleared on the printer. Reproducing temporary sensor
clearance during a live managed move remains pending.

The Home filament tile stacks up to three external spool indicators in
one column beside the ACE units. Native tests verified spacing, adoption
badge clearance and the standalone four-spool row. On November 29 the
installer verified the running ARM artifact `e32039d6048f`, touchscreen
PID 533605, native GUI/status synchronization and Klipper Ready. The
openACE agent confirmed by touchscreen screenshot that two external spools
stack vertically beside two ACE outlines, with no overlap. The connected
unit showed its four slot colors and the disconnected unit was struck through.

The reviewed stop-after-pullback contract is in openACE `0db9e6f`.
The staged WM+ ARM artifact `6b8e53b1306c` passed 117 package checks.
Native regression checks verified natural completion, immediate second
press and cancellation isolation across printer sessions and filenames.
The paired hardware test still needs to cover natural pullback completion,
an immediate second press and Stop during feed. On November 29, openACE
`c23d008` and WM+ `6b8e53b1306c` were installed together. The installer
verified the running artifact, touchscreen PID 636377, native GUI and
status synchronization, and Klipper Ready. The printer was released to the
openACE agent for the supervised hardware test.

The supervised dry-file test passed Pause during pullback, Pause Now during
tip shaping, and Pause during feed, each followed by a successful Resume.
The first Stop during pullback interrupted immediately and left the filament
in transit. The native loopback client rejected the Stop abort payload and
the worker fell through to cancellation. The status caption also overlapped
the Home controls during deferred Pause. The staged qualification build
`e8f6f84b9aa9` sends scoped Stop with the operation ID and `intent=stop`,
sends Stop Now with the same ID and no intent, and uses the shorter caption
“Finishing pullback…”. The actual loopback HTTP regression, cancel worker
and native widget tests passed. The installer verified the running
artifact and status synchronization for touchscreen PID 646310 with
Klipper Ready. On that pairing, the shorter Home caption fit beside Pause
Now, pullback finished, and Resume completed the change. First Stop reached
openACE as a deferred request, with cancellation sent after the operation
ended. A transient disconnect of the second ACE interrupted the first ACE’s
pullback, leaving filament in transit. openACE is reviewing a fix to limit
disconnect handling to waits that depend on the affected unit. Deferred Stop
with completed pullback, Stop Now, and Stop during feed subsequently passed
on WM+ `e8f6f84b9aa9` and openACE `4988b65`. First Stop completed the
pullback before cancellation. Stop Now interrupted tip shaping, and Stop
during feed cancelled immediately after the operation stopped. The retest
also found that Stop Now wrapped inside its button. The next WM+ candidate
widens the cancel panel's action button.

For UX-08, openACE `cd2445d` publishes an empty description for an
unnamed unit. The WM+ editor passes that description through to the
keyboard. The Filament page shows “ACE A” or “ACE A - left” without
the connectivity suffix and hides disconnected unit cards. Native replay
passed. The combined WM+ artifact `cc192cb73364` also widens the Stop
Now button and includes both installer contract markers. The installer
verified the running binary and status synchronization for touchscreen
PID 668391 with Klipper Ready. Touchscreen testing confirmed that unnamed
units display their letter alone, the keyboard opens empty, and saving
“left” updates both the header and openACE status. Saving an empty
description was blocked by the WM+ keyboard and draft validation.
Candidate `0d95605765f3` accepts an empty description and keeps the
existing fenced request and matching status readback. Native replay
passed. The installer verified `0d95605765f3` running on touchscreen
PID 686436 with status synchronization and Klipper Ready. On the
touchscreen, saving “left” displayed “ACE A - left” and published
“left”. Clearing the field with Backspace, OK, and Save restored
“ACE A” and published an empty description. The Stop Now caption
check remains pending.
The next dry run paused during its initial A1 load before reaching the
caption check. The previous Stop during feed had left the head recorded
as in transit with A2, and the initial load showed no unload phase.
openACE is investigating the transition and the owner is checking the
filament path. The printer remains with openACE.
During the hold, the current worktree passed 37 status contract tests
covering WebSocket delivery and producer publication. A targeted
observation, adapter, print-preparation and cancel run passed 58 tests
with two skipped.

The WM-16 port keeps the R4 guarded motion changes intact, including the
backend refusal whenever openACE or AFC is loaded. R5 adds clearance
receipts to the event-driven maintenance stream, validates the dedicated
Stop payload and refuses UI submission outside idle standalone mode.
The R4 focused harness passed 15 checks, and the R5 publication/state tests
passed 20, including an in-place clearance-progress update. A separate
candidate carries these changes for review. The exact diff and the limits
of the R4 screen-loss and probe-loss behavior were sent to the openACE
agent. Hardware qualification requires a standalone window and an agreed
method of producing a clean bottom-switch miss.
The earlier clean-miss-only artifact `ca8bb6293ad4` was installed in the
standalone window and verified Ready. The ZRU-C016 extension from R4
`73a7427` was subsequently ported offline. It keeps the vendor shutdown in
force. During subscription loss, R5 reads a narrowly scoped recovery hint
after retiring live status. It permits a separately confirmed Restart only
for a current standalone shutdown receipt. The one-use lift offer arrives
through the normal maintenance subscription after Ready. The R4 harness
passed 18 tests against the R5 backend. R5 projection and native replay
passed, including expiry of the Restart evidence. No induced fault or
physical motion was used for this verification.
The owner deferred physical qualification. openACE was restored with
the exact original printer configuration and healthy ownership readback.
The offline R5 artifact `1536cabc1cef` passed source binding and 117
package/helper checks. It remains staged. The earlier screen
`ca8bb6293ad4` remains installed for the unplug test.



The bundled run on openACE `bf20a11` with this screen confirmed the
mesh-disabled half of S2-07. Preparation displayed from start through first
layer, showed loading the saved mesh without a probing step, and dismissed
at first layer. The completed cube showed its thumbnail, filename, 2m 11s
duration and 0.04 m used. OK dismissed the result. See
[Print Completed](review-artifacts/openace-r5-20261128/print-completed.jpg).
The late-binding change remains local. In the mesh-enabled run the owner
confirmed the preparation panel showed probing and followed the openACE
nozzle substeps. The completed-step glyph rendered as an empty rectangle.
The local fix uses the screen’s supported marker and adds current and
target temperatures to openACE nozzle heating in preparation and the Home
caption. The native lifecycle recheck passed. The completed bundled run passed preparation with mesh enabled and
disabled. During a swap, Stop reached Standby 24 seconds after confirmation
and the panel showed the cancelled result. Corrective Unload completed
from Head 2. The local review now uses the published slot label in a
single prompt.

The owner observed the disconnect test on the same pairing. Resume was
unavailable while ACE A was disconnected, then became available on
reconnection. One press resumed the swap, reheated, pulled back, and loaded
teal without a temperature refusal. A feed-forward before pullback remains
open on the producer side. The owner requested an actionable Pause during
filament recovery while retaining the resuming state text. WM+ now has a local operation-bound Pause control for filament recovery.
It checks the displayed operation again at dispatch and consumes stale or
duplicate taps. The producer’s stopped result and paused state control
when Resume returns. Hardware qualification remains. The producer also needs to clear the old disconnect message
after Resume is accepted.

A separate local mapping change uses the `6b6332b` refusal code
`stale_revision`, which openACE guarantees has no writes or queueing. WM+
can retry once only when a current compact status snapshot matches the
reviewed unit’s complete physical assignments, registered device and
printer session. The same
comparison permits initial dispatch when the revision advanced before the
request reached openACE. Busy and unknown outcomes do not trigger a retry.
The adapter and service suites passed 38 tests. The exact retry candidate
passed 40 targeted tests and 91 package checks. Screen SHA256
`e6a3d531e354cf4d88109ce0501888f3bd2e1c826a62de61285a62d992ce9e70`
(build ID `6cca0e41e1bff4d1`) and its matching Klipper helpers are staged.
A read-only check against the live producer matched both registered units’
physical assignments. The retry-only candidate was superseded by the
combined screen below.

WM+ screen `52693751a0eacc2efbab3e27b8c1cae993c9f46b0172891f150c5d21e8b8c2a7`
(build `10aa8d184fbe9349`) was installed with its matching helpers. The
installer verified the artifact, Klipper Ready, and GUI and status
synchronization for PID 398931. The candidate includes operation-bound
Pause during filament recovery, current and target heating temperatures,
the supported completed-step marker, the shorter Unload review, and the
slot-save retry. Native lifecycle, three exact component tests and 91
package checks passed. The openACE agent took the printer for the next
producer update and live walkthrough.

With openACE `e44a374`, the walkthrough verified the print preparation heating
readout, the empty-head substeps, and a scoped stop of a normal change
followed by Resume. The subsequent Pause tap during the filament redo fell
through to the vendor path and displayed a busy dialog. The WM+ correction
routes the Home Pause/Resume click before that vendor branch. The factory
client identifies the clicked action as `EVENT_PAUSE_OR_RESUME` (event data
11). Any scoped-abort delivery issue now appears in the Home status line.
The preparation panel also uses the main step list’s colors and regular
weight for the substeps and detail heading. On the same walkthrough,
Stop during a live swap reached cancelled standby in 17 seconds, with
no error line or stale unload warning. The corrective Unload still
displayed its long prompt because the projected review plan omits
ownership. WM+ now uses the screen owner and the selected non-external
source to build the one-line prompt. The three changes are packaged in
screen `0327f6ef9f6f519f9a9c74be94ad6076e395a16738433f6539632d6351a4bb9f`
(build `bb52311ca4f45ffa`). The integration worktree native lifecycle test
and all 91 package checks passed. The installer verified its running
artifact, Klipper Ready, and GUI/status synchronization for PID 408114.
The openACE agent verified all three changes with backend `e44a374`.
Pause during the redo stopped the operation and returned to Resume without
a busy dialog. Corrective Unload showed “Unload A1 from Head 2?” and ran to
completion. The preparation list used the intended weight, colors and
spacing. Stop from an already paused print still used the stock ending.
The local correction lets a fresh, identified paused or printing job use
the same WM+ cancellation panel.

The agent found a separate producer defect where retrying a stopped
change to T2 could select T1. The printer was released to standby and the
next WM+ install is on hold until the openACE agent clears the reviewed
producer fixes for paired testing. In the first interruption-soak case,
`03db069` with screen `0327f6ef` stopped a change to T2 during tip shaping.
Resume explicitly reselected T2, loaded A2 Teal and continued the print.
The subsequent screen Stop reached standby in about 12 seconds.

The sealed screen also passed an offline projection replay using openACE
`559fb4d` producer fixtures for idle, running, paused, disconnected and
interrupted unload. The replay checked inventory and source matching for
S2-06, the printer preparation projection for S2-07, and the disconnected
Resume predicate for S2-03. Live captures remain the acceptance evidence.

### Atomic adoption

The candidate’s name and slot assignments are edited before the user presses
Adopt. The request binds to the discovered USB serial or path, the editor
observation, and the producer’s configuration revision. openACE commits
registration, naming, and assignments together. WM+ returns to the Filament
list and scrolls to the unit after the durable receipt and live inventory agree.
Cancellation from the draft sends no command. The host lifecycle tests cover
these transitions. Staged screen
`80c0dcb7151a14c5f15d15c6592db564c8494e2e367cae291f1471ffa2b4fd3f`
(build `8199b68bd4d180ee`) and its helpers passed 117 package and helper checks.
Screen `34b6d9ca305000521cc87049f2c812988790b185a28209877ae6845f92c34a27`
(build `2ad82d9f418580a1`) supersedes it and also includes the paused Stop
routing. All 119 exact staging, helper and command-path checks passed.
Screen `a19fbfaa2f5ca02864751b0e56a252fa7cf7a928ab0bbf10cbae0185c6b055f0`
(build `2b90f5916228d9ea`) also removes duplicate preparation substep
captions while retaining supplemental temperature, retry and motion details.
The native lifecycle and 119 exact staging checks passed.
The reviewed producer `7bc37fc` added detail for registrations whose
devices could not open. WM+ persists that reason in its receipt and displays it
beside the disconnected unit without asking for acknowledgment. Screen
`6be39d48f23d71d6d0dd4bcba8cf6415c5cc57de44ba53b30f08ac49bf2fdd45`
(build `3eabbbb7b2002d22`) passed 117 package/helper and 27 worktree
helper/native tests. It is installed as PID 449173 with its matching helpers.
The installer verified application and GUI/status synchronization. Live status
reports healthy, with atomic adoption available and the printer in Ready/Standby.
On the installed build, the walkthrough removed ACE B and returned to
Filament with no success dialog. Home indicated an unclaimed unit. Adopt
opened one editor with B1–B4 unassigned, and Cancel left ACE B unclaimed.
The owner’s on-screen commit is still pending. The follow-up reuses the
registered-unit editor's title button and dropdown styling, and adds both
bulk assignment controls. It passed the native test, factory-font fit check
and 117 package/helper checks as staged screen
`80eefdcd5375eb3e7c39c699672c7d00c91f55979572acaa8a6cde6d0a6bbf0a`.
It is installed as PID 458004. The installer verified Klipper Ready, the
exact running artifact and GUI/status synchronization. The printer is released
for the first on-screen adoption and scroll-position check. On
`7bc37fc` plus the installed screen, Adopt sent one command and advanced the
configuration revision from 0 to 1. ACE B connected with all slots assigned
to Head 4, and the UI returned to Filament without a success dialog.
Auto-distribute populated Head 1 through Head 4. The bulk head-picker button
did not open on hardware, and the return scroll clipped the unit header.
The local follow-up uses an inline head selector for all slots and allows
room for the header below the head tabs. The native lifecycle passed.
Both visual fixes need a paired hardware check.

| Tracker item | Evidence | Remaining verification |
| --- | --- | --- |
| UX-05 short-action results | Native replay checks silent ACE Load/Unload and ordinary Take/Dock, retains the hand-fed removal prompt and preserves recovery summaries. The live walkthrough observed Remove and Adopt return straight to Filament. | Walk the remaining short actions on the installed screen and verify hand-fed prompts during Pause. |
| WM-08 cancel and manual controls | After screen Stop during a filament change on `94a0262c9c2c`, the cancelled result appeared and the printer returned to standby in 21 seconds. | Live hand-fed Load/Unload and the rest of the manual-control matrix. |
| WM-13 wake on door open | Direct subscription-to-wake publication is installed on `8f2972866042`. The hook is loaded and closed switch states are visible. | The owner and live log confirmed success on `8f2972866042`. Recheck on `46910db57c1f` after the paired restart. |
| WM-14 material-based drying | The live ACE A page displayed the recommended temperature, limiting spool, eight-hour default and humidity. Native replay verifies profile dispatch and countdown. | ACE B view, dryer Start and Stop, and automatic target adjustment while feeding. |
| WM-15 compact nozzle and disconnected units | Screen `8f2972866042` passed native lifecycle, ARM staging and package checks. | Installed as PID 479903. Verify both behaviors on the touchscreen. |

### Completed preload staging cleanup

After paired qualification installs, the printer had 92 retained preload
stages. Integrity-checked applied journals bound to this printer identified
70 old stages eligible for deletion. Their removal increased available
space from 490 MB to 1.30 GB. The two latest stages, all incomplete or
unclassified stages, configuration and factory backups, and the
independently staged screen-only directories were retained.

The local installer now prunes a verified preload scratch stage after
the entire installation journal is durably applied. This change passed
the installer, publication and journal tests and was handed to the
general WM+ R5 agent. Existing committed packages still use their
original installer behavior until rebuilt.

### Upgrade checks observed in the paired install

| Check | What it protects | What happened on this printer |
| --- | --- | --- |
| openACE compatibility marker | Selects the known printer and status contract before changing shared configuration. The loaded and configured filament owner checks also keep unsupported combinations out. | The installer expected the earlier declaration. It now recognizes both `openace-status-v1` and the earlier `wmplus-status-v1` marker without requiring the discontinued service objects. The qualification flags still control deployment of unreleased builds. |
| Klipper helper ownership inventory | Records which component owns each helper and which previous bytes to restore. Unknown paths must never enter a remove or restore plan. | The prior installation owned a helper that this package had retired. The installer now recognizes that exact filename and retains its ownership record without overwriting or deleting it. |
| Screen and executable macro agreement | Prevents a screen from invoking a Klipper macro with different machine behavior. | The earlier installation had the same recovery commands with different blank lines after comments were parsed. The comparison now ignores blank lines for that fixed macro and still checks the executable lines and their order. |
| Preload binary ownership | Prevents replacing an unrecognized local binary and preserves the original rollback target. | The installed binary was a prior source-bound WM+ review artifact. Its SHA256 matched the retained artifact. The inventory was backed up and its single entry reconciled before retrying. |
| Publication and rollback journal | Distinguishes a staged file, a published resource, and a service restored after failure. | The preload check refused before publication, but the recovery path tried to restore from a journal that had never been created. It could not confirm rollback of earlier components. Ready and Standby were verified before retrying. |

The local installer now validates the helper inventory in preflight and again
before publication. A preload refusal confirmed by the publishing process
before it created the journal leaves earlier components eligible for rollback.
An interrupted publication still requires journal evidence to restore files
and service in order. Offline tests cover both cases.

The local installer checks the planned effective macro configuration and
ownership of the selected sealed screen binary during preflight. It rechecks
installed macros and all preload destinations before activating the screen.
The paired printer still needs rollback qualification with the sealed screen
bundle.

The previous pairing, openACE `e334f07` with WM+ screen `748032012057`,
completed a Green/Teal print with shared-head swaps.
Supervised checks confirmed paused ACE-fed jog, Resume without rehoming,
and Stop during an unload. The nozzle keypad refused to heat while paused,
so the jog test used a direct heater command. The printer stopped but the
cancellation panel kept waiting. R5 has source fixes for both defects, shows
when Pause is waiting for a filament swap to settle, clears retired openACE
warnings from the status bar, and suppresses manual Load advice on ACE-fed heads.
The installed screen also let a cancelled Maintenance mesh continue probing
and showed bed mesh as the current step during the startup filament swap.
R5 enables the bound calibration stop at probe boundaries under openACE and
shows the initial swap and nozzle heating under Prepare nozzle.
In the installed pair, unplugging ACE during a print paused the job and
reconnection updated the open attention dialog. The R5 dialog adds Resume
when the producer allows it. The Home state line follows the live swap,
queued Pause and accepted Resume without adding a status request.
The review build distinguishes loading the saved bed mesh from probing a new
mesh. Startup can accept a bed within 2 °C above target during cooldown. Stop
records the intent before waiting for the G-code mutex, aborts an active
openACE filament operation, and lets heater waits and mesh probes exit at
their checkpoints before the standard cancellation cleanup. These changes
still need a paired printer check. The paused external Unload test exposed
a screen guard that refused service after an earlier Maintenance cancel.
The native review now uses current calibration activity and the live plan.
The WM+ Resume move uses the configured recovery velocity.

The offline R5 candidate before the four review fixes had ARM SHA256
`f646773714f540749dec1b88e6f2e1f41817d4ace92a4964ed8f8fdd3f5f7ea4`.
The local package passed the source binding check and 43 offline delivery and
subscription checks, with five skipped. The installed successor also covers
corrective Unload for filament in transit, retired warning prefixes,
Stop during WM+ Resume heat waits, and explicit retry of calibration Cancel
after an unconfirmed delivery.

| Workflow | Evidence and remaining verification |
| --- | --- |
| Discover, adopt, and assign | The UI reads discovered units and uses the reviewed openACE editor and mapping commands. Verify adoption of the spare unit, assignment readback, and restart persistence from the touchscreen. |
| Load, unload, and swap | openACE runs unit-fed operations. WM+ runs the physical procedure for external spools and reports the sensor result to openACE. Verify paused external Load and Unload and Stop during a shared-head change on the printer. |
| Print and display progress | The installed shared-head print demonstrated startup, swaps, and completion. R5 restores the ordered progress view, loaded filament colors, and the completion summary. Check the R5 screen, including thumbnail and opening progress mid-startup. |
| Resume and Continue | Host tests cover current head and filament sensors, a corrected tool mapping, startup replay before and after purge, and preserving the last completed power-loss checkpoint. Physical fault/retry and power-loss verification remain open. |
| Remove a unit | The confirmation lists assigned slots and heads. WM+ sends `OPENACE_UNIT_REMOVE UNMAP=1` and uses live unit status to confirm. Verify with the spare unit. |
| Standalone and idle updates | R5 uses the change-driven subscription path. The screen hides openACE controls when it is absent. Verify standalone firmware behavior and repeat the idle CPU and network measurement on the finished pair. |

The R5 review worktree is based on `7047d45`. The feed vocabulary change
requires an openACE build that advertises `feed_unit`. Startup recovery
also requires the producer's `OPENACE_REPLAY=1` integration. Resume status
uses `job_resuming` from openACE `4a558e6` or a later paired build.
The ARM snapshot including the Home caption change passed source-bound packaging
checks (`69cfdd24c17dce2f4bcc424dbaaab00f957194b8292a7274dd2eaed3547ac155`).
The caption also passes the native lifecycle test. Paired installation and
touchscreen verification are pending.
The review snapshot excludes the ongoing single-checkpoint redesign.
Offline installer, pairing and preload tests for that snapshot reported
336 passed and 13 skipped. The openACE producer check at `4a558e6` reported
33 passed across the status contract and Resume admission.
The separate comparison build with the R5 native UI audit at `14530d7`
passed the native lifecycle, preview, projection and controller tests.
Its ARM artifact passed source-bound packaging
(`1d2530fff2ccf6c51d6f45e816d5aa6bc86d5ec8a24b1f3a4d446399f4826afa`).
It has no printer qualification yet.

The sections below describe earlier qualification snapshots and contracts.

## Earlier MVP acceptance checklist

| User workflow | Current software state | Remaining acceptance |
| --- | --- | --- |
| Adopt ACE | Discovery and observation-bound adoption are wired; the current unit is registered through public commands after corrected WM+ activation. | Verify the complete native-screen flow and restart persistence. |
| Assign slots to heads | Reviewed atomic mapping is wired; unrelated slicer tool IDs are preserved. | Save the actual tube layout, verify readback and restart persistence, and check the tool numbers used by the slicer. |
| Configure and move filament | Corrected activation verifies native status synchronization and WM+ provider readiness. Initial Load stopped during Y homing; the next attempt exposed coordinator selection bypassing WM+'s physical head provider. | Correct outbound selection, resolve repeated homing skips and high idle CPU, then demonstrate Load/Unload and shared-head swaps. Current operator layout: Slots 1/2/4 → Head 2, Slot 3 → Head 4; Slot 4 is empty. Native touch acceptance remains. |
| Print | Exact-file/map admission passes offline pairing. The physical HeadChangeProvider v1 supports idle/qualified paused execution and explicitly refuses an active print stream. | Add an explicit coordinated running-print selection contract and paired coverage, then complete a physical print including shared-head changes. Do not infer printing permission from idle capability or use a raw macro fallback. |

Current hardware testing is held for repeated homing skips and idle CPU diagnosis.
WM+ snapshot reuse is installed after a controlled idle comparison: mean Klipper
CPU fell from 84.81% to 56.11% with the same native screen and producer source.
Client CPU stayed about 29%; no homing/filament motion or skip resolution is claimed.
See [current activation and investigation](openace-refactor-port.md) for the
installed candidate, rollback records and measured evidence. Earlier sections
below retain historical qualification evidence and route descriptions.
These acceptance requirements do not authorize fault resets or further movement.
Recovery/exception expansion follows the basic successful workflow. Missing
advanced UI fields and release packaging remain in W01–W15 below.

The last installed integration candidate was the producer's published
`first-swap-bootstrap-20261114/source-discovery`, with its combined installation
packet and candidate-pinned public pairing factories. The producer reports
6,942 passing tests against unchanged inputs, plus three supplemental flow tests.
Its first-swap implementation replaces the earlier missing withdrawal procedure;
first-use retained Unload, repeated swaps and a complete print still require
hardware acceptance. Software receipts are not evidence of physical clearance.

The selected offline successor is `first-swap-bootstrap-20261114/source-public-refusal`.
It includes startup corroboration, idle-failure cooldown and explicit-source
refusal echo. The [actual WM boundary suite](review-artifacts/openace-startup-admission-20261114/README.md)
passes 28 cases against that frozen candidate, including 16 startup cases across
both module orders and both implicit/explicit source requests. The producer's
full qualification and combined hardware acceptance remain pending. This
successor has not been installed.

WM integration is based on main `32c7dd2`, preserving its maintenance, calibration
and status-polling changes. The first installed ARM candidate had build ID
`711e29aaa45d4979`. The current offline UI candidate is `2cc9d95552761f33`,
adding [slot loading-temperature editing](review-artifacts/openace-slot-temperature-20261114/README.md)
and retaining [head-specific repair notices](review-artifacts/openace-repair-notices-20261114/README.md);
it has not been deployed. Actual WM/openACE registration, print-submission boundaries,
and disposable configuration publication/rollback have been exercised against
this producer candidate. The earlier installed WM/discovery pair passed startup/interface checks,
but was rolled back at the user's request for upstream debugging.
At rollback verification, the original reviewed WM screen and helpers were
restored, Klipper was Ready, openACE was absent from runtime, and the heater target
was zero. The printer has not been queried during subsequent offline work. The docking fault
and diagnostic records were preserved. Integration source remains in the worktree.
See [current integration evidence](review-artifacts/openace-main-integration-20261114/README.md).

The first monitored WM unload reached homing/heating but stopped during head
selection: physical Head 3 did not assert its dock sensor at its saved position.
WM stopped before unlocking and before filament withdrawal. The request remains
unknown; cancellation was requested and the heater turned off. Physical head
inspection is required before retrying. Separately, physical Slot 4 is disconnected
and still jammed according to the user; its old h0 repair remains intact. No
successful unload, swap, or print is claimed for this installed combination.

[Offline docking-failure checks](review-artifacts/openace-docking-failure-20261114/README.md)
reproduce the public error path using an injected native selection failure. They
confirm no unload preparation, no ACE movement and no replay. They also reproduce
the idle heater remaining at 220C on the installed predecessor. A separate
producer cooldown candidate passes the paired checks with target 0 and the
original unknown outcome retained. It is not deployed; this does not identify or
fix the physical docking cause.

Normal restart admission is implemented and paired offline; hardware acceptance
remains. The first live h1 Unload review
refused an unchanged remembered source until a manual public reconciliation.
The agreed direction is to use the existing filament-service contract: review
stays read-only, and execution freshly corroborates that same recorded source
before heating or movement. Changed routes, unreadable/absent sensors, continuity
breaks, repair holds and uncertain stops must refuse. This must not infer a source
for a present-but-unrecorded head or automatically run broad recovery. The producer
has published the separate frozen `source-startup` candidate and startup-state
controls in its public pairing factory. It reports focused and restored-state
checks passing. [Actual WM pairing](review-artifacts/openace-startup-admission-20261114/README.md)
now admits the unchanged persisted source in both module orders without a console
step. The initial changed sensor/identity cases exposed a refusal-correlation
mismatch, now corrected under the agreed synchronous pre-admission refusal rule.
The final successor passes all 16 startup cases and the combined 28-case boundary
suite; changed contexts refuse without motion, including explicit-source echo. This candidate has not been installed.

[Combined module registration now passes in both load orders](review-artifacts/openace-registration-20261114/README.md)
using the real WM and openACE loaders and ready handlers in the public offline
harness. Both status commands dispatch; native configuration-save and idle-Cancel
stand-ins receive exactly one call through the wrappers. Full target macros,
active print behavior and installation/update acceptance remain unqualified;
this result does not open the production installation gate.

[Paired print-submission checks pass in both load orders](review-artifacts/openace-print-start-20261114/README.md).
The actual WM start handler and openACE preflight accept the exact direct-head
file/map once, refuse a missing inlet, and stop submission on file or route drift
during preparation. Native preparation and SD execution are stand-ins; these
checks do not qualify ACE source switching or a complete physical print.

[Configuration publication and rollback pass in both installation orders](review-artifacts/openace-installation-publication-20261114/README.md).
The production publisher restores exact prior configuration bytes and deliberately
republishes them while preserving openACE's contribution. Test-only planning
admission remains separate from production compatibility approval; complete
service/helper/preload activation and whole-install rollback still need acceptance.

The [current WM material/helper gate](review-artifacts/openace-helpers-full-20261114/README.md)
passes 1,939 tests with 8 skipped after the startup-refusal correction. Optional
vendor/producer fixture skips are not physical or compatibility acceptance.

Each project implements its side independently against the agreed public
interfaces. Integration follows when both candidates are ready. Internal design
decisions and routine implementation progress do not require cross-project
handoffs; only a concrete blocking contract gap requires joint resolution.

The latest source also displays grouped blocked-tool reasons in the ACE overview
and carries owner operation evidence into maintenance admission. The current
review build includes these changes and the public print-cancellation consumer.
The current ARM build also includes screen-restart cancellation restoration and
management capability admission. The [matching broad material/service run](review-artifacts/openace-current-candidate-20261114/README.md)
passes 1,862 tests with 8 skipped.
[Native lifecycle and projection checks pass](review-artifacts/openace-owner-status-20261114/README.md).

The native status poll and HTTP transport now share their openACE field list.
Previously, the runtime requested `identity_persistence` and `capabilities` but
the transport rejected the expanded query before sending it. This prevented
the openACE view from refreshing through the real transport. Native lifecycle
tests now enforce the production allowlist for every generated query: the
[regression failed before the fix](review-artifacts/openace-status-query-20261114/before.log)
and [passes afterward](review-artifacts/openace-status-query-20261114/after-sandbox.log).
The separate socket test passes with localhost permission; the earlier combined
run's socket failure was a sandbox bind restriction, not a status-query failure.

The real native transport also now admits the five registered
`wmp/filament_service` routes: review, submit, refresh, cancel and continue.
Previously the client/helper implemented these routes but the production HTTP
allowlist rejected them. Large typed print, mapping and removal commands now
use the helpers' bounded hex limits rather than failing at the transport's
generic 2 KB threshold. Extrusion Refresh/Stop and toolhead Stop also use their
registered helper endpoints through the real transport. Exact endpoints, maximum accepted sizes, oversized
payloads, malformed identities and trailing commands are covered by the
[local socket test](review-artifacts/openace-filament-transport-20261114/loopback.log).
These transport checks do not substitute for owner workflow or hardware acceptance.

Dryer helper endpoints and status projection are implemented against the supplied
public API. The actual producer's Start/Stop and receipt lookup pass offline
pairing; command acknowledgement does not replace observed state. Evidence:
[12 consumer/pairing tests](review-artifacts/openace-dryer-helper-20261114/pairing.log),
[82 installation/rollback checks](review-artifacts/openace-dryer-helper-20261114/installation.log),
and [native projection](review-artifacts/openace-dryer-helper-20261114/projection.log).
The per-unit native dialog is wired through a dedicated asynchronous worker.
Keypad inputs use public limits; four-digit duration supports 1440 minutes.
Observed state controls icons independently of command acknowledgement. Stop
remains independent of Start admission, duplicate clicks do not repeat dispatch,
and device/session changes discard drafts and obsolete receipts. Native and
worker checks use simulated UI/HTTP; no dryer hardware acceptance is claimed.
The [native UI](review-artifacts/openace-dryer-ui-20261114/native.log),
[asynchronous worker](review-artifacts/openace-dryer-ui-20261114/worker.log),
[40 package checks](review-artifacts/openace-dryer-ui-20261114/package.log) and
[offline ARM build](review-artifacts/openace-dryer-ui-20261114/arm-build.log) pass.

WM+ retains all existing operations that do not require ACE hardware. openACE
owns filament assignments for all sources, including hand-fed filament. The
hand-fed screen and console requests now run WM's manual procedure: preparation,
heating, insertion, feeding, purging, wiping and withdrawal. The old
`OPENACE_LOAD_DIRECT` dispatch has been removed. A head change during preparation
uses the agreed head coordination API, with WM retaining physical execution.

Manual reviews read `openace.inventory[hN]`, retain the complete assignment in
the review context, and use WM's existing recipe and nozzle-residue policy.
Missing assignments do not fall back to local profiles or management forms.
Session, configuration, spool or route changes invalidate the reviewed work.
Hand-fed withdrawal explicitly uses `ACE_ASSIST=0`. These procedures do not
update local filament assignment or loaded-flag stores for manager-owned sources.

Physical completion is recorded separately from metadata reporting. WM now uses
the public `manual_filament.begin/finish/lookup` API around its hand-fed procedure.
The observation request is journaled before preparation; only the matching
pending observation permits the owner's temporary unknown material state during
execution. Completion reports the physical outcome without granting purge or
RESUME credit. A failed report retains the physical result and cannot replay
motion. Recovery looks up the original observation and retries only its recorded
outcome; a missing observation remains unresolved.

Offline pairing against the supplied manual metadata producer passed WM Load
and Unload, including actual owner loaded/empty publication and duplicate-dispatch
rejection. Printer motion was emulated; hardware acceptance remains outstanding.
Evidence: [paired receipts and exact WM inputs](review-artifacts/openace-manual-metadata-20261114/report.json),
[72 focused tests](review-artifacts/openace-manual-metadata-20261114/tests.log), and
[180 material regression tests](review-artifacts/openace-manual-metadata-20261114/regression.log).

Manual Load/Unload review checks the currently installed metadata API before
offering a procedure. An older openACE reports the missing capability in the
existing action error; the action becomes available when that public API is
present, without a separate WM integration switch. Deferred physical callbacks
are bound to their accepted operation and dispatch once, so a stale callback
cannot execute a newer user's request.
The current capability/callback change passes
[240 focused tests](review-artifacts/openace-manual-metadata-20261114/capability-dispatch-tests.log),
including the actual-producer manual metadata pairing.
Before the callback guard was added, the complete material/manual suite with
the capability check passed [1,448 tests with two skips](review-artifacts/openace-manual-metadata-20261114/material-capability-full-tests.log).
The 240-test run covers the subsequent callback change. Review packaging passes
[39 integrity tests](review-artifacts/openace-manual-metadata-20261114/package-tests.log).

WM-owned manual receipts are now journaled even with openACE installed. Intent
is durable before scheduling, completion is retained, and interrupted work
restores as unknown without replay. Older WM journals receive the same physical
ownership when restored, so installing openACE cannot bypass an unfinished WM
procedure. A storage failure prevents scheduling. Both native Start and helper
print admission reject pending/running/unknown filament, head and extrusion
work; completed work does not block a new print. The helper rechecks after print
preparation as well as before it. This does not replace openACE's material and
source admission.

Managed manual recovery now uses WM's existing Recover action. It admits a fresh
idle printer context, looks up an outstanding head change by its original public
request, drains motion, turns off the selected heater, and checks inlet and
attachment sensors. It neither repeats filament movement nor asserts a loaded
source. Busy or stale contexts, unsettled head results, failed cleanup, missing
sensor evidence and receipt-write failures retain the hold. A failed parser
restore is retained even after a successful drain; same-process recovery refuses
to treat it as repaired. After restart, cleanup can reconcile in the new command
context without rewriting that historical evidence. Tests cover both cases.

The recovery addition passes 43 manual-service tests, 120 focused recipe/journal/
recovery regression tests on Python 3.8, and the native backend recovery test
(`/tmp/wmp-manual-recovery-final.log`, `/tmp/wmp-manual-recovery-regression.log`,
`/tmp/wmp-manual-recovery-native.log`). The runtime manifest was refreshed only
after verifying that all native source hashes, the native build ID and ELF hash
still matched the prior ARM build. No hardware acceptance is claimed.

Ready-state restart handling now also respects physical ownership: pending or
running WM manual filament work blocks restart even with openACE installed.
An interrupted, journaled result can restart when a new parser session is needed;
restart itself does not clear the hold. Backend-owned procedures retain their
owner's restart policy. The expanded manual suite passes 49 tests on Python 3.8
(`/tmp/wmp-manual-restart-final.log`).

The 25 focused manual tests cover screen and console requests, Load and Unload,
deferred dispatch, stale assignment rejection, Stop during heating/insertion/feed,
and head coordination. The final Python 3.8 material/manual run passed 1,384 tests
and skipped two; its seven failures were older test helpers using Python 3.9's
`str.removeprefix`. Both helpers were corrected, and all ten tests in the affected
groups passed on rerun. Logs: `/tmp/wmp-manual-owned-final.log` and
`/tmp/wmp-manual-python38-rerun.log`. Head/service checks passed (81 tests), and
the native lifecycle suite passed. Tests replace physical transport; no printer
was contacted. The subsequent durability/print-admission change passes 53 focused
manual/journal checks and 80 print/journal regression checks on Python 3.8
(`/tmp/wmp-manual-durable-final.log`, `/tmp/wmp-print-admission-regression.log`).

The offline ARM candidate was rebuilt with the current helper dependencies;
its runtime manifest binds the helper dependencies as well as the native inputs.
The refreshed archive remains review-only, with activation and installation
acceptance outstanding.

This document separates three work categories: UI for openACE capabilities,
WM+ physical procedures needing ACE coordination, and openACE requests for
printer control. Each action maps the communication actually needed to existing
interfaces and identifies specific gaps. It does not require parallel APIs with
matching names or duplicate physical workflows.

The current installer admits standalone WM+ only. Joint installation/update,
remaining UI wiring, shared communication gaps and matching acceptance all need
completion. That installer restriction does not itself disable an already
running WM+ UI when compatible openACE is subsequently enabled.
The public `unload-guidance-20261114` declaration now covers all six consumed
APIs: printer services, unit management, filament services, manual filament
metadata, drying and print control. WM validates every required method, version,
host attribute and runtime-admission requirement; the earlier two-API declaration
is retained as a rejection fixture. Both disposable installation orders preserve
configuration with this successor. Actual handler registration in both orders
and combined release qualification remain outstanding; configuration preservation
and producer declaration flags alone do not establish that qualification.
[Current consumer and installation evidence](review-artifacts/openace-compatibility-current-20261114/README.md).

The [contract and delivery plan](openace-contract-plan.md) expands these gaps
into required exchanges, project deliverables, implementation sequence and an
acceptance matrix.

### Remaining integration boundaries

- **Print cancellation (C10):** WM consumes the public
  `print_control.status/cancel/lookup` contract. The native confirmation bypasses
  stock `quick_stop`/`reset_plr_files`; the reactor endpoint records the selected
  opaque context before invoking the owner, without the G-code mutex or a
  physical fallback. Lost replies and duplicate delivery observe the original
  receipt. Pending, dispatching, complete, held, failed, superseded, and no-op
  states remain distinct in the result panel. Actual-host/PTY consumer pairing
  passes; [consumer test evidence](review-artifacts/openace-print-cancel-20261114/README.md)
  covers native routing and existing cancellation regressions. Recovery from
  held/unknown outcomes and backend restart reconciliation,
  combined candidate validation, and hardware cancellation acceptance remain.
  Screen-only restart now restores retained owner cancellation receipts and
  opens unresolved results once without delivery. The helper and owner must
  still be running; this does not restore records across their restart.
  [Worker and native lifecycle evidence](review-artifacts/openace-cancel-screen-restore-20261114/README.md).
- **Drying (C13):** the public `dryers.start/stop/lookup/status` contract and
  offline factory are supplied. WM has wired the per-unit dialog, inputs,
  receipt handling and confirmed-state icons; combined hardware qualification remains. See the drying contract note.
- **Joint installation (C12):** the producer has published the consumed interfaces,
  and WM validates the successor declaration. Both configuration installation
  orders pass with the successor. Actual command registration in both orders
  still needs qualification before opening the production installer gate.
- **Acceptance:** the independent implementations and offline pairings must be
  tested as matching release candidates, then exercise adopt, assign, configure,
  Load/Unload/swap and print on the target. No offline fixture constitutes a
  successful printer deployment or print.

## Product behavior: included support, automatic activation

WM+ always ships the code needed to support openACE. There is one WM+ build;
users do not install a different WM+ variant or enable a separate WM+ integration
switch after installing openACE. Installing openACE activates the integration
through runtime detection, following any normal installation/restart steps.

| System state | Required WM+ experience |
|---|---|
| openACE is not installed/configured | Present standalone capabilities and hide openACE-specific screens, entries and controls. |
| openACE is installed and available, no ACE unit connected | Activate openACE support and reveal its setup/management UI, including an empty state that supports connecting and discovering a unit. Zero adopted units must not hide the adoption entry point. |
| openACE is available and an ACE unit is plugged in | Discover the connected unit and present it for user adoption and configuration, then slot setup and head mapping. Detect connection changes without requiring a WM+ reinstall or manual integration switch. Discovery does not automatically adopt the unit or assign routes. |
| A configured openACE backend is starting, unavailable or incompatible | Keep the integration context visible with its actual status; restrict only actions that need unavailable capabilities or trustworthy state. Do not mistake a failed query for absence and silently switch to standalone filament control. |

Presence selects which UI features are relevant; advertised capabilities and
current state determine which actions can execute. These are separate decisions.
Basic printer controls remain available subject to their normal preconditions
and actual resource conflicts. Disconnecting an ACE unit does not remove the
openACE integration or erase its saved configuration.

Acceptance must cover standalone startup, installation of openACE onto an
existing WM+ installation, openACE with zero units, plugging in an unadopted
unit, adoption/configuration, unplug/reconnect, and backend restart/unavailability.
The shared detection contract must distinguish genuine absence from a configured
but unavailable backend, and expose discovery changes through supported status,
events or polling. The exact mechanism remains to be agreed in C01/C02/C12.

## Implementation status

The integration worktree is based on main `baa57fe`. Its upstream change updates
the released touchscreen package and adds a package/source-binding CI check;
the integration candidate's 113 compiled source inputs remain unchanged. The
released package is not the integration candidate. Final delivery still requires
packaging the accepted integration build and matching installer sources before
the new committed-package CI check can establish release consistency.

The integration passed a pinned offline ARM build at the packaging checkpoint.
That local development candidate has build ID `136781ba61ae13d3` and artifact
SHA256 `a146785d086cbdbb80598f603df5ec114743de8eead8a5106f131f8820fc5c4f`.
Its manifest includes the new native filament client and all eight added helper
modules among 27 runtime dependencies. Review packaging includes shared C++
test headers and passes 40 integrity tests. The hash-checked archive is
`/tmp/wmp-openace-native-review.tar.gz`; it is not an installable release bundle
and has not been deployed. This checkpoint includes manual metadata reporting, callback binding and the
shared native status query, filament/control HTTP routes and bounded large
configuration requests, the complete dryer UI/helper binding, cancellation
restoration after screen restart, management capability admission and WM-owned
physical nozzle editing with openACE installed. Later native-input
changes require another build.

WM's actual adapter and durable caller pass offline pairing against the frozen
openACE ACE facade: Load slot 0, swap to slot 3 on the same head, then Unload.
Public source choices, completion/cleanup facts, lookup/status, duplicate request
handling and restored completed receipts are checked. The pairing now exercises
WM's real command admission, submit webhook, durable intent and command-mutex
dispatch. Active WM manual work is refused before owner execution. The producer
uses an emulated ACE serial connection and simulated printer callbacks; the WM
printer context is simulated, and physical printing is not exercised. Results and input
hashes are retained under [paired filament evidence](review-artifacts/openace-filament-20261114/report.json).
The supplied frozen candidate's terminal full gate reports 6,806 passed and 15
failed, with no changed inputs and `accepted=false`; its
[public gate receipt summary](review-artifacts/openace-filament-20261114/producer-full-gate.json)
is retained separately from the passing pairing. This candidate does not qualify
joint installation. A later producer candidate needs its own acceptance evidence;
hardware acceptance remains separate.

The integration worktree is based on `origin/main` at `01a66d8`, including stock
filament-settings adoption and editor navigation fixes. Integration changes remain
uncommitted in the separate worktree. Both upstream and integration test additions
were retained when resolving the two overlapping test-file edits.

The shared manual Extrude/Retract entry point now separates physical printer
movement, optional openACE coordination, and request persistence. Standalone
movement supports both directions. The WM+ consumer now uses the public signed
bounded-E service for ACE-assisted Retract, with observational, head-scoped
availability checks. Focused tests, native host checks and ten paired movement
tests pass on a corrected local backend candidate. Target qualification remains.
The prior expanded producer gate completed with recovery failures. The openACE
owner reports reviewed recovery, Resume-E and removal corrections integrated
into its candidate; combined regression and a frozen full gate remain required.
Composed Load/Unload is still a joint release requirement, not a separate
per-button API requirement. Existing legacy
Load/Unload wiring is not acceptance of the new shared service contract.

Focused provider/consumer tests cover physical movement, native failures,
correlated pre-dispatch refusals, optional-provider registration failure,
duplicate requests, storage failures, restart uncertainty, and retention without
replay. UI readback tracks matching running and terminal results. Native
movement Stop uses a separate HTTP connection while command delivery
runs independently of status polling. A settled interrupted result clears the
busy operation without replay. Refresh result now performs a public lookup of
an uncertain coordinated request, including a request retained across restart.
It never resubmits movement, and waits for persisted status readback before
retiring the UI operation. A restarted native screen also reconnects to a live
helper request and restores Stop without submitting another move. Unknown physical outcomes without a recoverable
backend result still need the cleanup/recovery flow.

The full material regression suite passed (1,351 passed, two skipped). Manual
steps and trusted Load/Unload recipes now share physical state-save, drain and
restore handling while keeping their distinct override/coordinate policies.
Focused provider/consumer tests and the real vendor G-code recipe tests pass
after that refactor. This prepares the physical implementation; it does not
claim coordinated Load/Unload acceptance. No deployment or joint release
acceptance is claimed.

Unit replacement now uses the existing public observation-bound acceptance
command. Its native review shows accepted and observed device identities;
completion requires the reviewed identity, retired context and successful
identity persistence. This confirms identity acceptance only: loaded/recovery
and readiness evidence remain independent. A changed observation or lost reply
never causes automatic resubmission.

Confirmed transition to standalone now retires cached ACE dialogs, unit cards,
discovery controls and setup banners. Pending configuration receipts remain
retained but do not block standalone editing; stale status does not count as
removal. Helper imports were also checked with no openACE module installed.

The [native UI style review](openace-ui-style-review.md) records presentation
changes and outstanding visual acceptance independently of API readiness.

## Scope and evidence

Reviewed 13 November 2026 against WM+ `019191b` / `fw-1.1.13-r4`, in
`feature/openace-integration`, created from freshly fetched `origin/main`.
The sibling openACE checkout is at `e79684508d4df5cba9ce72ff905d8f8b40ff85d4`
**with substantial uncommitted changes**. Findings concern inspected working
source, not a published openACE version or a claim about installed software.
The openACE agent reports its newer WM+ RESUME/M24/wipe target-adapter update
deployed with 6,378 backend tests passing. The local deployment manifest and
startup receipt are identified under Coordination below. Select and verify the
exact final target manifest before a joint release claim.

This audit uses production runtime, helper and owner code. Browser fixtures,
disabled controls and command serializers alone do not establish end-to-end
wiring. Disabled controls describe current implementation, not a requirement to
keep them disabled under openACE. No printer commands, deployment, heating or
motion were performed for this audit. Older reviews remain historical evidence; this document supersedes
their current-work inventory, especially claims that external Load and all
material editing are still stubs.

Status terms used below:

- **Wired:** production dispatch and result/readback paths exist. Still needs
  acceptance against the chosen openACE candidate.
- **Partial:** some real behavior exists, with a specific missing path or contract.
- **Preview/disabled:** the visible control does not perform the requested action.
- **Absent:** no matching supported public owner operation was found.

## Integration model: three directions of work

Basic printer operations remain owned by printer software/WM+. openACE supplies
ACE feeder movement, assistance, source/routing coordination, material tracking
and ACE recovery. The GUI may present both. Responsibility follows the action,
not the fact that an `openace` object is present.

**Release requirement: user Take and Dock remain available with openACE
installed.** Idle capability projection, command dispatch and recorded-result
refresh now support openACE through its public head service. Apply normal printer
preconditions and coordinate only actual conflicting operations or held resources. With
openACE installed, the agreed public head-service request coordinates affected
assistance and resources before invoking WM+'s physical provider. A manual head
needs no invented filament identity or ACE source. Taking or docking a head does
not itself load or unload filament.

The standalone command now uses the extracted `PrinterHeadMotion` procedure.
Focused host checks cover fresh attachment, refusal before motion, empty Dock,
partial failures, barriers, independent parser restoration and durable command
results (79 checks passed). The physical provider adapter and scoped coupling
guards are implemented; public head types remain under joint qualification.
Translation tests use local contract DTOs when producer types are unavailable
and are not paired evidence. Separate paired checks use the actual WM+ provider,
adapter and staged openACE API with simulated mechanics. Current user-command
checks cover same-head Take activation, queued Stop with no physical dispatch,
and Stop during physical execution with settled interruption rather than success.
Earlier provider checks also cover Dock, empty Dock, retained native failures and
stopping affected ACE assistance before docking. Same-head Take must reach the
provider for activation/calibration; attachment alone cannot justify a bypass.
Shared artifacts are in
`/home/anselor/openace-review-artifacts/paired-head-service-20261113/`;
both candidates are still changing.

The idle command and native Take/Dock controls are connected. WM+ persists the
original service session and refreshes unknown results through lookup only,
including after restart; losing coordination never falls back to standalone
motion. Stop uses the independent control transport and the same public cancel
API. A failed cancellation delivery can be retried; acceptance remains pending
until the operation settles. Reconnecting the screen restores the running receipt
and Stop without submitting another head change. Host command, native lifecycle,
projection and transport checks pass. WM+ now implements paused Take/Dock with
preservation checks for the open print file, offset, native pause return states,
and Resume recipe. It refuses motion when the paused XYZ frame is unavailable
and stops further dispatch if paused intent changes. The request also retains the original paused context while queued or waiting for
coordination; a replacement file or changed return intent cannot inherit it.
The focused Python gate passes 250 tests, and the native lifecycle test passes
with paused Take/Dock capability checks. A shared-emulator test using the actual
WM+ physical provider and openACE API passes Take/Dock followed by normal Resume:
file identity/offset and saved pause states survive, the original job head returns,
and the next XY line executes. Mount/dock mechanics remain simulated. This test
is `paired-head-service-20261113/test_actual_paused_resume.py` with a passing
`actual-paused-resume.log`; resumed E/return-frame behavior, remaining interruptions, frozen gates and
hardware acceptance are still required. Two additional paired user-command tests
(`test_paused_command.py`, `paused-command-results.log`) confirm that replacing
the paused file while queued or during coordination sends no physical or ACE
work and preserves the replacement file. The original shared emulator did not
model E movement; its XY success is not evidence of resumed E correctness.
A subsequent faithful vendor-parser test with actual extruder-activation events
fails both M82 and M83 cases: logical E100 becomes E0 after Take/Dock/Resume,
although file/head/XYZ survive. The original failure remains in
`actual-paused-native-frame.log`. A target-side correction in an isolated openACE
candidate passes both modes (`actual-paused-native-frame-fixed.log`: 2 tests):
original E100 and 90% flow survive, and the next E102/M82 or E2/M83 command moves
exactly 1.8 mm of modeled physical E. XYZ base/homing offsets and the original
file/head are also checked. The corrected target still needs ordinary Resume
regressions, integration into the selected candidate and frozen qualification;
the uncorrected path must not ship.
Coordinated Take/Dock is not yet release-ready.

The three categories below are separate call directions. One end-to-end action
can use all three: a slot Load starts as a UI request (category 1), openACE asks
the printer to mount/heat/position a head (category 3), and a reused WM+ physical
recipe may request ACE assistance at the relevant phase (category 2).

API names do not need to match. Match physical head/source, meaning, units,
preconditions, completion evidence and interruption behavior instead. A Python
adapter method can satisfy a contract; a new G-code command is not inherently
required. Existing internal code is evidence of reusable capability, but its
consumer-facing admission/result semantics still need to be explicit.

Names must also communicate those meanings clearly. A collision or misleading
name is a reason to consider renaming, not merely document the discrepancy.
For the current `park` collision, use these proposed semantic names:

| Action | Clear name | Current interface / migration scope |
|---|---|---|
| Move the mounted head to the purge position, keeping it mounted | `move_to_purge_position` | Proposed replacement for openACE `Printer.park`, its action/role/config naming and `_OPENACE_ZRU_PARK` helper. Rename consistently or provide an explicit compatibility bridge. |
| Return a mounted head to its physical dock | `dock_head` / **Dock** | WM+ UI already says Dock; its underlying `PARK_CURRENT_TOOL` macro is a separate naming/compatibility decision. |
| Mount a selected physical head | `select_head` or `take_head` / **Take** | Existing physical `Printer.select_head` is distinct from virtual filament/tool selection; assess whether its name remains clear in context. |

These are naming proposals, not claims that source interfaces were already
renamed. The action tables below retain current identifiers for traceability.
A rename must inventory implementations, callers, configured macro roles,
capability/qualification keys, event/action names, tests, documents and installed
configuration compatibility. It must preserve behavior and result semantics.
Retain compatibility reads for installed `park_macro` / `_OPENACE_ZRU_PARK`
names while renaming the semantic interface, core callers and operator wording
together. Audit fingerprints and persisted geometry identifiers so a naming-only
change does not invalidate qualified paths or require installed macro edits.

References W01–W15 identify implementation backlog items, and C01–C13 identify
contract topics. U/F/P IDs below identify specific actions in each direction.

### 1. WM+ UI for openACE capabilities

Direction: **WM+ UI → management/helper adapter → openACE**, then supported
status/results back to the UI. These rows concern exposing/managing an openACE
capability, not implementing a second version of that capability in WM+.

| Action | Communication needed | Existing interface and WM+ coverage | Specific remaining work |
|---|---|---|---|
| U01 Observe units, slots, connectivity and filament | Read stable unit/source IDs, connection/session, sensor versus recorded/verified loaded evidence, routes, operation/repair state and freshness. | `management`, `units`, `devices`, `inventory`, `loaded`, `default_tool_map` exist; overview is wired, including grouped blocked-tool reasons. Current owner operation is normalized for maintenance admission. The unified query now consumes `filament_repair` head/reason for informational head-specific notices; missing reasons use neutral unfinished-operation wording. Owner `alerts`, `recovery`, `unit_repair`, `remaining_strands` are not yet consumed. | WM+: finish the remaining status projections and qualify the new repair notices visually on hardware. Notices do not replace per-action review or disable unrelated controls. W02, C01. |
| U02 Discover and adopt | Scan; select observed USB device; submit logical ID plus observation context; read registration and activation separately. | `OPENACE_UNIT_SCAN`, `OPENACE_UNIT_ADD ... EXPECT_CONTEXT=...`; native adoption dispatch and readback exist. | WM+: qualify discovery, persistence/activation failure and reconnect. openACE/shared: explicit correlated result if readback cannot resolve a lost reply. W03, C02. |
| U03 Rename or accept replacement | Rename stable logical ID; replacement acceptance must bind the displayed observed device and accepted identity. | `OPENACE_RENAME_UNIT`, `OPENACE_UNIT_ACCEPT ... EXPECT_CONTEXT=...`; rename and native replacement review/dispatch/readback wired. | WM+: qualify replacement on the joint candidate and native target. No new replacement command needed. W03, C02. |
| U04 Configure slot-to-head routes | Submit edited routes with expected revision, preserve unrelated tools/aliases; read committed map. Multi-slot Save must have defined atomicity. | Native Save uses the durable helper and public atomic port, with whole-table result readback. The editor lists every added/changed/removed tool ID; dispatch must exactly match that review. Refresh result is observational. Four paired tests and native lifecycle/Save, transport, projection and planner checks pass. Rename is a separate save. | Complete native target acceptance and preserve paired checks in the frozen release gate. W04, C03. |
| U05 Remove unit and affected routes | Preview affected registration/routes; commit against that revision; receive actual resulting map. | Native Remove uses the optional reviewed `unit_management` port through the durable WM+ helper. Confirmation lists exact affected IDs, retains the device-context token and refuses stale review. It stays unavailable on older producers. | Atomic unit-plus-reviewed-routes removal is implemented in the isolated producer and paired with WM+. Unrelated tool IDs are preserved. Frozen candidate, installation and hardware acceptance remain. W05, C04. |
| U06 Edit slot/direct filament metadata | Address source/head explicitly; submit brand, material, colour and any explicit profile temperatures; read validated saved identity. | `OPENACE_SET_FILAMENT`; native brand/material/colour editing is wired, with built-in service-temperature defaults on material changes. The current source adds explicit loading-temperature editing through the existing metadata command, preserving same-material profile bounds. Imported profile selection and temperature-bound editing remain unwired. Hardware acceptance of the new control remains. | WM+/shared: align selector choices/default policy with validation, preserve unrelated fields and distinguish configured from already-loaded identity. Profile import may supply explicit data; no universal backend catalogue is required to set metadata. W06, C05. |
| U07 Configure unit/feed-path/head settings | Read effective values and origins; submit addressed changes/resets and receive persisted result/refusal. | `OPENACE_UNIT_SET`, `OPENACE_SOURCE_SET/RESET`, `OPENACE_HEAD_SET/RESET`; typed serializers exist; advanced settings use the [documented console setup path](openace-setup.md), not the native unit editor. | WM+: UI or documented console setup for required installation settings; openACE already has the basic APIs. Never invent feed/capture bounds on adoption. W03/W12, C02/C09. |
| U08 Select/load an ACE slot | Review an exact unit/slot through public source choices; execute the reviewed load and observe progress/result. | Native slot dialog uses the agreed filament service through the WM helper, including Save and load. Legacy `OPENACE_SELECT` remains a compatibility path. | Pair with the ready producer and qualify empty-head load plus replacement/switching on a shared head. UI/component coverage does not establish physical completion. W07, C06/C08. |
| U09 Unload or release filament toward the unit | Address the actual loaded head/source and observe withdrawal, cleanup and terminal facts. Feeder release/eject is a separate action. | Native Unload uses the agreed filament service; source selection follows the loaded slot. Explicit eject-to-unit is not wired. | Qualify ordinary unload with the producer; resolve explicit release scope separately. Reuse existing feeder algorithms. W07, C06/C08. |
| U10 Feeder-only feed/retract or assist control | Specify unit/slot, intended movement or assisted mode, bounds and current context; receive admission and stop/result. | `OPENACE_ACE_RETRACT ... MM=... CONFIRM=1` is a maintenance feeder-only command, not head E retract. Lower-level assist mechanisms exist; public generic forward/assist service coverage needs owner confirmation. | Distinguish the requested operator feeder control from a helper's scoped assist request in category 2. Audit existing primitives before proposing missing interfaces; no raw codec calls from GUI. W07/W09, C08/C09. |
| U11 Drying and environment | Per unit: observed humidity/temperature, supported limits, confirmed running/target/duration; request Start/Stop and read result. | Public dryers Start/Stop/lookup/status API and offline factory supplied; native dialog, helper endpoints and transport are wired. | Qualify the combined candidate and physical device behavior. W13, C13. |
| U12 Print mapping, pause/runout and recovery | Submit reviewed file/virtual pairs and options; observe frozen job map. Display current owner episode and request only its permitted correction/confirmation/resume/cancel. | `SDCARD_PRINT_FILE ... OPENACE_MAP=...`, context-bound manual flow/material-change and owner recovery surfaces exist. Print start wired; recovery integration partial. | WM+/shared: consume existing holds/actions, qualify start/cancel/continuation and fractional purge scope. Do not substitute standalone recovery authority. W10/W11, C10/C11. |

### 2. WM+ printer procedures needing ACE coordination

Direction: **WM+ physical-procedure backend → openACE coordination capability**,
with acknowledgement, status and result back to that backend. The GUI keeps its
existing procedure and progress presentation; it should not manage raw assist
On/Off cleanup. An actual loaded ACE source, rather than a default slot mapping,
determines whether ACE participation is needed.

| WM+ action | Specific cross-component communication | Reusable capability / current gap | Completion and state responsibility |
|---|---|---|---|
| F01 Extrude selected physical head by a distance | Bind the head and actual loaded source; admit the service; request/reuse feed assistance where needed around the existing E move; settle and release acquired assist. | Shared WM+ entry point and registered physical provider use public `printer_services.plan/execute/lookup/status/cancel`. Forward paired tests pass with simulated hardware. | WM+ reports completed physical E/barrier; openACE reports relevant assist/resource settlement. No new loaded identity or measured feeder travel follows from commanded E. Frozen/target acceptance remains. W09, C08/C09. |
| F02 Retract selected physical head by a distance | Same binding, with signed distance, supported reverse assistance and cleanup. | Consumer uses `ServiceRequest(kind='bounded_e')` and the same physical executor/journal. Provider declares reverse support. Public observational planning gates the mounted head's Retract control; old types/unsupported hosts never fall back. Focused/native checks and paired signed cases pass on a corrected local backend candidate. | Repeat paired cases with the frozen candidate, complete target qualification and the corrected producer full gate. Backend owns source-evidence consequences, including sensor-clear interruption; signed partial movement stays unknown without conclusive settlement. W09, C08/C09. |
| F03 Guided Load: mount, heat, insert/capture, feed, purge, wipe | For ACE filament, use the public operation contract and declared printer capabilities. For hand-fed filament, WM executes its procedure and reports metadata outcomes. | ACE service client/helper are wired. WM recipe planning and manual execution are separated; hand-fed begin/finish reporting passes actual-producer offline pairing. | Prime once and distinguish presence from completed loading. WM retains hand-fed prompts and completion checks; openACE owns authoritative material metadata. W07, C06/C07/C08. |
| F04 Guided Unload: heat/tip-shape, retract, clear inlet | Coordinate ACE withdrawal with the printer recipe and report separate physical settlement, withdrawal and removal facts. Hand-fed withdrawal uses WM execution plus metadata reporting. | ACE service Unload is wired on WM. The WM manual recipe explicitly disables ACE assistance; hand-fed metadata reporting passes actual-producer offline pairing. | WM owns printer mechanics and hand-fed interaction; openACE owns ACE withdrawal/hub clearance and authoritative material metadata. W07/W08, C06/C07/C08. |
| F05 Take/Dock or change mounted head | If conflicting ACE work/held resources exist, request appropriate admission or refusal and report attachment/result. Do not select a virtual filament route merely to mount a physical head. | Idle native controls and the durable WM+ command use the public head-service family and shared physical `_CHANGE_TOOL` / `PARK_CURRENT_TOOL` procedures. Unknown-result refresh performs lookup without motion. Shared Stop uses the independent control transport; paused preservation is implemented locally and awaits cross-component Resume qualification. | WM+ verifies attached/empty carriage. Take/Dock does not itself load/unload filament. ACE presence alone is not grounds for disabling it. W09, C09. |
| F06 Physical heater changes needed by service | Coordinate only relevant active ACE/print/thermal work; address physical heater and distinguish target accepted from temperature reached. | WM+ physical heater command wired. Current openACE idle admission is observational. | WM+ physical heater control remains available within the agreed state policy; require an execution-time guard only for the exclusion actually needed. W09, C09. |
| F07 Stop, timeout, reconnect or backend restart | Correlate WM+ request with relevant ACE operation/service; request scoped abort, observe physical settlement and assist-stop result; reconcile rather than resend. | WM+ service cancel/readback exists; owner `openace/abort` is independent of the G-code lock but currently returns only request acknowledgement. Internal operation handles/holds exist. | Stop intent is not completed stop; stopped is not proof of empty/loaded. Preserve unrelated assist and existing holds. W07/W11, C01/C08. |
| F08 Calibration, identification, restart and physical configuration changes | Determine which actions affect ACE routes, capture/path data, ongoing work or resume evidence; notify/invalidate only affected state and coordinate restart as applicable. | WM+ procedures/config writers exist; several are standalone-gated. Owner data/invalidation capabilities need action-specific mapping. | No blanket transfer of printer control. Preserve hardware IDs, calibration, profiles and active uncertainty; document only genuinely unsupported combinations. W12, C11/C12. |

F05/F06 may require no ACE operation at all when independent and conflict-free.
Their inclusion here is to audit possible interference, not to mandate that
openACE authorize every ordinary printer action. Shared admission must cover the
resources actually used, not introduce a new global owner for the printer.

### 3. openACE operations needing printer control

Direction: **openACE coordinator/host → declared Printer interface → target
adapter → printer software/WM+ physical mechanisms**, with correlated results
and observations returned to openACE. This interface already exists; the question
is coverage and correctness of the adapter, not matching category-1 command names.

| Printer action needed by openACE | Existing interface and physical meaning | Required return semantics | Remaining interface/adapter work |
|---|---|---|---|
| P01 Discover supported actions and current physical state | `capabilities()`, `preflight(actions)`, `snapshot()`, `mounted(head)`, `read_presence(head)`; target supplies physical head IDs, temperatures, sensors and attachment. | Declared capability/qualification, current session/sequence, and unavailable/unknown where evidence is absent. A selected extruder is not proof that a head is mounted. | Keep declared methods, runtime capability lists and target implementation in agreement. The owner reports the five previously omitted method declarations corrected in its working tree; verify the selected candidate contains that fix. C01/C09. |
| P02 Mount/select a physical head | `select_head(head, op_id)` → `KlipperPrinterBase._selection_command` → ZR target physical `_CHANGE_TOOL`, then barrier and active-head/mount checks. | Admission/refusal plus operation-correlated selected/done/failure evidence. | Reuse existing physical selection. Ensure WM+ macro versions and fault behavior are compatible; no virtual filament selection is needed for physical pickup. C09/C12. |
| P03 Position mounted head for filament service | `park(head, op_id)` → ZR `_OPENACE_ZRU_PARK` moves to the purge/service position **while keeping the head mounted**. | Settled position and still-mounted evidence, or failure. | Explicitly distinguish this from WM+ `PARK_CURRENT_TOOL`, which docks/unmounts. Matching names would be wrong here. A separate dock recipe is needed only if the operation actually requires docking. C09. |
| P04 Heat a physical nozzle | `set_temp(head, target_c, op_id)` → verified physical heater primitive (`heat_physical`) and readiness watch; target resolves the native heater aliases. | Accepted heat request is separate from ready-band completion; preserve fault/abort outcome. | Verify physical addressing, limits and temperature-ready semantics for reused WM+ procedures. C09. |
| P05 Perform bounded extruder movement | `extrude(head, mm, op_id)`, `retract(head, mm, op_id)`, `assist_pull(head, mm, op_id)` execute ZR `_OPENACE_ZRU_EXTRUDE`, `_OPENACE_ZRU_RETRACT`, `_OPENACE_ZRU_ASSIST_PULL` for their declared purposes. | Correlated action completion after barrier; commanded E is not measured filament movement or grip proof. | These methods exist. Their units, integer ranges and purposes differ: capture extrude and qualification retract are not automatically a general 50 mm manual UI contract. Reuse/extend supported physical primitives deliberately. C09. |
| P06 Shape tip / prepare head for unload | `auto_unload_recipe`, `preflight_auto_unload`, `unload_prep(head, material, op_id)`; ZR `_OPENACE_ZRU_UNLOAD_PREP` wraps WM+ `_TIP_SHAPE_RETRACT` and publishes supported phase evidence. | Recipe eligibility and completed/partial phase result; target errors remain distinguishable. | Preserve phase-tied assistance and actual tip-shape evidence when composing WM+ recipes. Coordinator retains ACE nip/path clearance; target head retraction alone does not establish it. C06/C09. |
| P07 Purge and wipe after loading | `finish_load(head, purge_mm3, op_id)` calls ZR `_OPENACE_ZRU_PURGE` then `WIPE_NOZZLE`; target exposes commanded-E prefix evidence where supported. | Volume is mm³, not filament length in mm. Preserve completed purge evidence even if a later wipe fails; avoid duplicate prime on retry. | Map UI/profile purge requirements to this volume contract or another declared physical recipe; qualify the actual printer macros. C05/C06/C09. |
| P08 Run a registered printer service | Target-local `vendor_filament_service(...)` creates an opaque single-use token; core calls `run_filament_service(head, token, op_id)`. `run_manual_intervention` covers existing head-only intervention but currently applies global `blocks_submission()` admission; scoped independence remains work. | Head-bound, token-scoped execution, completion/failure and motion settlement; no arbitrary GUI code or implied filament-distance credit. | Candidate reuse point for category 2. Determine supported service kinds/direction/phase without making the generic core know WM+ macro bodies. C08/C09. |
| P09 Settle motion and observe interruption/results | `settle_motion()`, `verify_motion_stopped()`, abort checks and target event subscription. These are barriers, not immediate queue brakes; `Printer.stop()` shuts down hooks/timers, not mechanical motion. | Distinguish queued command, settled motion, failure and inability to establish settlement; keep correlated event/operation identity. | Scoped STOP cancels future steps/stops relevant ACE work, then acknowledges bounded already-queued printer work through the physical barrier. Bridge these facts into WM+ results; do not promise an instantaneous mechanical stop. C08. |
| P10 Preserve/restore paused print and continue | `capture_resume_state`, `restore_resume_state`, `prepare_resume_handoff`, staged `resume_continuation_plan` / `run_resume_stage` / return-frame and repair checks. | Original physical/logical print state and staged completion evidence; interrupted continuation must not repeat completed work. | Owner reports current RESUME/M24/wipe target compatibility update deployed; verify final manifest. The owner reports the declaration-only protocol omissions fixed in its working tree; this does not complete UI acceptance. Native correction/continuation still needs matching UI acceptance. C11/C12. |

The generic core should request these physical capabilities without knowing
Wondermaker macro names or memory addresses. The target adapter translates to
the printer software. Neither a fresh GUI control nor a differently named public
command requires a new physical implementation when the existing primitives
already supply the required behavior.

### What every action mapping must settle

For each U/F/P action, the implementation task must record:

1. Caller, receiver, supported entry point and whether the interface is public,
   internal-but-reusable, or not yet established for this use.
2. Exact addressed head/source/unit, parameter meaning and units, relevant
   session/configuration/observation binding and applicable resource conflicts.
3. Admission versus execution, returned result versus physical completion, and
   the status/event evidence that permits the next stage.
4. STOP, timeout, lost reply and restart behavior, including which component
   retains unresolved work and how a caller reconciles without replaying it.
5. Actual state effects: attachment, loaded identity, assist ownership, defaults
   versus frozen print routes, and persisted configuration.
6. Which existing basic operations satisfy the action and the smallest specific
   communication gap that remains. A missing like-named API is not a finding.
7. Whether existing names clearly distinguish the action from other operations;
   propose a rename and compatibility plan where they do not.

## WM+ implementation backlog

These are completion criteria, not a record of past actions. Entries may close
with an explicit supported restriction where indicated; do not silently present
an unavailable action as supported.

| ID | Work | Completion criterion | Dependencies |
|---|---|---|---|
| W01 | Joint installation and compatibility | Every WM+ build includes openACE support; installing openACE activates it without a separate WM+ package or integration switch. Installer admits a declared supported openACE candidate in config and preload-only paths; rejects unknown/incompatible owners; upgrades preserve identities, routes, calibration and both projects' state. Keep independent AFC refusal. | C01/C12; target macro review |
| W02 | Status and capability projection | Hide openACE UI when absent; automatically reveal it when installed/available, including setup with zero units. Published backend capabilities drive action availability; absent/null/stale/disconnected are distinct; status refresh/session change invalidates drafts and commands appropriately; no standalone fallback on unavailable owner. | C01 |
| W03 | Adoption, rename, replacement acceptance and setup | Plugged-in unadopted units appear for user adoption/configuration through supported discovery refresh. Required installation settings have an explicit UI or documented console path. Actual native workflows persist and read back; replacement uses its own observation context; activation failure remains visible; lost reply cannot cause duplicate adoption. | C02 |
| W04 | Slot assignment Save | One reviewed transaction covers edited slots, tool allocation and aliases; preserve unrelated tool IDs. Rename has a separate save because it is outside the routing transaction. Connect Unassigned to explicit route removal. Retain storage-uncertain outcomes without automatic retry. | C03 |
| W05 | Unit removal | Confirmation previews affected routes; one owner operation performs agreed mutation while preserving remaining tool IDs; previews/drafts invalidate afterward. Renumbering requires a separate product decision. | C04 |
| W06 | Identity and profile policy | Native material choices, default temperatures and owner validation agree; new/edited slot identities preserve unrelated fields. Resolve incomplete import/catalogue and advanced-profile scope explicitly. | C05 |
| W07 | Existing Load/Unload adapters | Jointly qualify ACE Load/Unload and external Load, operation ownership/progress, sensor wait, Stop, late result, backend/client restart and no automatic resume/replay. | C06/C08 |
| W08 | External Unload | Reuse the physical unload sequence with owner admission, completion and loaded-state reconciliation for direct-only and mixed configurations; show unloaded-versus-remove-filament state. No uncoordinated standalone dispatch under openACE. | C07/C08 |
| W09 | Toolhead controls | Idle Take/Dock is connected through the public head service, retaining normal printer preconditions and checks for actual conflicts. Shared Stop and command pairing are implemented for initial cases. Qualify implemented paused preservation with actual cross-component Resume; complete remaining interruption cases, frozen qualification and hardware acceptance. Reuse WM+ E-step with scoped ACE assistance where applicable; agree physical heater concurrency. Check existing general capabilities before proposing any new API. Define supported idle/paused scope per action. | C09 |
| W10 | Print admission | Exercise native preview/start, actual virtual routes, options, remote start and re-print with frozen owner map and exact file; edits cannot retarget an active print. | C01/C10 |
| W11 | Owner recovery and cancellation | Close ACE/direct paused replacement, runout, purge/colour confirmation, STOP, CANCEL and RESUME route inventory; define power-loss support. Terminal receipts and uncertainty survive reconnection without replay. | C08/C11; target macro review |
| W12 | Configuration and retained stock controls | Review physical calibration, identification, nozzle/probe save, setup, restart, maintenance, external command senders and stopped/re-print popups against openACE ownership. Preserve data and invalidate affected owner evidence on supported changes; explain deliberate refusals. | C09/C11/C12 |
| W13 | Drying | Per-unit live environment, limits, duration, start/stop and confirmed state; stale/unsupported is explicit. No direct codec calls or unintended spool movement. | C13 |
| W14 | Integration tests and physical acceptance | Pin both candidate sources; expand cross-project tests beyond current direct-load cases; exercise changed native routes on supported hardware, including lost replies/stop/restart using appropriate nonphysical tests where possible. | W01–W13 as scoped |
| W15 | Delivery and documentation | Build/reseal matching sources, helpers and screen bundle; verify normal install/update/rollback and owner readiness; document supported versions, capabilities, restrictions and operator recovery. Publish support only after matching acceptance. | W14; release scope decisions |

## Interface contracts for the openACE backlog

Existing names below describe inspected APIs. **No new command name or schema in
this document is approved or implemented merely by being requested here.** Agree
the interface before WM+ binds new controls. openACE remains authoritative for routing, resource/assist coordination, loaded
filament state and its recovery holds. Existing WM+ physical movement/service
recipes may be reused through a coordinated service boundary, with mechanics
kept in printer-specific helpers/adapters. The GUI presents operator intent and
results. There need not be a second implementation of each UI action in openACE.

| ID | Existing boundary | Remaining contract / openACE deliverable | WM+ obligation |
|---|---|---|---|
| C01 Status, compatibility and capabilities | `management.capabilities.version=1`, `unit_add_expect_context`, `unit_accept_expect_context`, `effective_settings`, `identity_settings`; owner `session_id`, `config_revision`, job and loaded state | Define integration detection that distinguishes absent from configured-but-unavailable, and supported consumer schema for units/slots, routes, loaded evidence, operations, errors, permissions and observation freshness. Advertise feature support independently of object presence. Separate backend capability from current admissibility. Select immutable candidate/version and migration compatibility. | Use presence to select relevant UI, including the zero-unit setup entry point; do not infer every action capability from `present`; validate consumed versions/types, bound payloads and disable unsupported operations. WM+ helper `openace_*_protocol=1` values describe its own adapter, not proof of owner support. |
| C02 Unit lifecycle | Scan/Add/Set/Rename/Accept/Remove commands; discovery and replacement context tokens | Define connected/unadopted discovery and refresh on plug/unplug through supported status/events/polling. Confirm supported results for persisted registration versus runtime activation, rename readback, unplug/reconnect and device replacement. Define request/result correlation where command reply plus status cannot resolve uncertainty. | Qualify the replacement UI and its persisted readback; keep stable logical unit ID separate from display name and USB observation. A disappeared discovery candidate is not proof of adoption. |
| C03 Atomic topology edit | Public `tool_maps.apply(expected_revision, changes)`; `config_revision`, `default_tool_map`, `capabilities.max_virtual_tools` | Local candidate validates the whole final table and saves once, returning committed/refused/unknown. Detect the optional callable. No-op success may increment revision; empty changes refuse. Backend retains job/resource admission. Four actual producer/consumer tests pass; frozen and hardware acceptance remain. | Native transport/result wiring implemented. Preserve IDs/aliases and unrelated routes; allocate unused IDs within the advertised limit. Submit one reviewed change under the command mutex. Separate rename. Lost reply uses same-backend-session whole-table readback, never blind repeat; explicit unknown or malformed replies remain uncertain even when live status matches. |
| C04 Reviewed unit removal | Legacy `OPENACE_UNIT_REMOVE UNIT=<id>` refuses mapped units; it has no caller-supplied session/revision/device preconditions or correlated result | Provide preview and committed result for removing the unit and its routes. Preserve remaining tool IDs by default because they carry slicer meaning. Automatic renumbering is not approved and is not a release prerequisite. Backend owns old/new maps, one persistence boundary, conflict/resource checks and recoverability. | Bind confirmation to the preview revision, show affected routes, then invalidate previews. Existing remove-only must not masquerade as cascade. Public registered-unit/revision readback can show current state but cannot authorize replay after a lost reply. A queued removal needs backend validation of the reviewed session, revision and opaque registration-identity context. The agreed public preview/remove port is implemented in an isolated producer candidate. WM+ review validation, optional adapter and durable request/result helper are implemented and packaged. Adapter/receipt/installer checks pass 109 tests. Native review, typed dispatch, stale-context refusal and durable readback pass host tests; four actual producer/consumer tests pass. Frozen candidate and hardware acceptance remain. |
| C05 Identity/profile policy | Addressed `OPENACE_SET_FILAMENT` with material, colour, brand and temperatures; metadata interop | Agree validated material catalogue, temperature/range defaults versus saved/imported values, preserved fields and changes to an already-loaded source. WM+ currently has a material-temperature table, not a complete profile library. Catalogue import needs separate format/inheritance/conflict/persistence API if included. | Match material selector to accepted policies; preserve unrelated profile data. Flag unsupported material choices before Save. Do not confuse a source edit with physically replacing loaded filament. |
| C06 ACE Load/Unload plan and result | Agreed public `filament_services` plan/execute/lookup/status/cancel/continue and typed request/result/choice contracts | Complete and qualify ACE-backed workflows against the agreed interface, including shared-head source switching and authoritative completion. Provide a ready candidate for integration; no direct-operation facade is required. | Adapter, durable helper and native slot dialogs are wired. Qualify the actual producer, then normal Load/Unload/swap and printing. Preserve opaque choices, reviewed context and original operation identity. |
| C07 Hand-fed Load/Unload metadata | Inventory and `OPENACE_SET_FILAMENT` cover identity; `manual_filament.begin/finish/lookup` covers physical-outcome reporting | Supplied public API is integrated and offline Load/Unload pairing passes. Physical motion is emulated; hardware acceptance remains required. | WM journals observation and outcome, prevents physical replay, and reconciles metadata through the original observation only. WM owns preparation, prompts, prime, withdrawal and completion checks. No ACE assistance for hand-fed filament. |
| C08 ACE operation lifecycle, STOP and reconciliation | Agreed correlated service methods, waiting offers, continuation acknowledgements and scoped cancel/result contracts | Qualify admission, execution, continuation and settlement against those contracts; preserve public receipts across the supported lifecycle. Human-readable labels are not operation identity. | Command/control transports, durable receipts and native Continue/Stop/Result are wired. Complete paired qualification, cancellation integration and restart recovery after the MVP. Unknown replies never authorize replay or imply empty/loaded state. |
| C09 Physical-head control and assisted service | WM+ physical E-step/Take/Dock procedures, physical heater command, and openACE general assisted-service/resource mechanisms | Check reuse first: coordinate a physical head/source service with busy/held resources and shared STOP; start or reuse appropriate feed/retract assistance and stop it when required; expose completion/uncertainty and reconcile owner state. Signed bounded-E now covers manual directions in the local consumer; composed recipe phases and joint release qualification remain. Take/Dock requires attachment/macro reconciliation and shared admission only for actual ACE conflicts, not a duplicate openACE Take/Dock workflow. | Reuse the existing physical procedure and distance bounds inside the coordinated backend/adapter path; GUI never directly toggles codecs. Preserve E/parser/print state and physical identity. Add only demonstrated missing general capabilities. |
| C10 Print submission | Public `SDCARD_PRINT_FILE ... OPENACE_MAP=...`; frozen `job` map, file, pairs and revision | Confirm supported command/status schema, route eligibility/material checks, maximum tool count, filename rules, start options and exact-file binding. Define start refusal/unknown/admitted and remote-start/re-print compatibility with the target adapter. | Existing helper/native handshake is a foundation; keep reviewed file/pairs immutable and confirm actual admitted job. Never write vendor mapping as an openACE fallback. |
| C11 Pause, recovery and continuation | Material-change/manual-flow contexts, purge/colour confirmations and owner RESUME; owner CANCEL path | Publish allowed corrective actions per current episode and completion requirements; define fractional purge handling, ACE versus direct runout, original tool/head/return state and cancellation scope. Verify the reported WM+ RESUME/M24/wipe adapter compatibility against the selected delivery manifest. Explicitly state power-loss checkpoint support or refusal and recovery-record ownership. | Keep retained native owner recovery distinct from generic prototype/standalone screens. Only offer current owner-approved actions; never bypass holds, replay prime, auto-resume or use standalone recovery under openACE. |
| C12 Installation and physical configuration | Separate project installation/state; WM+ standalone guards | Agree automatic integration detection/activation after normal installation/restart, installation order, supported target modules/macros, update/restart checks and state migration/invalidation for physical configuration edits. | Replace standalone-only admission with positive supported-owner validation, retain rollback/preservation, and coordinate calibration/configuration writers. Current WM+ SAVE_CONFIG/restart wrappers bypass their standalone checks under openACE; this needs explicit cooperation, not just removal of refusal guards. |
| C13 Drying and environment | Public `dryers.start/stop/lookup/status` API and offline factory supplied | Candidate exposes per-unit observations, limits and asynchronous receipts. Acknowledgement is distinct from confirmed state; independently permitted Stop supersedes pending Start. No auto_roll or filament motion. Broader qualification remains required. | Native controls use the public API, display unavailable/stale explicitly and change icons only from confirmed state. Qualify the combined release and hardware behavior. See detailed drying hand-off. |

### Shared service boundary

WM+ keeps physical printer procedures; openACE supplies relevant ACE
coordination through the public adapter. `WMP_EXTRUDER_STEP` is the user-facing
manual entry point with its idle/paused admission and bounded-distance policy.
It no longer rejects an operation solely because openACE is installed.

`ExtruderService` chooses the standalone or coordinated path once per request.
`PrinterMotion` provides physical bounded E movement, and `OpenAceAdapter`
translates public requests/results and registers the physical callback. The
callback never re-enters the top-level coordinated request. Load/Unload recipes
reuse physical mechanics without inheriting the manual button's distance limits.
An unavailable configured owner does not authorize standalone fallback.

### Durability acceptance

WM persists intent and correlated results and retains uncertain outcomes across
restart without replay. The public Load/Unload boundary now distinguishes a
strict synchronous pre-admission refusal from admitted/uncertain work; missing
owner lookup is never refusal evidence. Current consumer and actual-producer
pairing results are linked above.

Joint release acceptance must still cover interruptions of ACE assistance,
physical-result evidence and restart reconciliation for the complete operation.
A settled motion queue alone does not prove parser restoration, assistance cleanup,
withdrawal or an empty head. Offline receipt tests are not physical acceptance.

### Contract design findings

The current division is sound where WM+ sends typed management commands or
source-bound plans and waits for readback, and where openACE's printer adapter
contains printer mechanics. Preserve that division. The following coupling needs
attention before extending the UI:

- **Physical nozzle settings (W12):** source now allows WM nozzle diameter and
  material editing with openACE installed. The managed draft editor, command
  adapter and helper retain idle/busy admission, revision checking and saved
  value readback. Commands and receipts bind to the WM helper session separately
  from the openACE display session; helper restart invalidates an open draft.
  General-page navigation opens the managed editor. Filament identity remains
  owned by openACE. This change is included in the current ARM review
  archive; [helper, adapter and native lifecycle checks pass](review-artifacts/openace-nozzle-settings-20261114/README.md).
- **Management capability admission:** projection and typed backend now require
  the supported management version and the specific adoption, replacement, or
  identity capability. Unit naming needs the supported management version;
  slot assignment remains governed by its separate helper interface. The
  identity Save control explains unavailable metadata editing and updates when
  capabilities change. Service-specific runtime admission still applies; these
  flags alone are not proof that a particular physical operation can execute.
  [Typed adapter, projection and native UI evidence](review-artifacts/openace-management-capabilities-20261114/README.md).
- **Operation identity:** filament/head services use their public correlated
  cancellation ports. Print cancellation now uses `print_control` and its
  opaque displayed context, request ID, and receipt. An operation label or
  abort acknowledgement is never treated as print-cancellation completion.
- **Unconsumed owner evidence:** the unified status query omits existing owner
  `alerts`, `recovery`, `filament_repair`, `unit_repair` and `remaining_strands`.
  Existing blocked-tool reasons are now shown in the ACE overview, grouped by
  shared reason and hidden when status is stale. The projection also carries
  nullable owner `operation` evidence into the existing maintenance guard;
  absent operation evidence remains unknown. Repair evidence still needs
  connecting to the relevant displays and execution-time admission. This is WM+ integration work
  against existing backend data, not a request for openACE to invent those fields.
- **Print Cancel during an owner operation:** the native route now submits
  through the public reactor-side `print_control` API. The owner performs its
  abort and deferred native cancellation; WM observes the original receipt.
  Stalled-operation hardware qualification and held-result recovery remain.
- **Direct-load ownership:** WM+ owns hand-fed preparation, heating, insertion,
  extrusion, purge/wipe and withdrawal. The openACE `manual_filament` port admits
  and records the metadata observation; it does not execute the physical recipe.
  The existing WM sensor-driven workflow can advance without an extra normal-path
  confirmation. Physical completion and metadata reconciliation remain separate:
  a missing or uncertain metadata result must not repeat the physical procedure.
  Final combined hardware acceptance is still required.
- **Profile policy in the GUI backend:** WM+ supplies material temperatures and
  zeros old ranges. This is implemented behavior, not a missing API, but future
  profile imports or owner material rules can diverge. The GUI or an imported catalogue may supply explicit profile data; the owner
  validates and persists it. A universal backend profile catalogue is not required
  merely to set a temperature. Agree the policy boundary and avoid contradictory
  defaults on either side.
- **Configuration as a transaction:** assignment selectors and cascade removal
  are wired through reviewed atomic operations. Unit removal requires its optional public port; older producers keep it unavailable.
  The editor now displays tool consequences and binds Save to that exact review;
  native target acceptance remains. Frontend rollback cannot safely
  reconstruct backend physical or job state. An unknown mapping result is
  historical uncertainty, not a reason to block unrelated printer controls.
- **Owner-specific recovery:** reuse the common visual components, not the
  standalone recovery authority. Successful standalone acceptance says nothing
  about owner continuation, manual-change receipts or an ACE-held source.

## Release order and acceptance

1. **Complete the fresh-source MVP:** use a ready producer candidate to run
   adoption, head assignment, slot metadata, Load, first retained Unload, source
   swap and print. First-swap withdrawal is implemented in the selected producer;
   physical success remains unproven because the first attempt stopped at docking.
   WM's implemented controls must preserve the producer's actual result and
   reason. Earlier qualified-history pairings do not substitute for this flow.
2. **Qualify the implemented WM controls:** adoption, rename, atomic assignments,
   reviewed removal, replacement, identity editing, ACE/direct Load and Unload,
   bounded extrusion, Take/Dock and physical nozzle settings are connected.
   Check their real native presentation and target behavior against the same
   producer. Take/Dock are not disabled by owner presence.
3. **Finish normal installation activation:** replace the standalone-only
   installation gate with supported-owner admission after the joint target is
   qualified. Public compatibility parsing, both-order module registration and
   configuration publish/restore checks exist; complete target macros, service
   restart, helper/preload activation, update and whole-install rollback still
   require acceptance. No separate user-facing integration switch is intended.
4. **Finish recovery after the MVP:** complete paused replacement, runout,
   RESUME/M24/wipe, owner repair displays, held-result handling and backend-restart
   reconciliation. Print Cancel is already connected through the public API;
   its physical interruption and recovery cases remain separate from the
   successful offline wrapper/receipt checks.
5. **Complete remaining feature scope and delivery:** drying is implemented and
   needs native/thermal acceptance. Import/catalogue, advanced profiles,
   eject-to-unit and fractional purge still require implementation/acceptance or
   an explicit scope decision. Freeze matching sources and publish supported
   versions and operator instructions only after the required acceptance.

For each changed integration, acceptance should identify the source/head/job,
operator action, owner command/result, expected persisted state and observable
success/refusal. Use simulated tests for loss, drift, corruption and restart
branches where those establish the contract. Physical checks should target
changed mechanics and actual native interactions; do not repeat unrelated
standalone acceptance or manufacture faults just to expand a test matrix.

### Printer-adapter hand-off from the openACE review

The openACE agent's independent review identified these interface cleanup
items. These are backend-owned and should be tracked alongside the UI contracts;
they do not require WM+ to depend on more target implementation details.

| Item | Finding | Backend action |
|---|---|---|
| Direct-load policy query | The host reads target `DIRECT_PRIME_MM` and obtains `MAX_EXTRUDE_STEP_MM` through `sys.modules[type(target).__module__]`, outside the declared printer interface. | Replace implicit target/module constants with a typed target-policy query. Keep the selected printer's mechanics and qualified bounds in its adapter. Relates to C06/C09. |
| Printer versus host integration interface | `openace/interfaces/printer.py::Printer` mixes physical semantic actions with Klipper command/resume integration. | Consider separating physical actions/policy from host integration, preserving behavior and independently testing both. Agree whether cleanup is needed for the chosen candidate; it is not a new physical capability requirement. |
| Declared/runtime interface parity | The owner reports `OPTIONAL_PRINTER_METHODS` includes `capture_resume_state`, `restore_resume_state`, `prepare_resume_handoff`, `verify_print_ready` and `wait_for_physical_heater`, but the declared `Printer` protocol omits all five. Runtime support exists; this finding does not establish a deployment behavior defect. | Owner reports the five declarations and registry-parity/optional-absence tests added in its working tree, with 69 focused tests passing. Declaration drift is corrected there; verify the selected source includes it. This does not close any runtime UI/cooperation feature. |

The openACE project also has non-UI release qualification in its roadmap and
recovery acceptance register. Its owner must carry those items into the backend
release list; the WM+ UI backlog does not replace that list.

## Historical source map and checks

This initial audit predates the public API separation and the selected candidate.
It is provenance only; current work uses the published interfaces and evidence
linked above, without inspecting the other project's private implementation.

| Evidence | Source |
|---|---|
| Production polling, native callbacks, draft/result reconciliation and legacy recovery handoff | [native/runtime.hpp](../../client-preload/unified-ui/native/runtime.hpp) |
| Owner projection and disabled capabilities | [native/projection.hpp](../../client-preload/unified-ui/native/projection.hpp) |
| Adoption, identity Save, rename and assignment refusal | [openace_backend.hpp](../../client-preload/unified-ui/openace_backend.hpp), [typed_management.hpp](../../client-preload/unified-ui/typed_management.hpp) |
| Native ACE controls, reviewed Remove, disabled drying and assignment drafts | [stock_ace_filaments.hpp](../../client-preload/unified-ui/native/stock_ace_filaments.hpp), [ace_unit_preview.hpp](../../client-preload/unified-ui/native/ace_unit_preview.hpp) |
| Shared heater, service and print dispatch/readback | [standalone_backend.hpp](../../client-preload/unified-ui/standalone_backend.hpp), [print_request.hpp](../../client-preload/unified-ui/print_request.hpp) |
| Load/Unload plans, direct Load, STOP, persistence and print admission | [wm_material.py](../../klipper_extras/wm_material.py): `_openace_load_plans`, `_openace_unload_plan`, `_execute_filament_impl`, `_handle_filament_cancel`, `_openace_print_plan` |
| Existing typed management and manual recovery boundaries | [management_commands.hpp](../../client-preload/openace-compat/screen1113/source/client/management_commands.hpp), [manual_flow.hpp](../../client-preload/openace-compat/screen1113/source/client/manual_flow.hpp) |
| Standalone installation restriction | [preflight.py](../../tools/preflight.py): `standalone_owner`; [reconcile_screen_config.py](../../tools/reconcile_screen_config.py): owner check |
| Printer interface and actual target translation in sibling checkout | `openace/interfaces/printer.py`; `klipper/extras/openace_printer_base.py`: physical actions/service registration; `klipper/extras/openace_printer_zr_ultra.py`: target selection, unload and resume; `config/openace-zr_ultra.cfg`: target helpers |
| Owner source inspected in sibling checkout | `klipper/extras/openace.py`: `_management_status`, registration and command handlers; `openace/binding/unit_settings.py`: `remove`; `openace/coordinator/unload_only.py`: `unload_head`; `openace/drivers/runtime.py` |
| Existing detailed requests | [Drying hand-off](openace-drying-handoff.md), [external Unload hand-off](openace-external-unload-handoff.md) |

The cross-project test [tests/interop/openace_filament.py](../../tests/interop/openace_filament.py)
was run against the inspected sibling working source: **8 passed**. It exercises
real owner direct-load flow with simulated hardware, STOP at three stages,
cleanup reconciliation, both plugin initialization orders, and explicit refusal
of unsupported direct unload. It is opt-in, not part of ordinary WM+ test discovery.
It does not establish native UI or physical acceptance.

Six targeted tests in `tests/test_unified_ui.py` also passed: typed openACE
adapter/delivery, real status projection, heater/service delivery and readback,
native filament procedure review, file-metadata preview and retained owner
recovery without the old setup overlay. These use host/simulated ports.

For reproducibility, the inspected owner files had these SHA-256 values:

| File | SHA-256 |
|---|---|
| `klipper/extras/openace.py` | `34453d41fe40aef67ef35ceb708b89cff25b5612010460b73a3e75915235a41f` |
| `klipper/extras/openace_runtime.py` | `ab4bdfb0fb57211b60dd638dbf7257fb563981bbaafd942d612a63bbe900ac48` |
| `openace/binding/unit_settings.py` | `9257bba3b80c82f028d55e3549c46dd9ec4575ff4a4ef8548fc5c31a5a973711` |
| `openace/coordinator/unload_only.py` | `bbca14873c739201e2b091ec606dde6c9123589e0f8e2eb15d842c68c5fa8b57` |

These identify audit evidence, not required release hashes. The other project is
actively changing; rerun cross-project checks against its final candidate.

## Coordination with the openACE agent

The openACE agent confirmed existing Unit Scan/Add/Set/Remove, individual mapping,
direct Load, Unload, identity and recovery surfaces, and the lack of public drying,
exact-distance step and physical docking interfaces. It confirmed that the
printer-specific RESUME/M24/wipe compatibility work belongs in the target
adapter, preserving WM+ files. Both sides agree that STOP, filament truth, resource coordination and
topology/identity transactions need one authority. Physical WM+ routines can be
reused through a shared service boundary; this does not require equivalent
per-feature openACE workflows or a second recovery controller.

The openACE agent reviewed this draft as broadly accurate and supplied the
abort-webhook, direct-unload, installer and stable-tool-ID corrections above.
It also confirmed the existing owner repair/alert data should be integrated
into WM+ rather than recreated as new backend fields.

The counterpart openACE design note is
`docs/design/2026-11-13-printer-cooperation.md` in the openACE repository.
Cross-review confirms the same three call directions, reuse of physical
procedures, conflict-scoped cooperation and no blanket Take/Dock restriction.
Its shared service contract remains proposed; it is not implementation evidence.

The openACE agent completed review of the expanded
[contract and delivery plan](openace-contract-plan.md). Its review at
`docs/analysis/2026-11-13-wmplus-contract-review.md` agrees with the architecture
and A01–A15. Corrections on relevant context/reservations, sensor evidence, token
lifetime, current global manual-service admission and optional scope are incorporated.
This is planning agreement, not implementation or release acceptance.

The C01–C13 register is the shared planning hand-off. Exact new APIs, schemas,
release scope and implementation commitments remain to be agreed; broad review
is not approval of a finished API specification.

The openACE agent subsequently reported a separate operator-authorized backend
deployment, 6,378 passing backend tests, and unchanged WM+ services/files. Its
local candidate and startup receipts are under
`/home/anselor/openace-review-artifacts/wmplus-overlay-20261113/`
(`candidate-manifest.json`, `startup-receipt.json`). Those are owner-reported
deployment evidence, not operations or independent physical acceptance by this
audit. The final deployed target manifest supersedes the earlier pending target
review; the UI contract work remains open.

That agent also reported a live head with inlet presence true while saved loaded
state and `heads[].contents` were empty. `head_contents` is record-first; raw
sensor evidence is separate. W02 must distinguish an inserted/unattributed strand
or disagreement from a verified loaded source. Presence never identifies a spool; unreadable sensor evidence settles nothing.
A readable clear inlet can settle the head loaded record to empty, but does not
prove the entire filament path or hotend clear. Do not introduce a sensor-health
contradiction rule from a disagreement with saved state.

The openACE agent independently reran the same eight cross-project tests:
**8 passed**. Its contract review favors reusing existing operation handles,
holds and candidate-map validation, retaining direct-load preparation in the
owner, and accepting explicit GUI/profile data with owner validation. These
refinements are reflected above; no additional implementation was authorized
or performed by this documentation audit.


### Earlier component regression evidence

The entries below record earlier implementation stages. Current ownership and
remaining work are described at the top of this document and in the interface
table; historical direct-workflow facade proposals are superseded.

The integration worktree's complete `klipper_extras` suite passed 1,885 tests
with two skips before the follow-up Stop owner-transition fix. That fix then
passed all 48 focused extrusion-service and public-adapter tests. Stop now uses
the recorded movement's coordination mode: later openACE presence cannot redirect
a standalone Stop, and disappearance cannot turn a coordinated Stop into a false
standalone acceptance. These results do not replace frozen cross-project,
installation, native target or hardware acceptance.

Management readback follow-up tests pass all 52 mapping/removal consumer cases.
Mapping receipts cannot be confirmed by matching state from a replacement backend
session, and malformed replies are retained as uncertainty rather than treated as
lost transport. The new removal adapter validates the agreed public preview and
result correlation but is not yet wired to native dispatch or qualified against
the producer implementation.

The complete install/helper-package and configuration-macro suites passed
539 tests with two skips (`/tmp/wmp-openace-install-macro-full.log`). This is
host-side evidence; it does not exercise installation on printer hardware.


Unit-removal pairing evidence is in
`/home/anselor/openace-review-artifacts/paired-unit-removal-20261114/`:
4 tests pass against the actual WM+ command/helper/adapter and isolated producer.
They cover alias removal once, stale-table refusal, activation uncertainty and a
newer valid edit during cleanup. Native host tests cover the exact displayed
route review, token drift without confirmation rebinding, typed transport, absent
backend projection, and the real Remove event followed by durable readback after
an unknown HTTP delivery. The producer is not yet the frozen release candidate;
these tests use emulated mechanics and do not establish hardware acceptance.

The corrected mapping exception boundary is also paired with the actual
producer: 4 tests pass in `paired-tool-map-20261114/results.log`. The earlier
20261113 artifact is retained as historical evidence; its producer-exception case
was incorrectly described as transport reply loss. The updated case requires
unknown through refresh/repeated submission after a timeout following commit,
with no second mutation. Real native HTTP loss is a separate receipt test.


Current host UI regression covers all 47 tests: 40 passed before the sandbox
refused creation of the loopback test socket; that test then passed with local
socket permission, and all six remaining tests passed separately. Logs:
`/tmp/wmp-openace-ui-full.log`, `/tmp/wmp-ui-loopback-validation.log`, and
`/tmp/wmp-ui-remaining-validation.log`. No printer connection was made. This
covers the current native removal changes but is not target visual or hardware
acceptance.


Standalone manual-step failure handling now distinguishes a settled interrupted
attempt from unresolved work. A correlated physical receipt with a settled
barrier and restored parser retains the native error and unknown completed
distance but no longer creates a permanent unknown hold. Its request ID never
replays; a fresh deliberate request still goes through normal admission. Failed
cleanup, failed result persistence and coordinated owner obligations remain
unknown. This follow-up passes 55 focused service/adapter tests and the native
backend test for failed-result display and deliberate subsequent dispatch.
Genuinely unresolved movement still needs the remaining recovery work; this
change is not a general acknowledgement-based clear operation.

Standalone Refresh now covers a returned current-process step with proven parser
restoration but uncertain motion settlement or result storage. It performs only
`M400` under the command lock, rechecks session/ownership/print activity, and
persists an interrupted result while retaining original physical evidence and
unknown distance. The UI requires explicit helper availability and correlated
status readback; the HTTP reply alone does not settle the receipt. Seventy-two
focused service/adapter tests and two standalone UI suites pass, including failed
barrier/storage and changed-context cases. Restarted steps without current-process
proof, failed parser cleanup and openACE-owned obligations remain outside this
reconciliation path and still require their supported recovery work.

The earlier C07 direct-workflow prototype required a correlated physical withdrawal receipt;
unload preparation alone cannot establish withdrawal or an empty head. The
existing physical recipe now supports explicit suppression of ACE assistance
for direct filament, preserving its moves and invocation reports. Twenty-seven
focused macro checks and 16 existing vendor parser-state tests pass. This is a
prerequisite only: the scoped provider, owner facade, removal-pending result and
screen integration remain incomplete. The proposed public inputs and evidence
are recorded in the [direct unload hand-off](openace-external-unload-handoff.md).

The C07 printer-side read-only planner now shares standalone unload recipe policy
and returns a validated required temperature before the owner prepares the head.
It refuses unknown materials, incompatible material limits, unavailable hardware
and heater-limit violations without clamping or motion. Seventy-one focused
planning/filament-sequence tests pass. The subsequent typed provider now exposes
the agreed plan and scoped execution methods; 121 focused physical/service/adapter
tests pass against the shared leaf contract. The shipped recipe checkpoints every
extrusion move, preserves the original Stop exception across vendor macro error
swallowing, and retains completed withdrawal separately from cleanup and inlet
evidence. Paused-file replacement stops further extrusion without restoring or
resuming the old file. Seven actual target/provider pairing cases now pass:
present/clear/unknown inlet, Stop before dispatch, ordinary/swallowed Stop after
a completed prefix, and parser cleanup failure preserving withdrawal evidence.
Evidence is in `/home/anselor/openace-review-artifacts/paired-manual-withdrawal-20261114`.
These separate modeled printer ports prove callback compatibility. Owner facade
coordination, native Load/Unload integration and hardware qualification remain
required.

Withdrawal provider follow-up: all 27 physical/provider tests pass after the
exclusive-scope entry check. The full WM+ material suite passes 1,416 tests with
two existing skips (`/tmp/wmp-withdrawal-material-regression.log`). This validates
the shared planning policy and provider registration against existing material
behavior; it does not qualify the still-unwired owner facade or hardware.

After updating the integration base to `01a66d8`, the full material suite passes
1,429 tests with two skips. The native UI lifecycle suite and standalone backend
suite also pass, covering the combined upstream navigation/settings changes and
integration controls. Logs: `/tmp/wmp-main-01a66d8-material.log`,
`/tmp/wmp-main-01a66d8-native.log`, `/tmp/wmp-main-01a66d8-ui.log`.

The helper installer passes 68 tests, including preservation of another manager's
package, configuration, data and include order through publication and rollback.
Top-level openACE admission still awaits the agreed positive compatibility marker
and both-install-order registration checks; the broad refusal has not been removed.

The openACE material-save adapter now accepts PCTG, PA6, PA12 and PP using the
existing WM+ service-temperature defaults, matching the choices already offered
by the editor. Its typed-adapter test passes. These defaults do not replace saved
profile temperatures for unchanged materials or constitute a profile catalogue.
Service descriptions use “move to the purge position,” reserving Park/Dock for
head docking.

C06–C08 consumer adapter implementation now covers the reviewed typed owner
facade: plan/execute/lookup/status/cancel/continue, complete-result validation,
exact source/backend/operation correlation and continuation acknowledgement.
Already-empty Unload still requires owner execution and cannot create a source
or completion claim in the UI. A 121-test adapter/service gate passes against
the public DTO artifact with a fake facade, including owner replacement, missing
receipts and lost continuation replies. The ACE slot dialog and durable helper
now use this contract when the public facade is available. Actual candidate
pairing remains required; adapter tests alone do not establish readiness.

The WM+ durable Load/Unload caller layer is now implemented and packaged, with a
separate journal for requests and continuation intent. Duplicate IDs return
retained receipts, restart recovery uses lookup only, and continuation after a
restart requires fresh owner evidence. Stop is attempted even if intent storage
fails; completed durable receipts do not depend on backend retention. The focused
receipt/adapter/installer gate passes 119 tests, including publication failures at
every helper position. The helper is connected to native ACE slot Load/Unload;
actual owner-facade pairing remains outstanding.

After constructing and packaging the durable caller, the broader material/startup,
receipt and selected preflight gate passes 1,462 tests with two skips and 16
deselections (`/tmp/wmp-filament-receipt-integration.log`). This verifies helper
startup and existing material behavior without advertising the pending workflow.

Subsequent immutable-review and deferred-dispatch checks pass 55 caller/adapter
tests against the shared public DTO and a fake owner facade. Execution retains
the displayed plan; changed choices or expired unsubmitted reviews require a
new review. Queued Stop prevents owner dispatch, Refresh does not execute work,
and duplicate/reentrant callbacks cannot repeat it. Restart retains lookup-only
recovery. These checks do not qualify command/UI migration or the real owner
workflow, and the earlier broader gate predates these additions.

The owner has supplied an offline packaged compatibility declaration and public
runtime query, including target-section/macro ownership and installed-package
discovery. WM+ now validates the public JSON and reports it during preflight
without importing the package. Both include-order qualification and installer
negotiation remain false in the shared candidate. The existing installer gate
remains until both installation orders and actual registration are qualified;
producer flags alone cannot bypass WM+ qualification. The consumer retains a
versioned public fixture and tests malformed metadata, bounded ownership,
symlink discovery, and refusal despite producer qualification flags.

WM+ now captures its own printer/job admission context with each new review and
rechecks it after planning, at submission, and under the dispatch mutex. Paused
checks preserve the existing file, return coordinates and resume recipe without
using the standalone-only admission path. Review, execute, continuation,
lookup-only refresh and independent Stop control endpoints are registered.
Execute and continuation run through the command mutex, with context checks at
dispatch. Print cancellation is now separately wired through the public
`print_control` API; it does not wait behind this service mutex.
The durable hold now participates in WM+ manual movement, legacy filament,
settings, print/recovery admission and controlled restart checks. Status exposes
the retained receipt, hold and journal error. The caller, extruder-service and
full material regression gate passes 1,560 tests with two skips
(`/tmp/wmp-filament-admission-regression.log`). Two additional idle/paused checks
verify that dispatch excludes only its own request from the hold. The earlier
114-test caller/adapter/head gate covered context changes and queued endpoint
refresh. These are offline tests; actual owner-facade and printer qualification
remain outstanding.

Native status projection now retains the coordinated receipt and its original
request identity separately from legacy filament operations. The head screen
shows waiting, stopping, uncertain-result or stale-status text in the manual
distance-control area while held. Conflicting controls and maintenance remain
blocked; loaded/empty provenance is unchanged. ACE slot Load/Unload now routes
through a dedicated native client and the WM helper endpoints. The client
resolves the selected unit/slot against opaque source choices returned by the
public plan, then submits the reviewed request. The existing dialog presents
progress, Continue, Stop and completion. Network dispatch runs on the command
worker; Stop uses its independent control connection. Hand-fed sources retain
the existing WM dialog route; the backend ownership correction described above
remains required. Actual owner pairing and printer acceptance are outstanding.

Native runtime coverage now exercises slot Load, loaded-slot Unload with multiple
choices on one head, and Save and load through review, one execution,
continuation and completion. Save and load retains its start intent across the
asynchronous review; Unload resolves the loaded slot rather than relying on a
default source. The native lifecycle suite passes
(`/tmp/wmp-ace-save-load-flow.log`). This is offline WM+ integration evidence.

The head screen's Result action now reopens a retained ACE operation, including
its current Continue/Stop controls and completed result. Closing the dialog
does not stop the operation; the explicit Stop action does. Native runtime tests
close and reopen each Load/Unload path before continuation and after completion,
verifying that no additional review, execution or continuation is submitted
(`/tmp/wmp-ace-reopen-flow.log`, native lifecycle suite passed). Reconnecting
after a screen process restart remains separate work.

Projection, native lifecycle and standalone command/readback suites pass three
tests (`/tmp/wmp-filament-native-observation.log`); a final native lifecycle run
also passes with the progress-label and blocked-click assertions included
(`/tmp/wmp-filament-native-lifecycle-final.log`). These compile and exercise the
real C++ components with offline transport/LVGL fixtures, not a rendered printer
screen. Packaging/resealing and native visual acceptance remain required.


## Installed polling trim — 24 November 2026

The integrated trim is installed and hash verified: idle HTTP response bodies
fell from 30.7 to 16.2 KB/s (47.1%). Klipper remains around 55–57% CPU.
Producer, homing and configuration hashes are unchanged; no motion or heating
was commanded. Compact publication prototypes remain uninstalled. See the
[live audit](../validation/status-poll-audit-2026-11-24.md#qualified-idle-polling-deployment--24-november-2026).


The [field-by-field installed polling audit](../validation/status-poll-field-audit-2026-11-25.md) identifies only six
changed scalar values in 27 idle replies. The target architecture is cheap
change-driven publication and a persistent subscription with incremental UI
updates. The compact HTTP successor remains an offline comparison build;
no further printer activation is authorized by this audit.
