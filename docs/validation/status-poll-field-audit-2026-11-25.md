# Installed WM+ screen polling field audit — 25 November 2026

The screen is not receiving 16 KB of new information each second. It is repeatedly transferring mostly unchanged snapshots. In a passive 30-second capture, only six scalar status values changed: four nozzle temperatures, a dryer sample-age counter and an openACE transport-ID counter. This is overfetch in the current WM+ reader, with additional WM+ publication work behind it.

## Measured scope

- Actual installed native client PID: `517569`; SHA256 `ca322bc9af57fb1dab3c312659f19ec056069639dd9fab92d6be49279a8b4fbd`.
- Capture: 27 requests and 27 complete HTTP 200 responses in a fixed 30-second request window, with final replies drained. Zero invalid or incomplete responses. The diagnostic injected no requests.
- Exactly one request family: combined object status. No configuration refresh, file lookup, filament-details request or object discovery occurred in this settled idle window.
- Response bodies: **486,885 bytes / 30 seconds = 16,229.5 B/s**. Average body: **18,032.78 bytes**; observed rate: **0.9 replies/s**, rather than exactly one request/s.
- Response headers plus bodies: **16,414.0 B/s**. Request traffic: **1,667.7 B/s separately**, largely the repeated 1,700+ character field-selector URL.
- The printer reported ready/standby, all four nozzle targets zero. The measurement does not establish what changes during motion, printing, recovery or a visible editor.
- This audits the installed polling-trim build. The newer compact HTTP candidate and subscription prototypes are offline and did not participate. Producer/configuration/homing hashes match the completed installation comparison.

## Bytes by object

Bytes below are measured from the actual response text, including its whitespace and escaping. “Member” includes the object name, colon and value, but excludes the enclosing comma. The remaining envelope/commas are accounted for separately. Compact JSON sizes from earlier notes are smaller and must not be substituted for wire sizes.

| Object | Mean value bytes/reply | Mean member bytes/reply | Member bytes/s | Changed across 27 replies? |
| --- | ---: | ---: | ---: | --- |
| `webhooks` | 18.00 | 30.00 | 27.00 | No |
| `print_stats` | 36.00 | 51.00 | 45.90 | No |
| `toolhead` | 24.00 | 36.00 | 32.40 | No |
| `extruder` | 58.96 | 70.96 | 63.87 | Yes |
| `extruder1` | 59.00 | 72.00 | 64.80 | Yes |
| `extruder2` | 58.96 | 71.96 | 64.77 | Yes |
| `extruder3` | 58.93 | 71.93 | 64.73 | Yes |
| `wm_material` | 4,848.04 | 4,863.04 | 4,376.73 | Yes |
| `wmp_case_light` | 38.00 | 56.00 | 50.40 | No |
| `gcode_button Door_button1` | 20.00 | 49.00 | 44.10 | No |
| `gcode_button Door_button2` | 20.00 | 49.00 | 44.10 | No |
| `wmp_recovery` | 1,645.00 | 1,661.00 | 1,494.90 | No |
| `openace` | 10,859.00 | 10,870.00 | 9,783.00 | Yes |

Object members account for about 17,951.89 bytes/reply. JSON envelope and separators account for the remaining 80.89 bytes/reply. openACE is about 60% of response-body bytes; WM+ material about 27%; WM+ recovery about 9%.

## What actually changed

There were 120 selected object fields. **114 never changed**, accounting for **83.77% of selected-field member bytes**. Even the six changing fields mostly contain unchanged data: for example, the entire 2,419-byte `openace.devices` value repeats when one integer changes.

The full status contained 674 terminal values, counting empty objects/arrays as terminals. Only these six scalar paths changed; all other terminals remained equal. The response envelope’s `eventtime` also changes and is outside this status-field count.

| Status path | Adjacent-reply changes (26 comparisons) | Meaning / screen need |
| --- | ---: | --- |
| `extruder.temperature` | 26 | Actual nozzle temperature; appropriate live display data. |
| `extruder1.temperature` | 22 | Actual nozzle temperature; appropriate live display data. |
| `extruder2.temperature` | 21 | Actual nozzle temperature; appropriate live display data. |
| `extruder3.temperature` | 23 | Actual nozzle temperature; appropriate live display data. |
| `wm_material.dryers.ace0.sample_age_s` | 26 | Age of the last dryer sample. No direct numeric display consumer found; the whole dryer record enters the material-pane redraw signature. |
| `openace.devices.units.ace0.ids_remaining` | 11 | Driver transport-ID budget. No normal WM+ display/control consumer found; diagnostics on demand. |

This does not mean an unchanged state can be ignored forever. Prompt clears, runout, connection loss, cancellation, loaded-source changes and unresolved faults still need prompt delivery. They need change notifications and liveness, not repeated transfer of their entire surrounding configuration.

## What the large structures contain

- **`openace.management` — 3,895 bytes/reply, unchanged:** capability declarations, adoption candidates, registered-unit/head/source settings, and identity settings. It combines configuration, management views and filament identities in one tree.
- **`openace.devices` — 2,419 bytes/reply:** unit connection/device identity/port information, driver state/counters, sensors, abort/stop observations, adaptive-swap/load-verification/pause records. Only `ids_remaining` changed in this capture. Connection/fault changes matter; the full diagnostic tree does not belong in routine screen traffic.
- **`openace.heads` — 808 bytes/reply, unchanged:** head IDs, heater/index/configuration, sensor references and physical/loaded observations. Separate static head configuration from compact current observations.
- **`wm_material.nozzles` — 720 bytes/reply, unchanged:** four saved and active nozzle geometries/materials plus apply/restart/error flags. Saved settings and live apply flags have different update needs.
- **`wm_material.filament_loaded` + `filament_presence` — 1,316 bytes/reply, unchanged:** two four-head records containing overlapping physical/loaded observations, repeated session strings and identity records. ACE-owned identity must stay authoritative in openACE; WM+ still owns its physical sensor observations.
- **`openace.inventory` — 599 bytes/reply, unchanged:** per-slot material, color, temperatures, name/vendor/line/color name, spool/weight and identity source. Needed for visible material/preview views, not hidden idle polling. An RFID identity can change while occupancy and configuration revision remain unchanged; refresh/invalidation must cover that.
- **`openace.manual_flow` — 596 bytes/reply, unchanged:** version/availability/reason, context/tool/head/source/change ID, identity/loaded data, temperature/prime/presence/mounting, correction/purge/completion fields. The captured flow is unavailable, yet its entire schema repeats.
- **`openace.unit_settings` — 481 bytes/reply, unchanged:** effective settings and their origin/override information for ACE configuration.
- **`openace.loaded` — 427 bytes/reply, unchanged:** four authoritative loaded/unknown records, with destination/identity/evidence/verification. Current loaded/source state belongs in live state; it should not require the full report.
- **`wmp_recovery.probe_editor` — 408 bytes/reply, unchanged:** editor protocol/session/request/state, stop/save-review flags and diagnostic/binding/Z data while idle.
- **`openace.filament_repair` — 370 bytes/reply, unchanged:** an unresolved repair episode, head, operation/phase/position/blocking/reason information. Keep an always-visible compact warning; obtain the complete repair record when reviewed.
- **`wm_material.unit_removal_previews` — 249 bytes/reply, unchanged:** a generated removal review with backend session/revision, affected tools, permission and reason. Background status publication generates this even with the removal view closed.
- **Other `wmp_recovery` records:** calibration save outcome, checkpoint/ticket/protocol declarations, scrub/progress/nozzle-touch and identification state. Most were idle or historical; all 21 recovery fields were unchanged.
- Numerous empty operation objects, nulls, protocol integers, repeated session/revision strings and repeated JSON keys contribute additional bytes and parsing. Four older operation receipts are already omitted from this settled HTTP request and merged from the screen’s receipt cache; that optimization does not cover all remaining operation/configuration trees.

## Existing stock WebSocket traffic

A separate ten-second passive capture of the same native process found an existing persistent stock WebSocket: **21,948 server TCP payload bytes (2,194.8 B/s)**, 41 `notify_status_update` and 10 `notify_proc_stat_update` frames. Decoded status fields were:

| Field | Notifications containing it |
| --- | ---: |
| `extruder.temperature` | 29 |
| `extruder2.temperature` | 24 |
| `extruder3.temperature` | 28 |
| `heater_bed.temperature` | 12 |
| `toolhead.estimated_print_time` | 41 |
| `custom_hall.Raw` | 16 |
| `extruder1.temperature` | 27 |

This stream already sends status deltas. It overlaps the four heater temperatures polled by WM+. Its initial subscription was not captured, so the observed field list is not its complete subscription contract. Frame counts are lower bounds for decoded complete uncompressed text frames; TCP payload bytes include WebSocket framing. The windows differ, so the HTTP and WebSocket figures are not one synchronized total. Do not disable the stock subscription until its consumers are mapped.

## Complete selected-field ledger

Every selected field in the actual HTTP responses is listed below. Sizes are mean **field values in wire JSON**, excluding the field name/colon/comma. “Changes” counts adjacent replies, not backend events. Suggested policy is a design recommendation, not a deployed behavior change.

### `webhooks`

| Field | Value bytes/reply | Changes | Recommended delivery |
| --- | ---: | ---: | --- |
| `state` | 7.00 | 0 | Live state; send changes, not repeated snapshots. |

### `print_stats`

| Field | Value bytes/reply | Changes | Recommended delivery |
| --- | ---: | ---: | --- |
| `state` | 9.00 | 0 | Live state; send changes, not repeated snapshots. |
| `filename` | 2.00 | 0 | Live state; send changes, not repeated snapshots. |

### `toolhead`

| Field | Value bytes/reply | Changes | Recommended delivery |
| --- | ---: | ---: | --- |
| `extruder` | 10.00 | 0 | Live state; send changes, not repeated snapshots. |

### `extruder`

| Field | Value bytes/reply | Changes | Recommended delivery |
| --- | ---: | ---: | --- |
| `temperature` | 4.96 | 26 | Live: heater temperature, target or extrusion readiness; send deltas. |
| `target` | 3.00 | 0 | Live: heater temperature, target or extrusion readiness; send deltas. |
| `can_extrude` | 5.00 | 0 | Live: heater temperature, target or extrusion readiness; send deltas. |

### `extruder1`

| Field | Value bytes/reply | Changes | Recommended delivery |
| --- | ---: | ---: | --- |
| `temperature` | 5.00 | 22 | Live: heater temperature, target or extrusion readiness; send deltas. |
| `target` | 3.00 | 0 | Live: heater temperature, target or extrusion readiness; send deltas. |
| `can_extrude` | 5.00 | 0 | Live: heater temperature, target or extrusion readiness; send deltas. |

### `extruder2`

| Field | Value bytes/reply | Changes | Recommended delivery |
| --- | ---: | ---: | --- |
| `temperature` | 4.96 | 21 | Live: heater temperature, target or extrusion readiness; send deltas. |
| `target` | 3.00 | 0 | Live: heater temperature, target or extrusion readiness; send deltas. |
| `can_extrude` | 5.00 | 0 | Live: heater temperature, target or extrusion readiness; send deltas. |

### `extruder3`

| Field | Value bytes/reply | Changes | Recommended delivery |
| --- | ---: | ---: | --- |
| `temperature` | 4.93 | 23 | Live: heater temperature, target or extrusion readiness; send deltas. |
| `target` | 3.00 | 0 | Live: heater temperature, target or extrusion readiness; send deltas. |
| `can_extrude` | 5.00 | 0 | Live: heater temperature, target or extrusion readiness; send deltas. |

### `wm_material`

| Field | Value bytes/reply | Changes | Recommended delivery |
| --- | ---: | ---: | --- |
| `extruder_service` | 2.00 | 0 | Compact active/unresolved operation state live; terminal result/details by receipt revision or view demand. |
| `extruder_service_protocol` | 1.00 | 0 | Capability metadata by session/version. |
| `extruder_service_ready` | 4.00 | 0 | Current readiness hint on relevant view; retain tiny global hold/error summary. Commands revalidate. |
| `extruder_service_reverse` | 5.00 | 0 | Current readiness hint on relevant view; retain tiny global hold/error summary. Commands revalidate. |
| `extruder_service_reverse_heads` | 52.00 | 0 | Current readiness hint on relevant view; retain tiny global hold/error summary. Commands revalidate. |
| `extruder_service_reverse_reason` | 2.00 | 0 | Current readiness hint on relevant view; retain tiny global hold/error summary. Commands revalidate. |
| `filament_service` | 2.00 | 0 | Compact active/unresolved operation state live; terminal result/details by receipt revision or view demand. |
| `filament_service_protocol` | 1.00 | 0 | Capability metadata by session/version. |
| `filament_service_hold` | 5.00 | 0 | Live unresolved hold/error summary, with explicit clear. |
| `filament_service_error` | 2.00 | 0 | Live unresolved hold/error summary, with explicit clear. |
| `screen_receipt_revision` | 1.00 | 0 | Small live lifetime/generation/revision token; send changes. |
| `available` | 4.00 | 0 | Current readiness hint on relevant view; retain tiny global hold/error summary. Commands revalidate. |
| `session_id` | 34.00 | 0 | Small live lifetime/generation/revision token; send changes. |
| `command_generation` | 1.00 | 0 | Small live lifetime/generation/revision token; send changes. |
| `identity_revision` | 66.00 | 0 | Small live lifetime/generation/revision token; send changes. |
| `identity_writable` | 4.00 | 0 | Current readiness hint on relevant view; retain tiny global hold/error summary. Commands revalidate. |
| `afc_metadata` | 124.00 | 0 | Split: owner/error live; declined-command name list is metadata. |
| `attachment` | 30.00 | 0 | Live mounted-head/empty/unknown state. |
| `filament_request_sequence` | 1.00 | 0 | Small live lifetime/generation/revision token; send changes. |
| `toolhead_request_sequence` | 1.00 | 0 | Small live lifetime/generation/revision token; send changes. |
| `toolchange_pause` | 2.00 | 0 | Compact active/unresolved operation state live; terminal result/details by receipt revision or view demand. |
| `print_submission` | 2.00 | 0 | Compact active/unresolved operation state live; terminal result/details by receipt revision or view demand. |
| `print_preparation` | 2.00 | 0 | Compact active/unresolved operation state live; terminal result/details by receipt revision or view demand. |
| `print_cancel_resolution` | 2.00 | 0 | Compact active/unresolved operation state live; terminal result/details by receipt revision or view demand. |
| `recovery_resolution` | 2.00 | 0 | Compact active/unresolved operation state live; terminal result/details by receipt revision or view demand. |
| `recovery_submission` | 2.00 | 0 | Compact active/unresolved operation state live; terminal result/details by receipt revision or view demand. |
| `recovery_attempt` | 2.00 | 0 | Compact active/unresolved operation state live; terminal result/details by receipt revision or view demand. |
| `recovery_restore_error` | 2.00 | 0 | Live unresolved hold/error summary, with explicit clear. |
| `recovery_temperatures` | 2.00 | 0 | Compact active/unresolved operation state live; terminal result/details by receipt revision or view demand. |
| `profile_import` | 17.00 | 0 | Omit from this release hot path: projected feature is explicitly deferred. |
| `print_request_sequence` | 1.00 | 0 | Small live lifetime/generation/revision token; send changes. |
| `filament_presence` | 609.00 | 0 | Live physical/loaded summary; avoid repeated per-head session and identity trees; ACE identity remains ACE-owned. |
| `filament_loaded` | 707.00 | 0 | Live physical/loaded summary; avoid repeated per-head session and identity trees; ACE identity remains ACE-owned. |
| `paused_filament` | 59.00 | 0 | Compact active/unresolved operation state live; terminal result/details by receipt revision or view demand. |
| `paused_toolhead_actions` | 41.00 | 0 | Compact active/unresolved operation state live; terminal result/details by receipt revision or view demand. |
| `resume_progress` | 2.00 | 0 | Compact active/unresolved operation state live; terminal result/details by receipt revision or view demand. |
| `filament_position` | 32.00 | 0 | Current readiness hint on relevant view; retain tiny global hold/error summary. Commands revalidate. |
| `nozzles` | 720.00 | 0 | Split: saved profiles/geometry by revision; pending/apply-error flags live. |
| `nozzle_save` | 2.00 | 0 | Compact active/unresolved operation state live; terminal result/details by receipt revision or view demand. |
| `nozzle_revision` | 66.00 | 0 | Small live lifetime/generation/revision token; send changes. |
| `nozzle_settings_protocol` | 1.00 | 0 | Capability metadata by session/version. |
| `filament_runout_protocol` | 1.00 | 0 | Capability metadata by session/version. |
| `physical_mapping` | 12.00 | 0 | Standalone print-mapping context; not needed for ACE-owned idle display. |
| `toolhead_service_available` | 4.00 | 0 | Current readiness hint on relevant view; retain tiny global hold/error summary. Commands revalidate. |
| `toolhead_paused_available` | 4.00 | 0 | Current readiness hint on relevant view; retain tiny global hold/error summary. Commands revalidate. |
| `tool_map_protocol` | 1.00 | 0 | Capability metadata by session/version. |
| `tool_map_available` | 4.00 | 0 | Current readiness hint on relevant view; retain tiny global hold/error summary. Commands revalidate. |
| `tool_map_operation` | 2.00 | 0 | Compact active/unresolved operation state live; terminal result/details by receipt revision or view demand. |
| `unit_removal_protocol` | 1.00 | 0 | Capability metadata by session/version. |
| `unit_removal_available` | 4.00 | 0 | Current readiness hint on relevant view; retain tiny global hold/error summary. Commands revalidate. |
| `unit_removal_operation` | 2.00 | 0 | Compact active/unresolved operation state live; terminal result/details by receipt revision or view demand. |
| `unit_removal_previews` | 249.00 | 0 | Explicit unit-removal review/view demand; no background preview generation. |
| `unit_removal_error` | 2.00 | 0 | Live unresolved hold/error summary, with explicit clear. |
| `dryer_protocol` | 1.00 | 0 | Capability metadata by session/version. |
| `dryers` | 321.04 | 26 | Live active/error summary; visible dryer observations; limits by session. Sample age should not force full-view rebuilding. |
| `dryer_operations` | 2.00 | 0 | Compact active/unresolved operation state live; terminal result/details by receipt revision or view demand. |
| `openace_print_control` | 131.00 | 0 | Compact active/unresolved operation state live; terminal result/details by receipt revision or view demand. |
| `openace_print_cancel` | 2.00 | 0 | Compact active/unresolved operation state live; terminal result/details by receipt revision or view demand. |
| `nozzle_edit_ready` | 4.00 | 0 | Current readiness hint on relevant view; retain tiny global hold/error summary. Commands revalidate. |
| `nozzle_edit_reason` | 2.00 | 0 | Current readiness hint on relevant view; retain tiny global hold/error summary. Commands revalidate. |

### `wmp_case_light`

| Field | Value bytes/reply | Changes | Recommended delivery |
| --- | ---: | ---: | --- |
| `enabled` | 4.00 | 0 | Live state; send changes, not repeated snapshots. |
| `policy_version` | 1.00 | 0 | Live state; send changes, not repeated snapshots. |

### `gcode_button Door_button1`

| Field | Value bytes/reply | Changes | Recommended delivery |
| --- | ---: | ---: | --- |
| `state` | 9.00 | 0 | Live state; send changes, not repeated snapshots. |

### `gcode_button Door_button2`

| Field | Value bytes/reply | Changes | Recommended delivery |
| --- | ---: | ---: | --- |
| `state` | 9.00 | 0 | Live state; send changes, not repeated snapshots. |

### `wmp_recovery`

| Field | Value bytes/reply | Changes | Recommended delivery |
| --- | ---: | ---: | --- |
| `z_reference_valid` | 5.00 | 0 | Compact live state/error; delta when changed. |
| `homing` | 5.00 | 0 | Compact live state/error; delta when changed. |
| `calibration_failed` | 2.00 | 0 | Compact live state/error; delta when changed. |
| `calibration_active` | 5.00 | 0 | Compact live state/error; delta when changed. |
| `calibration_active_reason` | 2.00 | 0 | Compact live state/error; delta when changed. |
| `probe_editor` | 408.00 | 0 | Live activity/hold/progress summary; fetch full workflow record when active or reviewed. |
| `calibration_session` | 34.00 | 0 | Lifetime token on initial bind/restart. |
| `calibration_checkpoint` | 2.00 | 0 | Receipt/review demand or changed revision; preserve unresolved outcomes. |
| `calibration_save_result` | 181.00 | 0 | Receipt/review demand or changed revision; preserve unresolved outcomes. |
| `calibration_attempt_protocol` | 1.00 | 0 | Capability metadata by session/version. |
| `calibration_ticket_protocol` | 1.00 | 0 | Capability metadata by session/version. |
| `calibration_cancel_protocol` | 1.00 | 0 | Capability metadata by session/version. |
| `homing_operation_protocol` | 1.00 | 0 | Capability metadata by session/version. |
| `homing_raw_protocol` | 1.00 | 0 | Capability metadata by session/version. |
| `calibration_checkpoint_protocol` | 1.00 | 0 | Capability metadata by session/version. |
| `calibration_next_ticket` | 3.00 | 0 | Receipt/review demand or changed revision; preserve unresolved outcomes. |
| `calibration_attempt` | 2.00 | 0 | Live activity/hold/progress summary; fetch full workflow record when active or reviewed. |
| `nozzle_scrub` | 89.00 | 0 | Live activity/hold/progress summary; fetch full workflow record when active or reviewed. |
| `calibration_progress` | 95.00 | 0 | Live activity/hold/progress summary; fetch full workflow record when active or reviewed. |
| `nozzle_touch` | 77.00 | 0 | Live activity/hold/progress summary; fetch full workflow record when active or reviewed. |
| `identification` | 186.00 | 0 | Live activity/hold/progress summary; fetch full workflow record when active or reviewed. |

### `openace`

| Field | Value bytes/reply | Changes | Recommended delivery |
| --- | ---: | ---: | --- |
| `session_id` | 6.00 | 0 | Live lifetime/correlation; send on initial bind/restart. |
| `management` | 3,895.00 | 0 | Split: capabilities/configuration by revision; identity/discovery on visible demand. |
| `heads` | 808.00 | 0 | Split: compact sensor/loaded state live; physical configuration by revision. |
| `units` | 102.00 | 0 | Registered-unit metadata by configuration revision. |
| `default_tool_map` | 290.00 | 0 | Configuration/review by revision; retain distinct active job map. |
| `inventory` | 599.00 | 0 | Visible material/preview demand; RFID changes need identity invalidation, not just config revision. |
| `loaded` | 427.00 | 0 | Live loaded/source/verification state; identity follows source changes. |
| `devices` | 2,419.00 | 11 | Split: connection/fault summary live; transport counters and diagnostics on demand. |
| `filament_repair` | 370.00 | 0 | Live unresolved repair summary; detailed record on review. |
| `blocked_tools` | 2.00 | 0 | Live block/unblock state. |
| `operation` | 4.00 | 0 | Live operation state and explicit null clear. |
| `config_revision` | 1.00 | 0 | Live revision token; fetch changed configuration only. |
| `job` | 168.00 | 0 | Live job state and active-map revision; details on demand. |
| `material_change_prompt` | 4.00 | 0 | Live prompt and explicit null clear; must work with material page closed. |
| `manual_flow` | 596.00 | 0 | Live active flow/progress/clear; inactive schema and plans need not repeat. |
| `unit_discovery` | 173.00 | 0 | Adoption/replacement view demand; lightweight discovery-change indication if needed on Home. |
| `unit_settings` | 481.00 | 0 | Configuration by revision and setup-view demand. |
| `identity_persistence` | 4.00 | 0 | Capability/persistence metadata by session/revision. |
| `capabilities` | 181.00 | 0 | Capability metadata by session/revision; never command permission. |

## Change-driven design

Use one WM+-owned persistent Moonraker subscription instead of recurring HTTP snapshots. This is a current-state subscription, not a FIFO backlog of old screen snapshots. Keep commands and their correlated results on the existing command interfaces.

1. **Initial synchronization:** discover optional capabilities once, subscribe to the supported thin screen objects, and accept a complete initial cohort before displaying actionable state. With openACE absent, subscribe only to standalone WM+ capabilities. Older producers retain a clearly identified compatibility path.
2. **Cheap backend publication:** maintain small immutable/versioned screen records from WM+ state transitions, source observations and explicit invalidation hooks. `get_status` returns the current small record; it must not build the legacy snapshot, enumerate every procedure, generate removal previews, scan files, hash configuration or reread unchanged identity trees. External configuration changes need a defined invalidation mechanism outside the hot read path.
3. **Deltas:** publish changed top-level state fields only. Separate operation, loaded/source, readiness, fault and connection fields so one temperature/counter change does not resend a large nested object. Klipper compares top-level fields; a single large nested `live` dictionary would still resend that whole dictionary on any contained change. Keep a stable key set including explicit nullable clears, request known fields explicitly, and replace changed dictionaries/lists instead of mutating prior snapshots: the query helper retains previous values by reference. Send explicit null/empty clears. A driver diagnostic counter is not a screen-state revision.
4. **Metadata and details:** load revisioned configuration once; read procedure/removal/recovery reviews on explicit demand. Refresh visible ACE inventory on entry and while visible until an identity-change notification covers runtime/RFID edits. Occupancy and config revision alone are insufficient. Display refresh must not initiate RFID identification.
5. **Incremental UI:** decode incoming deltas into a retained model, mark affected sections dirty, and update only affected widgets. A heartbeat or dryer sample-age increment must not rebuild the material page, recalculate all identities or serialize the whole normalized model for equality checks.
6. **Liveness and reconnect:** use a small health/observation heartbeat with an explicit deadline. A delivery heartbeat does not prove fresh device sensor data. Socket loss, producer session changes, missing objects, malformed state or sequence gaps invalidate the affected state and trigger bounded full resynchronization. Do not replay motion commands on reconnect.
7. **Backpressure:** coalesce replaceable current-state updates per field. Preserve durable operation outcomes and unresolved warnings; recover those by revision/request ID if needed. Bound queues and snapshot sizes rather than letting stale screen messages accumulate.
8. **Measure the result:** compare request/notification counts, actual bytes, backend status-reader cost, model/projection/repaint work and process CPU, using the same visible page and producer pairing. Test prompt/fault clears, M600/RESUME, source swaps, visible RFID changes, openACE absence/older versions and restart/reconnect behavior.

Moonraker/Klipper subscriptions alone do not solve backend CPU: the retained Klipper query helper calls each subscribed object’s `get_status()` on its shared query cycle before selecting fields and computing deltas. A WebSocket subscription to the same expensive legacy objects would reduce transfer but continue constructing their snapshots. The thin producer and incremental consumer are both required. The existing offline publication draft also still calls its injected reader and serializes/copies the result during `get_status`; it is a schema/reconciliation prototype, not evidence that production CPU work is eliminated.

WM+ owns its cheap publication, native subscription/retained model, demand reads and GUI updates. openACE owns its cheap public observations and identity invalidation semantics. Agree public field meaning, lifetime, clears and metadata revisions; internal class/file designs remain each project’s responsibility. No change to these display contracts grants motion permission.

## Evidence and limits

Complete request text, 27 raw HTTP JSON replies, exact-span byte analysis, a readable first snapshot, a CSV of all 674 terminal values with first/last values, installed-source selectors/runtime/projection, analysis scripts and the separate stock-WebSocket capture are packaged locally at:

`/tmp/wmp-installed-poll-audit-20261125.tar.gz`

The archive manifest binds every evidence file by SHA256. Runtime identifiers and device paths are retained in the local evidence rather than repeated in this report. The report’s field sizes were read from the actual response text, not estimated by JSON reserialization. This is an idle traffic/content audit, not a new physical acceptance test or proof that any remaining CPU usage caused homing faults.

The compact HTTP reader and backend removal-lookup changes remain an offline intermediate build. They can isolate source-selection savings, but they are not the target architecture. The target is cheap change-driven publication and subscription with incremental rendering. No further printer activation is part of this audit.
