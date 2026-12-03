# Change-driven WM+ status implementation

## Final installed qualification

The WM+ native UI uses one change-driven status connection in standalone and
paired operation. Configuration, file metadata and editor details are loaded
on demand. The existing stock UI keeps its own connection. These are fresh
30-second hardware windows after installing the WM+ consumer, the openACE
dryer and print-control changes, and the Moonraker disconnect correction.

| Owner | State | Screen CPU | Klipper CPU | Moonraker CPU | WM+ status B/s |
| --- | --- | ---: | ---: | ---: | ---: |
| standalone | idle | 13.73% | 13.57% | 7.67% | 728 |
| standalone | printing | 32.53% | 14.83% | 8.23% | 730 |
| standalone | paused | 29.23% | 12.97% | 7.57% | 713 |
| openace | idle | 15.93% | 18.47% | 8.13% | 709 |
| openace | printing | 34.33% | 19.27% | 8.40% | 720 |
| openace | paused | 30.67% | 18.37% | 7.93% | 734 |

CPU is percent of one core. The traffic column counts printer status frames
on the identified WM+ socket. Both connections were stable in all windows.
The rows shown had zero WM+ decoding gaps. A second standalone idle sample
measured 13.83% screen CPU and 13.70% Klipper CPU, with one passive decoding
gap; its traffic estimate is excluded. These short windows establish the
cost of the installed combination. They do not isolate a whole-process CPU
saving for each individual openACE optimization.

The earlier paired Home baseline was 42.80–43.13% screen CPU. The legacy
native HTTP reader returned 16,229.5 bytes/s of repeated response bodies.
The field and transport breakdown below identifies the separate Moonraker
process-statistics broadcast. Both hardware jobs used dwell commands only.
The source-bound build remains a local qualification package. Its native
library SHA-256 is `4f30d80f889d8dc1b56263c3d95343ca2c718a6977b45bc60e8669ad22da3c4d`.
The latest WM+ backend suite passed 3,113 tests and skipped 101. The native
socket, remote stream, and subscription regressions passed 24 tests.

## Earlier installed candidate

The native screen opens one WM+ status subscription in both ownership modes.
It reads configuration and visible detail on demand. The stock screen keeps
its own subscription. A source-verified qualification install loaded
`4f30d80f889d8dc1b56263c3d95343ca2c718a6977b45bc60e8669ad22da3c4d`.

| Owner | State | Screen CPU | Klipper CPU | Moonraker CPU | WM+ status B/s |
| --- | --- | ---: | ---: | ---: | ---: |
| Standalone | Idle, two windows | 13.87–13.97% | 14.03–14.17% | 8.37–8.53% | 761–768 |
| Standalone | Printing | 32.77% | 15.83% | 9.27% | 753 |
| Standalone | Paused | 29.07% | 13.47% | 8.50% | 752 |
| openACE | Idle after restore | 15.77% | 19.10% | 8.60% | 769 |
| openACE | Printing | 34.50% | 21.00% | 9.07% | 760 |
| openACE | Paused | 30.37% | 20.37% | 8.90% | 749 |

Each window lasted 30 seconds. CPU is percent of one core. The traffic column
counts status notifications on the identified WM+ socket. It excludes
Moonraker process-statistics broadcasts and the separate stock socket. Both
sockets remained connected and the WM+ decoder reported zero gaps in every
window. Both dwell-only jobs completed after pause and resume, confirmed the
expected captions and geometry, and used zero filament. The printer's original
configuration was restored byte for byte and openACE ownership was healthy.

## Dashboard subscriptions to legacy objects

On the paired printer, a separate WebSocket client subscribed to every field
of each selected legacy object. The native screen stayed on Home. Each cell
below is a single window of approximately 30.5 seconds. Bytes count status
notification JSON on the test connection, excluding its initial snapshot,
WebSocket framing and process statistics.

| Additional subscription | Klipper CPU | Moonraker CPU | Screen CPU | Status bytes | Changed fields |
| --- | ---: | ---: | ---: | ---: | --- |
| Empty baseline | 18.56% | 8.43% | 16.43% | 0 | None |
| WM+ material | 27.34% | 9.41% | 16.79% | 52,509 | dryers (121) |
| openACE | 28.98% | 8.67% | 16.90% | 75,867 | devices (30) |
| Both | 37.23% | 10.05% | 16.37% | 128,307 | dryers (121), devices (31) |
| Empty again | 18.56% | 8.43% | 16.53% | 0 | None |

The installed Moonraker unions a connection's previous selection with its
replacement before saving the new selection locally. A single clear produced
zero downstream status messages but left Klipper at 36.24% in an earlier
trial. Repeating each replacement twice gave the isolated results above.
Disconnect also drops the client locally without renewing Klipper's upstream
selection. These are backend CPU measurements for a synthetic subscriber.
The requests omit the many other objects an actual Fluidd session subscribes to.

### Repeat after the openACE legacy status optimization

The openACE owner installed and verified the two-file change. The same client
then repeated all five selections with the same screen and printer state.

| Additional subscription | Klipper CPU before | Klipper CPU after | Status bytes after | Changed fields after |
| --- | ---: | ---: | ---: | --- |
| Empty baseline | 18.56% | 18.75% | 0 | None |
| WM+ material | 27.34% | 27.54% | 52,502 | dryers (121) |
| openACE | 28.98% | 28.87% | 75,870 | devices (30) |
| Both | 37.23% | 36.69% | 125,839 | dryers (121), devices (30) |
| Empty again | 18.56% | 19.31% | 0 | None |

The openACE-only difference of 0.11 percentage points is smaller than the
0.56-point difference between the two empty windows in the repeat. This run
does not establish a whole-process CPU improvement. The before/after windows
also show the same one-per-second device status traffic. The separate
clientless producer timing measures only time inside the status method.

A separate 30-second subscription to `wm_material.dryers` produced 119
updates. A recursive comparison against the initial snapshot and each
successive notification found exactly one changing value,
`dryers.ace0.sample_age_s`, on all 119 updates. The change-driven WM+
screen omits that elapsed-time field. The legacy interface still exposes it.

The equivalent recursive comparison for openACE found only
`devices.units.ace0.ids_remaining` changed, on all 30 notifications from
a full-object subscription. A separate devices-only window saw two changes,
both to the same field. The field measures transport request ID capacity.
Separate windows do not establish that field selection determines cadence.

### Dashboard disconnect

With the original Moonraker subscription code and both legacy producers
installed, Klipper used 18.75% CPU with the native screen at Home, 37.23%
after adding a dashboard subscribed to both full objects, and 37.08% after
closing that dashboard. A newly connected observer received zero object
notifications during the post-disconnect window. An explicit subscription
refresh returned Klipper to 19.27%. Each measurement lasted 30 seconds.

The WM+ qualification installer now recognizes the factory
`klippy_connection.py` by its SHA-256. On that version, replacing a
subscription excludes the old selection of the same client. Closing a client
recomputes the upstream union under Moonraker's existing lock. Other clients
retain their selected objects and fields. A queued request from a closed
client cannot add it back, and a queued refresh is bound to its original
Klipper connection. The installer records the original source in its recovery
journal. Unknown subscription implementations keep their existing behavior.

After the subscription patch and WM+ backend update, the same printer
measured 18.88% baseline, 34.42% with both objects, 26.14% after one
replacement narrowed the subscription to WM+ material, and 34.98% after
adding openACE again. Closing the dashboard then returned Klipper to 18.75%
without a second client issuing a subscription request. The raw disconnect
comparison is 37.08% before versus 18.75% after. Active-client comparisons
span both WM+ changes and normal variation in openACE diagnostic updates.

A separate 30-second passive capture after disconnect found both native
sockets stable with zero decoding gaps. The WM+ socket received 25,705
bytes of status frames (857 B/s) and 32,071 bytes of Moonraker process
statistics. Klipper used 18.73%, Moonraker 7.73%, and the screen 16.90%.
The WM+ fields changing were four nozzle temperatures, the observation
heartbeat, state revision and seven dryer updates. The stock socket continued
to receive its own toolhead, heater and Hall sensor fields.

The WM+ backend also now reads identification status directly when checking
nozzle availability and shares one compact openACE observation between both
display projections within each WM+ publication. Command admission reads the
current state. The backend suite passed 3,112 tests with 101 skipped. The
Moonraker subscription, component installation and journal suites passed 71
tests, including restoring the original source.

### Change-driven dryer status

On the shared-reactor ACE emulator, the actual WM+ consumer read the
openACE producer's published dryer row 32 times over eight simulated seconds.
All reads reused the same row. The test made the exact per-unit status method
raise on any read during that interval. WM+ then showed the sample expiring
to unknown, a new sample restoring the reported state, and a disconnect
clearing the connected flag. The original published row remained unchanged.
Legacy status still provides exact sample age on demand. A separate paired
command test started and stopped the emulated dryer through WM+ and
verified both openACE acknowledgements, including a repeated Start request.

The openACE owner's alternating five-batch emulator benchmark measured
31.52 µs per tick for the earlier dryer workload and 23.98 µs for the
event-driven one, with one sensor sample per eight ticks. This is a local
dryer workload measurement.

### Installed dryer consumer and native traffic

The installed WM+ helper files matched the qualification package. WM+ and
openACE reported the same dryer row and producer lifetime. During a 30-second
paired observation there were 30 WM+ heartbeats, zero dryer changes, and
equal final rows. The unit was connected and reported 29°C and 42% humidity.
Its dryer operating state was unknown.

In a separate 30-second idle capture both native connections stayed open,
with zero decoder gaps. WM+ received **21,788 bytes of printer status
(726 B/s)**. The stock screen received 32,203 bytes (1,073 B/s). Each also
received 33,182 bytes of Moonraker process statistics (1,106 B/s). Screen
CPU was 15.50%, Klipper 18.53%, and Moonraker 8.23% of one core.

| Changed printer field | WM+ updates | Stock updates | WM+ member bytes | Stock member bytes |
| --- | ---: | ---: | ---: | ---: |
| `extruder.temperature` | 88 | 88 | 1,660 | 1,660 |
| `extruder1.temperature` | 66 | 66 | 1,249 | 1,249 |
| `extruder2.temperature` | 81 | 81 | 1,529 | 1,529 |
| `extruder3.temperature` | 81 | 81 | 1,530 | 1,530 |
| `wmp_screen.observed_ms` | 30 | 0 | 690 | 0 |
| `heater_bed.temperature` | 0 | 31 | 0 | 585 |
| `toolhead.estimated_print_time` | 0 | 119 | 0 | 4,852 |
| `custom_hall.Raw` | 0 | 66 | 0 | 660 |
| `heater_generic chamber.temperature` | 0 | 3 | 0 | 57 |

Frame totals above are measured. The member columns estimate the compact
UTF-8 bytes for each field name and value. The difference includes object
names, message envelopes, timestamps, delimiters, framing and any serializer
differences. No inventory, mapping, slot, dryer, or configuration field
changed on the WM+ socket in this capture.

Moonraker broadcast the same process statistics to both sockets. Per socket,
estimated member bytes were 19,109 for network counters, 2,811 for Moonraker
process stats, 2,502 for per-CPU usage, 1,950 for memory, 750 for the
connection count, and 450 for CPU temperature. The native WM+ UI ignores
these broadcasts. Use `tools/measure_screen_subscription.py --field-sizes`
with the three process IDs to reproduce the breakdown.

### Work that continues with the screen idle

| Owner | Recurring work | What triggers additional work |
| --- | --- | --- |
| WM+ backend | The reactor samples hardware facts without callbacks at 250 ms and advances its one-second observation heartbeat. Subscription reads return the retained publication. | Feature changes replace affected fields. Metadata and action reviews are built on demand. |
| Native WM+ screen | The worker drains its subscribed socket. No recurring HTTP status requests were observed in the settled subscription capture. | Changed fields, page visibility, file events, commands, and freshness transitions trigger the appropriate UI work. |
| Remote viewer | A visible browser receives the shared framebuffer stream and server-sent state events. Backlight state has a five-second sample while subscribed. | Hidden viewers close their connections. Older browsers fall back to visible-only state or JPEG reads when the streaming APIs are unavailable. |
| openACE | Each connected unit has a two-second transport heartbeat. The two-second lifecycle check detects jobs started outside openACE. Compact display reads reuse published state. | Motion, stop confirmation and burst capture can shorten the hardware interval to 200 ms. Registration, link and sample events refresh the relevant unit. Sample expiry can change dryer status without a new packet. |
| Moonraker and stock screen | Moonraker still broadcasts process statistics. The stock native screen has its own status socket and selected fields. | A third-party dashboard requesting full legacy objects incurs the cost of those reports while subscribed. Closing it now releases the upstream selection. |

The openACE capture contains no separate openACE frontend. WM+ owns the
native UI. The paired producer also reduced the cost of reading the current
print-cancellation context by reading filename and state together and taking
the target's session directly. It still checks the current context on review
and dispatch. The owner's offline median status time fell from 8.59 to
2.12 µs in standby and from 9.23 to 2.26 µs for a restored print.

The paired openACE source is archived under
`validation-20261124/openace-cpu-integration` in the openACE review artifacts.
Its archive SHA-256 is
`8219376b3e09152b6b8169d684f97b797d38d1b7f88d9edaf94a201ae7a56561`.
The archive and all 1,241 source-file checksums verified. The four production
overlays and their regressions passed 39 combined checks. This qualification
source contains dryer and print-control protocols that the ordinary openACE
development checkout still needs before release.

## Print filename scroll cadence

The qualification build samples the Home print filename's horizontal offset
every 40 ms. LVGL retains the original animation duration and only repaints
when the sampled offset changes. The lookup targets that widget and its
horizontal offset callback on firmware 1.1.13.

| Same file and dwell commands on paired hardware | Stock cadence | 40 ms cadence |
| --- | ---: | ---: |
| Filename offset changes per second | 42.82 | 25.11 |
| Median interval between offset changes | 20.7 ms | 40.5 ms |
| Full scrolling cycle | 7.63–7.64 s | 7.62–7.63 s |
| Screen CPU while printing | 40.60% | 34.27% |
| Screen CPU while paused | 37.73% | 30.80% |

The separate 20-second pause traces measured each offset and timestamp. All
499 forward steps on the paced build moved one or two pixels. Both builds
wrapped three times. Each CPU value is one 30-second window, expressed as
percent of one core. Both dwell jobs completed and used zero filament.
The paced ARM binary has SHA-256
`350b248a6dce767c9a171290a66bb562aa7bd6c08e4e444c7c74e163f0b3bf92`.

## File preview

A settled file preview now retains projected filament mappings through
heater-only changes. A file notification, selection change, or a newly
completed metadata read rebuilds them. The GUI reads the preview generation
under the same lock as its data. It skips writes to unchanged preview widgets
while still rendering user actions immediately.

The native lifecycle test checks 20 unchanged preview ticks without a label
rewrite. The subscription replay delivers a fractional temperature change
without advancing the visible publication, replaces the file and verifies
the second file identity. Seven lifecycle and subscription checks passed.
A paired hardware capture on the earlier Home-optimized build measured
53.90% screen CPU on the file preview. The installed change-driven renderer
measured 34.30% on the same page in a separate 30-second window. Both sockets
stayed connected. The file had no usable slicer metadata and Print was disabled.

The next build also skips model copies and reconciliation between visible
publications. Local user actions, stale/fresh transitions and pending command
receipts still update the controller. The lifecycle regression let the last
observation expire and verified editing became available again after a fresh
heartbeat with the same publication number.

| Paired printer preview | Screen CPU | Klipper CPU | Moonraker CPU |
| --- | ---: | ---: | ---: |
| Same file, initial build | 53.90% | 18.90% | 8.60% |
| Same file, change-driven rendering | 34.30% | 18.83% | 8.53% |
| Same file, change-driven controller and rendering | 25.63% | 19.53% | 8.47% |
| Two-tool sliced vehicle file, final build | 31.10% | 18.53% | 8.53% |

Each row is one 30-second window, expressed as percent of one core. On the
sliced file the display showed the thumbnail and the two PLA rows for T0 and
T2. Opening the T0 source chooser showed the connected ACE and slot cards.
The final two captures decoded both persistent sockets with zero gaps. The
installer verified the running qualification binary
`64123db86fc2eed16166c7a3946784fa92339083b5f353a0105b3c890f9c5e40`.
All 27 delivery-export and identification tests passed against its staged
package. The normal release package still contains the preceding reviewed
binary.

## USB file preview

The USB preview uses its copy result and readiness flag to decide when to
update its controls. The native lifecycle test delivered the same completed
receipt 20 times. The disabled option received zero further state writes,
and the header retained its layout. The same test covers a readiness change
on the same receipt, duplicate clicks and reopening the copied file.

The source-bound ARM qualification artifact is
`4f30d80f889d8dc1b56263c3d95343ca2c718a6977b45bc60e8669ad22da3c4d`.
The install verified the running screen and its status synchronization.
The printer exposed only internal MMC storage during this run. USB rendering
and the copy workflow were exercised in the native harness; USB hardware CPU
was not measured. On the final source, 31 native transport, lifecycle and
browser tests passed. Another 38 export, identification and calibration checks
passed against the staged package.

## Standalone and openACE hardware results on the heater-update build

The same ARM screen binary ran with openACE enabled and disabled. Each window
lasted 30 seconds. CPU is percent of one core. The last column counts WM+
status frames and excludes Moonraker's separate process-statistics broadcasts.

| Owner | State | Windows | Screen CPU | Klipper CPU | Moonraker CPU | WM+ status B/s |
| --- | --- | ---: | ---: | ---: | ---: | ---: |
| Standalone | Idle | 2 | 13.77–13.83 | 14.13–14.47 | 8.07–8.17 | 705–730 |
| openACE | Idle | 3 | 15.40–15.60 | 18.93–19.33 | 8.23–8.60 | 716–759 |
| Standalone | Printing | 1 | 39.37 | 15.53 | 8.77 | 715 |
| openACE | Printing | 1 | 40.03 | 20.70 | 9.10 | 706 |
| Standalone | Paused | 1 | 35.70 | 13.33 | 8.63 | 759 |
| openACE | Paused | 1 | 37.10 | 20.00 | 8.70 | 721 |

Both native sockets stayed connected in every window. Each WM+ stream was
identified and decoded without gaps. Across the two standalone idle windows,
the only changed fields were the four nozzle temperatures and the heartbeat.
Moonraker separately sent about 1.1 KB/s of process statistics to each client.
The dwell-only jobs used scrolling filenames. The physical screen showed the
expected Pause and Resume controls and retained the print-panel label geometry
in both modes. Restoring the original configuration byte for byte returned
ownership to openACE with a fresh, healthy publisher session.

## Worker cost of unchanged heater updates

The command and filament-settings observers previously copied the entire
normalized screen snapshot on every accepted observation. Candidate
`aafd0ca0ea554aa74acd7dee2933e96f196b2492e3f272eff07aad93cbfdded3`
reuses their existing snapshots for heat-only or heartbeat observations when
displayed heat is unchanged, no preview is selected and evidence is fresh.
Receipt overlays and command readback still run. Changed data and invalidated
snapshots take the full update path.

An isolated ARM benchmark on the printer alternated full and unchanged
observations against the same UI fixture, 10,000 pairs per round. The two
observers together took 1,038–1,056 microseconds per full observation and
4.27–4.45 microseconds per unchanged observation. Seven native replay,
lifecycle and heater checks passed. The installer verified the candidate loaded in the native screen.
Two subsequent 30-second paired idle windows measured screen CPU at
15.43% and 15.40% of one core (preceding build: 16.77% in one window).
Both connections stayed stable and the WM+ stream was identified in each.
A separate 30-second passive capture recorded zero native HTTP requests.

The openACE owner reported 33 focused producer checks passing. The WM+ side
independently ran all 11 live-publication tests in the openACE checkout,
including compact reads that make the test fail if the full builder runs.
The openACE owner identified Fluidd's all-object subscription as a legacy
status consumer. The identity of each historical LAN connection remains
unconfirmed.

## Home light and fan icons

Installed build `9fb644a0e8dd67be191a81ae819c5c327f9fa9a3f04612dbf6b4a84ebfbbc0ca`
compares the retained LVGL image path before updating either icon. Sixteen
focused checks passed. A paired idle window measured 16.77% of one core.
With a scrolling filename, printing measured 42.56% and pause 39.30%,
versus 46.13% and 43.36% on the preceding build. Separate 20-second traces
counted 1,223 printing redraw requests and 1,058 paused, down from 2,052 and
1,895. The stock and WM+ subscriptions stayed stable.

## Filename scrolling and screen CPU

On the changed-caption build the stock filename label was the target of
855 horizontal scroll callbacks during 20 seconds of printing and 857
during pause. The print trace also saw 34 progress bar animation callbacks.
The paused trace contained only the filename animation. The target pointer
matched the stock filename widget, whose box was 239 pixels wide. In this firmware,
`set_ofs_x_anim` stores a horizontal text offset then calls
`lv_obj_invalidate`. It requests a repaint without changing the caption
string, widget dimensions or alignment.

| Same dwell commands and build | Long filename | Short filename |
| --- | ---: | ---: |
| Screen CPU while printing | 46.13% | 31.57% |
| Screen CPU while paused | 43.36% | 28.83% |

Only the generated filenames differed between the two CPU runs. Each number
covers a single 30-second window and is a percentage of one core. Both
status connections stayed stable. Long filenames are a separate workload
to retain in performance qualification. The earlier long-filename paused
invalidation trace also recorded 800 light/fan requests and 200 status-bar
requests in 20 seconds.

## Change-driven print captions

Installed ARM build `b3bf66ead2fd34ab83e8e835705bbaa38082359503fef0aa24e637eff7108eed`
updates percentage, elapsed time, estimated total time and layer text
independently. It compares the bar's current target before starting a new
animation. The full stock refresh still handles filename and thumbnail changes.

| Paired dwell-only job | Fixed anchors | Fixed anchors and changed captions |
| --- | ---: | ---: |
| Printing screen CPU (% of one core) | 50.30 | 46.13 |
| Paused screen CPU (% of one core) | 46.83 | 43.36 |
| Printing redraw requests in 20 seconds | 3,609 | 2,052 |
| Paused redraw requests in 20 seconds | 3,481 | 1,895 |

Each CPU observation covered one 30-second window. The redraw traces used
a separate job. Label positions and Pause/Resume captions were verified in
both states, the persistent subscriptions stayed stable, and both jobs
completed with zero filament use. Seventeen focused checks passed, including
minute rollover, layer changes, recovery time and the stock full-refresh path.
Minute rollover and layer advancement were exercised in the host test.

## Fixed print-panel label positions

Installed build `23e6b70614668a4190c3472bf52ee0184a957de7a2e602d82c98d1996b5e59a8`
places total time and layer in right-aligned boxes above and below the progress
bar. On the paired printer both boxes spanned x=238–356 during printing and
pause. The percentage label widened by nine pixels across those observations
while both anchored boxes retained their original coordinates.

The two stock alignment sites contributed zero redraw requests in separate
20-second printing and pause traces, down from 1,206 in each earlier trace.
The remaining print-status requests numbered 1,626 printing and 1,592 paused.
In separate 30-second CPU samples, the screen used 50.30% printing and 46.83%
paused versus 50.63% and 47.87% on the preceding build. Single windows do
not establish a repeatable CPU improvement of that size. Both status
connections remained stable and both dwell-only jobs completed.

### CPU attribution after fixing the label anchors

Separate 20-second user-space task-clock captures on the installed candidate
sampled all native screen threads during the same dwell-only job.

| Sampled stack included | Printing (783 samples) | Paused (739 samples) |
| --- | ---: | ---: |
| LVGL display refresh timer | 428 (54.7%) | 469 (63.5%) |
| Widget redraw | 365 (46.6%) | 409 (55.3%) |
| Text drawing | 98 (12.5%) | 144 (19.5%) |
| WM+ status worker | 97 (12.4%) | 95 (12.9%) |

These are inclusive call-stack counts within the screen process. Widget and
text drawing are nested in display refresh. They measure where sampled CPU
time went; they do not identify which widget initiated a particular redraw.
The largest sampled cost in both states remains display refresh.

## Home status message and Pause/Resume control

Build `b67349eccc2a7ffdbb48cebeeadddff2fb263c49d34d3a95ad08a245fa2d05d6`
skips stock tips updates when the ordinary Home message, button caption and
visibility already match the current state. Stock handles transitions,
unexpected states and any mismatch. Thirteen focused checks passed.

On the paired printer the labels read “Printing...” and “PAUSE” while
printing, then “Printing is paused.” and “RESUME” during pause. Screen CPU
was 50.63% printing and 47.87% paused, versus 54.50% and 51.46% on the
preceding build. Each measurement covered one 30-second window on a
dwell-only job. Both persistent status connections stayed stable. The job
finished with zero filament use, its temporary file was removed and the
pause flag cleared.

## Verified reconnect and print-state measurements

The preceding ARM build
`5815e130025c23adc8fbc36d1aa5d8ed47e11d1b9c7b0a8ebef2aa1b1bc9ec2c`
retains successful object discovery until an initial subscription snapshot
passes ownership validation. Five native subscription replays started with
an old printer session and passed, along with the native lifecycle suite.

| State | Screen CPU, % of one core |
| --- | ---: |
| Standalone standby, two 30-second windows | 22.60–22.67 |
| Paired standby after restoring openACE | 23.47 |
| Paired printing, dwell-only file | 54.50 |
| Paired paused, same file | 51.46 |

All four captures retained both screen connections and identified WM+ status
updates. A separate 30-second HTTP capture after restoring openACE recorded
zero screen requests. The test job completed with zero filament use, the
pause flag cleared and the original paired configuration verified byte for
byte. Print and pause UI CPU remains high with healthy subscriptions.

### Redraws during printing and pause

Two separate 20-second traces of the same dwell-only job counted calls to
LVGL's widget invalidation function. The print-status routine was the largest
source in both states.

| Caller | Printing | Paused |
| --- | ---: | ---: |
| Print status | 2,848 | 2,814 |
| Home tips and buttons | 1,005 | 1,005 |
| Home light and fan | 804 | 804 |
| Status bar | 200 | 200 |
| Other callers | 897 | 819 |
| **Total** | **5,754** | **5,642** |

Two calls positioning the total-time and layer labels against the progress
bar accounted for 1,206 of the print-status invalidations in each state.
Four formatted-caption calls accounted for another 1,608 in each state.
The counts locate redundant work candidates. They do not measure pixels
changed, elapsed drawing time, or CPU savings from removing a call.

On build `b67349ec`, a separate dwell-only job sampled the text of the four
live progress labels 200 times at 100 ms intervals per state. While printing,
the percentage advanced from 5% to 39% in 34 visible changes. The elapsed
time and total time stayed at 0h0m and the layer stayed at 0/0. During pause
the percentage stayed at 40% and the other three captions also remained
unchanged. The file carried no layer metadata. This sample confirms that
the caption updates have distinct timing; it does not exercise layer
advancement or the minute rollover.

## Home label update on paired hardware

The Home refresh now compares each label's displayed text before writing it.
The firmware-specific adapter continues stock light and fan handling on every
refresh. The installed ARM candidate SHA-256 is
`64d01ca31b65f63adc5675cfe2cafd3e41b5a2a2537708b92b3bc499046d11c0`.

| Paired Home standby | Earlier build | Changed labels only |
| --- | ---: | ---: |
| Screen CPU, percent of one core | 42.80–43.13 | 23.57–23.67 |
| Redraw requests in a separate 20-second trace | 7,245 | 1,600 |

Both 30-second CPU windows retained the stock and WM+ connections. All 14
captions matched their pre-install readings. A live below-ambient bed target
change took the Home caption from 26°C/0°C to 26°C/5°C and back to 26°C/0°C.
The printer reported standby, a zero bed target, and healthy openACE ownership
afterward. Two standalone standby windows on the same build measured 22.10% and
22.37% screen CPU with stable, identified subscriptions. The earlier
standalone build used 41.03% in both windows.

Of the remaining 1,600 paired Home redraw requests, 800 came from the stock
light and fan image updates, 600 from the Home tips and buttons, and 200
from the status bar.

Restoring paired mode after standalone exposed a reconnect failure. A
30-second capture counted 24 object-list reads and at least 13,713 HTTP
response-body bytes/s. The native WM+ socket failed the stability check
during paired print and pause. The dwell-only job used 52.47% screen CPU
while printing and 49.53% while paused under that failure. These samples
cannot establish normal subscribed performance. The test file completed
with zero filament use and its residual pause flag was cleared.

## Idle screen CPU

Two 30-second standby windows with openACE disabled each measured the screen
at 41.03% of one core. The persistent WM+ and stock connections stayed stable.
The first window delivered 104 WM+ status updates covering four nozzle
temperatures and the heartbeat, plus 30 Moonraker process-stat notifications.
The paired configuration was restored byte for byte and reported healthy.
The screen used 41.43% in the first 30-second paired window after restart.

An earlier on-device CPU call-stack capture contained 758 user-space samples.
The live stock client matched the local firmware 1.1.13 executable by SHA-256.
Of those samples, 595 included the LVGL display task, 455 included its display
refresh timer, 400 included the refresh of invalidated areas and 361 included
widget redraw. These counts overlap. The stacks identify where the screen
spends CPU. A separate 20-second hardware execution-breakpoint trace at
`lv_obj_invalidate` recorded 7,245 calls on the display thread. Stock
`update_common_status()` accounted for 6,432 calls, `update_tips_and_btns()`
for 603 and `statusbar_refresh()` for 210. The first two ran from page
refresh. In their stacks, the stock label setters repeatedly invalidated
widgets. These counts measure redraw requests before LVGL merges areas.
They do not measure frames rendered or establish that every value was unchanged.

A separate paired standby observation sampled the live text and widget
identity of 14 Home labels 200 times at 100 ms intervals. Every label kept
the same identity and displayed text in all samples. The bed read 26°C/0°C,
the chamber 28°C/0°C, and all four nozzles 27°C/0°C. Each nozzle type read
“Hardened steel” and each diameter read “0.4mm”. The stock common refresh
calls the label setters for each of these groups. It also reads the LED GPIO
and updates fan and light icons, so skipping the entire routine based only
on temperature or label changes would affect unrelated behavior.

## Earlier paired-printer subscription measurements

The installed WM+ native screen subscribes to status changes. A separate
30-second capture recorded zero native HTTP requests after startup. The previous
build received 16,229.5 bytes/s of repeated HTTP response bodies. In a settled
subscription window, WM+ received 726 bytes/s of status frames carrying four
nozzle temperatures and a heartbeat. Moonraker also sent 1,109 bytes/s of
process statistics on that connection. The stock screen used a separate socket.
[Polling field audit](status-poll-field-audit-2026-11-25.md)

| Process | Polling baseline | Subscription plus compact nozzle status |
| --- | ---: | ---: |
| Native screen | 56.37% | 44.87–45.23% |
| Klipper | 68.33% | 42.10–42.90% |
| Moonraker | 20.07% | 14.70–15.33% |

Values are percentages of one core during 30-second standby windows on the
shared printer with openACE. The baseline is one window and the final range
covers two. At this checkpoint standalone had passed native subscription replay. Later
sections and the current hardware results record subsequent qualification.

Closing the browser tabs and OrcaSlicer removed both external subscription
connections. Before refreshing Moonraker's combined subscription, Klipper
still used 41.73% and Moonraker used 8.73%. After the refresh, two independent
standby windows measured Klipper at 19.40–19.71%, Moonraker at 8.39–8.43%
and the screen at 45.57–45.65%. Both native connections persisted. The
matched 18-second profiles went from 86 samples directly building the full
openACE report to zero. Closing the applications together establishes their
combined effect; individual application costs remain unmeasured.

The installed Moonraker explains the delay. Its disconnect handler removes the
client from its local subscription dictionary. Its subscription request handler
rebuilds the combined selection and sends it to Klipper. Until another request
takes that path, Klipper continues servicing the previous selection even though
Moonraker has stopped forwarding changes to the disconnected client.

The next native build skipped constructing the hidden probe editor view and
limited its worker snapshot to the six fields used for calibration. Its ARM
library SHA-256 was e03dac40a03faca2baf6c2fa29740f7f4149b52b1ffc858514159a2bbcda7b32.
The installer verified GUI/status synchronization. Two 30-second windows with
stable native connections measured 43.13% and 42.80% screen CPU, 18.87% and
18.67% Klipper, and 8.27% and 8.17% Moonraker. The prior dashboard-closed
screen samples were 45.57% and 45.65%. The two changes were deployed together.
A separate 30-second capture of this installed screen (PID 710844) recorded
zero HTTP requests, zero request bytes and no incomplete responses.

## Initial implementation checkpoint

The following checkpoints record the implementation and test evidence in
chronological order. The paired installation results are summarized above.

`klipper_extras/wmp_screen_state.py` implements the production publication store.
Feature owners publish changes at observation/mutation boundaries. Subscription
`get_status` returns the already-built snapshot without reading feature state,
files or metadata and without JSON serialization/deep copying. Changed nested
values are copied on publication and replaced, preserving the previous objects
Klipper retains for top-level delta comparison. The field schema stays stable;
null/empty clears are explicit. Metadata loads are demand-only, revision fenced,
and cannot renew live evidence. Failed publications do not renew observations.

Eight tests in `klipper_extras/test_wmp_screen_state.py` pass, including a guard
that makes serialization/copying fail if performed during subscription reads,
old-reference ownership, atomic budget/schema failures, explicit clears, failed
observation freshness and metadata loader races.

This store is not yet registered as a Klipper object or wired into the native
screen. No conversion or CPU improvement is claimed from this first component.

## Implementation plan at the initial checkpoint

1. Add production WM feature observations and register a stable screen schema.
   Keep metadata, review generation, file reads and legacy snapshot construction
   out of the subscription read. Separate per-feature fields so one change does
   not retransmit a single large nested live object. Preserve every current
   operation, unresolved hold, cancel/recovery outcome and standalone capability.
2. Hook mutation/observation boundaries and metadata invalidation. Hardware
   observations with no event callback still need bounded cheap sampling; they
   must not trigger a full material snapshot. Cover external file changes.
3. Add one native bounded Moonraker subscription, full/delta retention, separate
   WM/ACE lifetime fences, reconnect/backoff and healthy observation heartbeat.
   Keep stock consumers running; overlapping temperature evidence alone is not
   a usable stock retained-state API. Independently handle temperature, target
   and can_extrude baselines/deltas/reconnect for all four nozzles.
4. Read details/configuration only on revision/view demand and bind asynchronous
   responses to connection/request/session/revisions. For ACE inventory, request
   `openace.inventory` and live session/config/tag/presence/connection context in
   ONE object query, not separate reads. Display refresh never initiates RFID.
5. Wire incremental native projection/widget updates. Heartbeats and irrelevant
   counters must not rebuild full models/pages. Preserve command validation,
   durable operation receipts and independent Stop paths.
6. Pair offline across standalone, optional/absent/older ACE, active workflows,
   prompt/repair clears, metadata edits, reconnects and restarts; build sealed ARM
   delivery with installed homing helper. Only then prepare controlled CPU/bytes
   acceptance. No install is part of the current offline instruction.

## Existing offline inputs

The native tag-demand and paired reducers under `prototypes/screen_publication`
pass 12 checks. They are not production transport or widget wiring. Frozen public
fixture packet `tag-contract-v2.tar.gz` SHA256:
`d599c26893fd9b8150b8ba098bc72493e6d143bfe4147c0196f82158f5de8d8a`.
They cover initial/identical/hidden tag change/reopen/clear/restart, late replies,
connection/presence/config invalidation and visible-only older-producer fallback.
The optional tag revision is scoped to the opaque ACE session.

The openACE owner has supplied frozen offline publisher pairing review
`/home/anselor/openace-review-artifacts/validation-20261124/event-publisher-review.tar.gz`,
SHA256 `7435d042c541e3dcaaee2cf28bdd9e7bc6952623ab84c230edf9004df119d333`.
It is not installed. Public fixtures/contracts are sufficient to proceed; there
is no openACE decision blocking WM+ implementation. No interim handoffs needed.

## Feature-reader findings for the next integration step

- `wmp_material_status._status_snapshot` cannot be the thin reader: it refreshes
  files, computes readiness/reviews, reads profiles/nozzles and builds unrelated
  feature trees. Keep its legacy and explicit-demand behavior compatible.
- `ExtruderService.status` currently generates a reverse plan, so the new hot
  reader must separate operation/readiness observation from action review.
- Removal publication now has compact unit/session/revision correlation, but
  still generates previews. Previews belong on explicit view/review demand.
- `DryerService.status` still enumerates through the full openACE report; use
  qualified public compact registrations for the new reader, retain older
  compatibility explicitly, and omit volatile sample-age from repaint keys.
- `_loaded_filament_status` contains important behavior beyond presentation:
  first-install migration and clearing saved loaded flags after a sensor has
  stayed empty for .25 seconds. Removing its recurring UI-driven call requires
  moving that observation responsibility to a bounded backend owner; do not
  accidentally remove it, perform persistence from get_status, or invent source
  identity from an occupied sensor. Profiles already have save-invalidated
  status snapshots while command admission rereads storage.
- `wmp_recovery.get_status` includes probe/configuration review work. Separate
  live activity, unresolved outcomes and progress from detailed review records.
- Even `wmp_case_light.get_status` reads sysfs before field selection. The new
  publication needs only already-owned enable/policy and relevant state;
  subscribing to its legacy full object would retain that work.
- Drain queued async metadata completions on the reactor independently of UI
  queries, preserving the existing wake-up plus backend-observer fallback.

## Subsequent implementation progress

The production publisher is now registered by `WMMaterial` startup as
`wmp_screen`, with explicit `wmp/screen/metadata` demand reads. It samples cheap
physical facts outside `get_status`, caches derived readiness/maintenance by
relevant state, preserves confirmed-empty bookkeeping and drains completions.
It does not call the legacy material snapshot in settled observations. Removal
previews are excluded, and dryer enumeration uses qualified compact ACE units.
Relevant mutable capability context and maintenance invalidation still need
broader pairing; a narrow passing test does not qualify every workflow.

`wmp_screen_files.py` uses directory inotify for atomic/timestamp-preserving
metadata edits, with a bounded stat fallback outside subscription reads. It
currently watches named configuration/profile files; included configuration
files and additional workflow review invalidations need further audit.

`loopback_websocket.hpp` and `status_subscription.hpp` provide the production
bounded loopback transport and retained full/delta store. Ten socket/reducer
checks pass: handshake verification, fresh client masks, fragmentation with
interleaved Ping, malformed/oversized frames, deadline, independent heater
fields, null clears, heartbeat-only dirtiness and restart/revision fences.
`status_feed.hpp` composes these into a status-only Moonraker subscription; it
is compiled but not yet connected to Runtime. It tracks file notifications for
replacing the current preview metadata timer.

A receipt-only heartbeat no longer forces `GuiStatusSnapshot` to copy the whole
model. The added nested-object identity check and full native GUI regression
still need to run after Runtime integration. Incremental projection/widget
updates are not finished.

Validation: 16 state/file/feature checks pass. Registration/stop regression run
had 165 passes and one new test fixture failure (missing fake G-code registrar);
the corrected feature suite passes all six checks. Do not combine overlapping
counts. No printer files/services/motion have changed.

Current checkpoint: eight real feature/constructor tests pass, including actual
`WMMaterial` registration, a driven publisher timer, no G-code on startup/sample,
shutdown invalidation and skipping unchanged database metadata projection.
Eight publication-store and two file-invalidation tests also pass. The new
native transport/reducer tests pass ten checks, the composed feed compiles,
and the actual native projection test confirms receipt-only heartbeats retain
nested GUI model identity. A configuration-preserving installer check passes
with the three new backend helpers included. These are overlapping focused
checks, not a full combined release gate.

Runtime startup now enables the Moonraker subscription when discovery finds the
required publishers. It loads WM+ core metadata by revision. The subscribed
openACE path queries inventory and revision context together on visible demand.
The production inventory reducer replay requests no additional inventory over
30 seconds of unchanged visible context. File notifications, reconnect and
selection changes invalidate preview metadata. The earlier timed preview
refresh still serves older installations.

The GUI skips tool-model preparation while the filament screen is hidden and
has no outstanding operation. Opening the page refreshes its controls, and
running or unresolved actions continue to receive updates while hidden.

With filament details and previews closed, heat-only frames now update the
projected head values. A heartbeat or fractional change within the same
displayed degree keeps the GUI publication generation stable. The compatibility
worker can renew delivery freshness while retaining the same openACE snapshot
and command evidence generation.

Filament plans and recipe-write permissions now use a separate metadata
revision. The visible screen fetches these details once per revision. A
30-second standalone replay covers 120 observation ticks, one plan read,
and invalidation following an in-place dock-coordinate edit. Heat-only
projection also serves the visible filament page when its review and inventory
are current.

The real native Runtime also passes an offline visible-page replay with ten
heater changes in each ownership mode. Its HTTP port counted one discovery,
one core metadata request and one filament review in each run. The paired
case made one additional openACE configuration query and one inventory/context
query. Its screen model contained the final temperature in both modes. This check uses a
local subscription server and synthetic metadata replies.

A second paired runtime replay uses public replies from a single frozen
openACE producer session. The screen model displayed green, blue and then
unknown as one continuously present slot's tag changed and cleared. It made
one configuration request and three visible inventory/management requests.
The ten heater changes in that run caused no additional reads. Effective slot
identity comes from management in the same observation as inventory. The
configuration snapshot alone can retain an obsolete RFID-derived color.

The full backend suite passed 3,107 tests, skipped 101 and reported three
pytest warnings about empty exception matchers. A separate focused regression
also confirmed that advancing the print file does not invalidate filament
review during printing, while changing the retained paused offset does.

The optional openACE management revision now invalidates the visible management
and inventory read. Two independent real producer sessions cover candidate
attach/detach and replacement A/B/clear. The screen model matched each
candidate list and replacement confirmation token. Ten heater updates in each
session caused no extra management reads. Six runtime checks passed together,
including the native GUI lifecycle regression.

The filament client now retains its service session and freshness timestamp.
The dryer worker retains the five fields it uses for dryer admission and
receipts. The filament and dryer command regressions both pass.

The remote browser viewer subscribes to remote-touch and backlight changes
with server-sent events while visible. Two visible viewers shared one initial
hardware read and both received the arm change in the HTTP regression. The
backlight is sampled every five seconds while subscribed. Browsers without
EventSource retain the five-second state fallback while visible. Seven bridge
and browser tests pass.

The runtime retains its enriched subscription input between heater/heartbeat
updates. Cancel and recovery workers renew their observations without copying
the same helper configuration or reviews. GUI publication copies only heads and
local receipts across consecutive heater updates. A GUI that missed a full
publication reloads the complete model. The host projection check verifies
unchanged nested metadata retains its address, receipt deletion is delivered,
and a skipped full publication restores the new metadata.

A desktop A/B replay measured the native process with a material page
requested, the real tag transitions and ten distinct temperature values cycled
over 201 incoming heater updates. The harness sampled the screen model, enabled
the cancel, recovery and dryer workers, and required the same slot colors and
request counts from both binaries. Both used the same harness and compiler
options (`g++ -O1`). Eight trials per binary alternated execution order.
Median process CPU time fell from 167.69 ms to 121.83 ms (27.4%) compared
with the preceding subscription build. This isolates the latest worker changes
on the desktop. It does not measure LVGL drawing or ARM idle CPU.

The sealed ARM package has build ID `c62f6820e9adc8d2` and SHA-256
`cc93fb6bf647d617ecb7cf1f7ec0716414f9a9fd5162dc42ec09e404daa13feb`.
The source binding, runtime dependencies and retained homing helper passed
verification.

Remaining work includes validating review invalidation during active and
paused prints and measuring native and backend CPU on the printer. The running printer still has
the earlier polling-trim build.

## Idle measurement

On the printer, `tools/measure_screen_subscription.py --screen PID --klipper PID
--moonraker PID --seconds 30` samples process CPU and traffic in the same window.
Use the native client PID for `--screen`. CPU is expressed as a percentage of
one core. Stream attribution uses loopback socket ownership plus status fields.
A WM+ heartbeat identifies its stream. Stock-only fields identify the separate
stock stream. Heater fields alone leave attribution unresolved. Discard a window
with a process restart or a changed set of persistent connections.

Server and client byte totals count TCP payload on the persistent connections
present at both ends of the window, including WebSocket framing. Use the
separate HTTP capture for short-lived status or metadata requests. Record page,
job state, heater targets, visible clients and installed build IDs alongside
each sample. The analyzer classified all 41 saved stock status frames in the
earlier idle capture. Socket ownership and the WM+, unknown and ambiguous cases
were checked locally.

### Live baseline before the subscription install

Moonraker reported standby and idle. Over 30.001 seconds the installed polling
build used 56.37% of one core for the native screen, 68.33% for Klipper and
20.07% for Moonraker. The persistent stock stream carried 2,136.7 server
bytes/s with 119 status and 30 process notifications. Socket ownership stayed
stable. This excludes WM+ short-lived HTTP. The separate deployment preflight
passed all selected components and planned zero printer configuration file edits.

The initial live activation rolled back because the native worker never admitted
a fresh status. Two issues were exposed. The installed Klipper WebRequest accepts
a key and an optional default in get_int. The WM+ handler used a minval keyword
that this method does not accept. A test now exercises the request handler.

The printer also uses CLOCK_MONOTONIC_RAW for Klipper eventtime and its producer
heartbeat. The UI uses CLOCK_MONOTONIC for local receipt time. The clocks differed
by 2.882 s, exceeding the 2 s freshness limit even with a valid initial snapshot.
The captured reply included all 12 selected objects. At the server its heartbeat
was 1.158 s old. The native freshness check now adds the producer age at the
event to locally elapsed time since receipt. The bound remains 2 s.
The skew regression and 16 native socket tests passed. Corrected ARM library
SHA-256 is 31767d22f5c37b8a4dfd933627735cababa29b98596ab1d103a28f5de7483dee.

The corrected paired install passed native artifact, GUI, status synchronization
and backend protocol checks. The native screen PID was 571656. In a subsequent
30.001 s idle sample, it used 44.63% of one core, Klipper used 55.43%, and
Moonraker used 15.37%. Together these fell from 144.77% to 115.43% of one core.
The stable WM+ socket received 1,864.7 B/s including 107 status notifications
and 30 Moonraker process-stat notifications. The stock socket received
2,194.0 B/s. Both decoded without gaps. A separate 30 s window saw zero native
screen HTTP requests. These are individual idle windows with openACE installed.
Standalone hardware, active printing, paused printing, and long-run behavior
have separate validation scopes.

A second paired idle window measured 44.37% screen CPU, 53.20% Klipper and
15.03% Moonraker. The same two persistent sockets remained connected. On the
WM+ connection, 33,257 of 55,053 server bytes were Moonraker process-stat
broadcasts. Status notifications used 21,790 bytes, and six bytes remained
outside those notification frames. The 106 status messages carried only four
nozzle temperature fields and 30 heartbeat timestamps. Counts per nozzle were
76, 78, 69 and 83. A single message can carry multiple temperatures. No
filament, mapping, inventory or operation fields appeared. The decoder reported
zero gaps and zero partial frames. Five standalone/paired native runtime replay
cases also passed with the measured 2.882 s clock offset.

### Remaining Klipper CPU in paired idle

The 15 s GIL profile contained 120 weighted samples in openACE's full status
builder. Of these, 63 came through the WM+ legacy nozzle status read. Another
57 came directly through Klipper webhooks. These are stack samples and cannot
be interpreted as call counts or CPU percentage points.

The staged WM+ change uses the compact session, configuration revision, job
and operation for the display's nozzle-edit availability. The command handler
still reads the current full owner status at dispatch. A focused regression
exercised an idle display, a missing operation field, and an owner busy at
command time. Attribution of the direct webhook caller and the on-printer CPU
effect of this follow-up remain open.

The nozzle-status follow-up was installed on the shared standby printer after
the backend suite passed. Installation preserved printer configuration and
filament data and verified the native GUI and status synchronization. In two
consecutive 30 s captures, Klipper used 42.90% and 42.10% of one core, the
native screen 45.23% and 44.87%, and Moonraker 15.33% and 14.70%. The earlier
subscription build measured Klipper at 55.43% and 53.20%. The before and after
runs used the same native library. These are short standby samples from
different service lifetimes rather than alternated trials.

The post-install 18 s GIL profile contained zero full openACE samples nested
under nozzle status and 86 direct webhook samples (365 weighted samples
overall). The pre-install 12 s profile contained 52 nested and 69 direct
samples (346 overall). The unequal windows support identifying the removed
call path; direct sample counts alone do not measure a rate change.

The installed WM+ remote viewer and Python bridge matched the audited delivery
files by SHA-256. Their state stream carries remote-touch enablement and
backlight level. The fallback for browsers without EventSource reads the same
bridge state. Neither path subscribes to the Klipper openace object. The stock
native client and other Moonraker clients require independent attribution.

In that same 365-sample post-install capture, 87 samples entered the full
wm_material status builder directly from Klipper's webhook query. Its nozzle
settings accounted for 22, and unit-removal status, dryer status, and print
cancel status accounted for nine each. These 87 are separate from the 86
direct full openACE samples. A client attribution comparison should check both
objects. Dropping either object from the public API would affect existing
clients and is unnecessary for this measurement.

On the openACE agent's ACE2 emulator, avoiding repeated settings resolution
reduced the median time per legacy status read from 765.07 to 726.28 µs
(5.1%). The benchmark alternated five batches of 1,200 reads per version
on identical producer state and checked matching output. This is a local
producer optimization. The earlier profile windows predate it. The dashboard benchmark near the top of this report covers the later openACE overlay.

A later 12 s Moonraker egress trace identified two recipients of legacy
openACE and wm_material changes. One was a direct LAN client. The other used
a loopback connection owned by nginx (worker PID 1225, fd 15) to Moonraker
(PID 956, fd 10). Neither connection belonged to the native screen. Each
received 48 status writes containing wm_material, of which 12 also carried
openACE. The frontend applications behind these sockets remain unidentified.

A 20-second kernel task-clock sample of the native screen collected 766 user
instruction pointers across its threads. Of these, 535 were in the stock
client executable, 98 in the WM+ screen library, 104 in libc and 29 in other
runtime libraries. Runtime-library samples cannot be assigned to a caller
without call stacks. These counts indicate where execution occurred and do
not estimate the cost of removing a component.
