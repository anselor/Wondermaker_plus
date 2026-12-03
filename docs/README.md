# Documentation

Start with the [project README](../README.md) for compatibility, connection settings,
and installation.

## Guides

| Guide | Read it when you want to… |
|---|---|
| [Printer configuration](../config/README.md) | Install config, preserve calibration, or understand changed macros |
| [Troubleshooting](troubleshooting.md) | Recover from an MCU reset failure during setup |
| [Installation recovery](installation-recovery.md) | Understand how an interrupted install or uninstall is recovered |
| [Installation lifecycle](installation-lifecycle.md) | See what installs, updates and uninstall keep and remove |
| [R5 release notes](release-notes-r5.md) | See what changed compared with R4 |
| [Touchscreen in Fluidd](touchscreen.md) | View and control the physical screen from your browser |
| [Touchscreen patches](../client-preload/README.md) | Check Wi-Fi, fan, recovery, head-configuration protection, or light behavior |
| [Power-loss recovery](print-mesh-recovery.md) | Understand what recovery restores and what it cannot guarantee |
| [Input shaper](../klipper_backport/input_shaper/README.md) | See what the upstream Klipper shaper code changes |
| [Resonance tools](../utils/README.md) | Measure vibration and tune input shaping |
| [OrcaSlicer print options](orca-print-dialog-integration.md) | Set bed-leveling and timelapse behavior from the slicer |

## Firmware comparisons

The current configuration targets [System 1.1.13](firmware-1.1.13.md).
[1.1.12](firmware-1.1.12.md) and [1.1.08](firmware-1.1.08.md) describe earlier
integrations. Test counts and deployment results in those records belong to the
dates shown; they are not current installation instructions.

## Design and test records

- [WM+ software design for openACE](ui/wmplus-openace-software-design.md):
  shared printer operations, encapsulated integration, reuse and migration.
- [openACE integration and release readiness](ui/openace-release-readiness.md):
  the three directions of UI/ACE/printer communication, action-specific interfaces,
  WM+ backlog, shared contracts and joint release acceptance. This is the active openACE integration inventory. The
  [contract and delivery plan](ui/openace-contract-plan.md) specifies remaining
  exchanges, ownership, sequencing and acceptance criteria.
- [Unified physical-screen plan](ui-plan.md): stock feature inventory, current
  WM+/openACE status, screen dispositions and new workflows.
  [Open the interactive review](ui/review.html) for capability-mode comparisons
  and the historical mockup gallery. Review the [clickable screen mockups](ui/mockups.html)
  or [screen image gallery](ui/mockups/index.html) for the proposed layouts.
- [Tool-change return](toolchange-return.md): sequence, coordinate handling, and tests.
- [Nozzle scrub](nozzle-scrub.md): guided wire-brush clean before accurate offset
  calibration, its screens, limits and settings, and the vendor worker findings.
- [Start-print review](start-print-review.md): startup behavior and proposed optimizations.
- [Bottom-Z investigation](z-recovery-investigation.md): measurements behind the recovery design.
- [Cooling experiment](cooling-assist.md): measurements that led to its removal.
- [Earlier design ideas](design-ideas.md): implemented, deferred, and removed proposals.

Design and test records describe the state on their dates; features they
mention may since have changed or been removed (for example review tickets and
migration planners, removed in R5). Some records link evidence under `analysis/`. Those files are local and are not
included in a normal checkout.

[Documentation and message audit](communications-audit.md) records the October 2026
wording changes, checks, and protocol text that must stay exact.

- [Upstream command and caller audit](upstream-command-audit.md): stock/WM+
  macro inventories, hidden side effects, screen worker triggers and evidence gaps.

- [Unified screen implementation](../client-preload/unified-ui/README.md) — C++ screens and native integration.
