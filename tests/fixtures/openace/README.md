# Public compatibility contract fixtures

`compatibility-v1.json` is the public declaration supplied by the openACE owner
on 2026-11-14, copied from the explicitly shared
`unload-guidance-20261114/source/openace/compatibility.json` review artifact.
SHA-256: `e7f14d641940573ac896eb6c506649fcdb5311d7caa2cdf150e90a0569faa45d`.

It declares the six public APIs consumed by this WM candidate: printer services,
unit management, filament services, manual filament metadata, drying and print
control. It describes API shapes, discovery and configuration ownership; it
requires runtime admission and does not qualify combined installation.

`compatibility-v1-legacy.json` retains the earlier declaration from
`filament-facade-20261114`. It lacks four now-consumed APIs and is rejected by
current compatibility checks. Both fixtures are read as JSON without importing
openACE code. Producer qualification flags cannot bypass WM installation tests.

`docking-refusal-v1.json` records the public review and result from the first
physical WM/openACE integration attempt, request `integration-h1-unload-1`.
Head selection failed before filament withdrawal. The result was obtained through
public cancellation after the synchronous execution error. Its identifiers are
kept to verify exact request correlation. This is protocol evidence, not a
mechanical simulation or proof of successful cancellation/cleanup. The consumer
test checks retention and no replay with the recorded result available or absent.

`live-screen-manual-draft.json` and `live-screen-unit-draft.json` are the owner's
explicit public emulator exports from `validation-20261124`, copied without
changing their opaque sessions or values. They cover manual idle/M600 and ACE
idle, unreadable-slot and disconnected-unit observations. They are inputs to the
offline paired screen-reader prototype, not installed-printer acceptance. The
`openace_live` UUID is unrelated to the legacy full report's integer session;
`config_revision` does not establish general inventory invalidation.

`paired-producer-screen-replies.json` contains three observations from one
openACE producer session. They include the initial subscription fields, later
deltas, and correlated replies to the WM+ configuration and visible inventory
queries. With continuous slot presence, the tag changes from green to blue and
then clears. The producer exported these public fields with SHA-256
`e75b1869bbb9ea4919d0f2f28d4d90cf07d71855015a78a37203a2b94f4767a7`.

The producer export `paired-management-revision-replies.json` covers candidate
attach/detach and replacement A/B/clear in two independent sessions. Each
subscription change includes the corresponding visible-page query reply.
The export SHA-256 is `3b3cfb5afffb7598d77aa96465cbe682d5686dfd094f301c02ad53960c558852`.

`openace_progress.running.json`, `openace_progress.complete.json` and
`openace_progress.retry.json` are copied unchanged from the openace-status-v1
contract (openACE `docs/contracts/openace-status-v1/`, 2026-11-30). They drive
the tests for openACE activity the screen did not start.
SHA-256: `7261bf2800a031000742359a5bd36955b577edde16d26faa023ce9015a875ba8` (running),
`1e75ab90c9e088e84fb038a247ab021d3c798d68cb530e495554d0b148fb748b` (complete),
`2272c047727d006dea42fae4e0098aa8817564b6562f2024b8a2102fbf5ae81c` (retry).

`openace_ui.unit_identity.json`, `openace_ui.absent_unit_paused.json` and
`openace_editor.unit_identity.json` are derived from openACE's status code at
`fd83cfd` (wip/a1-uid, unit-is-its-UID), not exported by a producer:
`openace/binding/ui_status.py` `build_ui` and `klipper/extras/openace.py`
`_editor_state` / `_refresh_candidates`. ACE A (`ace0`, UID recorded) is
unplugged; ACE B (`ace1`) has records but no recorded identity
(`unidentified: true`); a never-seen ACE on A's cable is a candidate with its
`uid` and the next free letter (C); A's own UID on another port is a candidate
row before its handover opens it. The paused fixture is `build_ui` with
`unit_lost` set for the absent ACE A.
The editor fixture's third candidate has `uid: null`: an ACE plugged in whose
UID openACE has not confirmed yet (shown as identifying, not adoptable).
`openace_ui.unit_identity_rows.json` is the same state with the unit-row
fields openACE announced on 2026-12-06 (`unidentified`, `error` as user text
or null); the final int-11 hash is not yet published.

`purge-rule-v2/vectors.json` is copied unchanged from openACE
`docs/contracts/purge-rule-v2/vectors.json` at `4f37909` (wip/purge03,
PURGE-03/04; schema `openace.purge-rule.v3`, 33 vectors). WM+ uses only its
material test: the hand-fed Load's cross-material purge follows the same base
type comparison (`purge_base_type` in `klipper_extras/wmp_filament_types.py`).
SHA-256: `c9fc5169b58f45d6e994f89dc0eda3ad5ce95813a21e5a47702c7d13b51de3a0`.
