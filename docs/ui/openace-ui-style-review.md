# openACE UI style review

Reviewed 13 November 2026 against the released WM+ native UI. This is a presentation and interaction review; protocol readiness is tracked in [release readiness](openace-release-readiness.md).

## Baseline

Keep the retained stock navigation, graphite surfaces, existing button and dropdown styles, orange selection, stock filament swatches, and text-only uppercase modal actions. Reuse the standalone filament editor and source cards rather than create ACE-specific alternatives.

The comparison used `native/stock_nozzle_editor.hpp`, `native/stock_ace_filaments.hpp` (also renders standalone external filament cards), and actual local acceptance captures `navigation-r188-filaments.jpg` and `navigation-r133-general-nozzle.jpg` under `analysis/validation/2026-11-12-managed-audit`. These captures are local evidence, not distributed documentation assets. Earlier `docs/ui/mockups` and the browser controller preview are not the released interface or native visual acceptance.

## Findings and changes

| Surface | Finding | Resolution / remaining work |
| --- | --- | --- |
| Unit/slot overview | Cards already share standalone source-card rendering, fonts, swatches, and stock styles. Unit headers add connection status and management actions. | Preserve this presentation. Verify long unit names and multiple units at native resolution. |
| Discovery and adoption | Adoption had filled mixed-case header buttons and no separator, unlike the production nozzle/source editors. | Use uppercase text-only modal actions and a separator. Adoption status and slot review remain separate steps. |
| Installed, no units | External rows could hide the only no-unit explanation. | Show connection/setup guidance above external sources when openACE is present and no unit or discovery candidate exists. Standalone gets no ACE message. The render cache includes backend ownership so switching to standalone cannot retain ACE guidance. |
| Unit configuration | Cancel/Save and quick-assignment Cancel did not match other modal headers. | Reuse text-only header actions, with a separator below the editable name. Preserve the name edit affordance. |
| Slot-to-head routing | An unknown assignment displayed Head 1 in the dropdown while a separate caption said Unassigned. | Add an explicit Unassigned option. Opening a selector cannot imply or commit Head 1. The editor lists added/changed/removed tool IDs before Save; dispatch must match that review. Name edits use a separate save. |
| Filament identity | Brand/material/colour and load editing already use the same production editor and stock dropdown/palette treatment. | Preserve. Verify long brands, unknown identity, imported profiles, stale context, and load-temperature notices with final native rendering. |
| Unit removal | The screen exposed development language: “Preview only” and “backend removal plan.” | Show exact reviewed tool routes, retain unrelated tool numbers, and use the established header confirmation/cancel actions. Enable Remove only with the reviewed public capability and unchanged identity context; show a refusal reason otherwise. Host native event/readback tests pass; visual hardware acceptance remains. |
| Replacement | Native review now reuses the adoption modal and text-only header actions. | Show accepted and observed device identities, bind Accept to the current observation, and retain progress until exact persisted identity readback. Final native pixel/touch acceptance remains outstanding. |
| Drying | The wired per-unit dialog uses the existing modal header and temperature keypad. It distinguishes accepted commands from live dryer state. | Show live readings, supported limits, duration and Start/Stop; disable unavailable controls. Verify four-digit duration entry, long fault text and thermal-state presentation on hardware. |
| Error/stale states | Cards distinguish disconnected from unavailable status; cancellation is retained on stale snapshots. Some operation messages come directly from the backend. | Retain stale dismissal and guards. Review final backend messages for user-readable wording, length, and recovery instructions. |

## Verification and remaining visual acceptance

Validation: `python -m pytest -q tests/test_unified_ui.py -k native_lvgl_lifetimes_and_scroll` passed (1 test; 42 deselected). The C++ harness compiled with `-Wall -Wextra -Werror`.

The native lifecycle harness exercises actual native component construction through fake LVGL objects. It checks dropdown selection, capability-gated atomic assignment Save, separate name/routing edits, persisted mapping readback after a lost response, adoption dispatch and readback, stale dismissal, unsupported dryer controls, scroll restoration, and modal ownership. It does not rasterize native fonts, shadows, clipping, or touch targets.

No printer was contacted or deployment performed for this review. No local native rasterizer was found; the HTML preview is a controller/layout harness and cannot establish native visual parity. Before release, inspect the actual native UI with fixed sample data and disconnected actions, covering:

- openACE absent; present with no unit; discovered candidate; adoption pending/failed/unknown/completed;
- one and multiple units, long names, disconnected units, absent slots, unknown identity;
- assigned/unassigned slots, quick assignment, cancellation and stale status;
- source identity editing and load/unload review;
- removal impact review and device replacement;
- drying unknown/off/running/error states on hardware, including keypad and long status text.

Take/Dock availability and shared movement coordination belong to functional integration; this review does not disable them because openACE is installed.

Coordinated Load/Unload observation uses the existing head screen's distance
control area for a short progress message while the helper holds the operation.
The distance buttons return when the hold clears. Manual movement, temperature
and identity controls are disabled while held; material provenance stays in its
existing position. Waiting, stopping, uncertain results and stale printer status
have distinct text. ACE Load/Unload uses the existing filament procedure dialog
with uppercase text actions. Close dismisses the dialog; Stop interrupts the
operation. Continue appears only for an offered operator action. The head
screen's existing Result button reopens the retained operation without submitting
another load or unload. Review, execution, continuation and refresh are wired
through the WM helper. Visual clipping and touch acceptance still require native
visual qualification.

## Loading-temperature follow-up review

The independent read-only follow-up found and then re-reviewed four corrected
issues: preserve same-material profile bounds when temperature is missing; permit
explicit temperatures for custom materials without a built-in default; retain an
unsaved temperature when the same material is selected again; and show the resolved
default and allowed keypad range. No remaining substantive defect was found in
that focused source review. Tests and native rendering were not independently
exercised by the reviewer; hardware visual/touch acceptance remains pending.
Minor polish remains: invalid input replaces the range caption with a generic
rejection message. Closing/reopening restores the caption.

## Refactored upstream alignment

The refactor port retains upstream's shared `StockProgressPanel`, dialog/backdrop
and stock widget helpers. Coordinated Load/Unload projects its public receipt
into that panel, retaining explicit Continue and Stop actions. Cancellation uses
the shared progress dialog and preserves restored owner explanations. The newer
standalone nozzle draft/save and identification behavior remains intact.

All 49 native host checks pass for the port, including widget lifetime, scrolling,
stale receipts and transport. These checks do not replace the native visual and
touch acceptance described above. See [port verification](openace-refactor-port.md)
for the base, isolated branch and remaining release qualification.
