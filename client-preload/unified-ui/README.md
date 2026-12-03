# WM+ native screen integration

This directory contains the WM+ integration for the Wondermaker 1.1.13 Screen
application. It retains stock navigation and widgets, adding the head controls,
filament editors, setup and print workflows used by WM+.

openACE support is included in the same implementation. Runtime detection reveals
its unit and slot controls when openACE is available; standalone installations
show only their applicable controls. An installed backend with no adopted units
still exposes discovery and adoption.

Integration work is tracked in [openACE release readiness](../../docs/ui/openace-release-readiness.md).
That document distinguishes implemented paths from remaining producer integration,
installation and physical acceptance. A successful native build is not release
or hardware qualification.

## Local ARM build

```sh
sh client-preload/unified-ui/native/build-arm.sh
```

The build uses the pinned, locally cached ARM toolchain container with networking
disabled. It writes the candidate shared library, source/runtime manifest and ELF
information to `analysis/unified-ui-native/`. It does not deploy, restart the
printer or replace the sealed release bundle.

To export the exact candidate and its matching sources for review:

```sh
python3 tools/package_unified_ui_review.py --output /tmp/wmp-native-review.tar.gz
```

Packaging checks the artifact, source and runtime dependency hashes. Rebuild after
changing a bound input. The review archive is not an installable release bundle.

## Code boundaries

- `native/runtime.hpp` connects stock callbacks, status polling and operation clients.
- `native/projection.hpp` normalizes printer and optional openACE status for the UI.
- `native/stock_*.hpp` implements the stock-widget views, editors and dialogs.
- `standalone_backend.hpp` handles WM helper requests and result readback.
- `openace_backend.hpp` and `typed_management.hpp` translate ACE management actions
  through the public management interface.
- `filament_service_client.hpp` handles reviewed ACE Load/Unload requests,
  continuation, Stop and receipt updates through the WM helper.
- `native/manual_command_worker.hpp` keeps command delivery and Stop on separate
  connections, outside the GUI and status-polling threads.
- `model.hpp` holds the snapshot validation and the print-preview and source-picker
  controller (`App`) used by `native/stock_preview_page.hpp`.

Printer mechanics and optional backend API translation live in the Python helpers
under `klipper_extras/`; the GUI does not operate ACE drivers or codecs.

## Host verification

```sh
python3 -m pytest -q tests/test_unified_ui.py
```

The native lifecycle harness runs real component callbacks against simulated LVGL
objects and transport. It verifies interaction and lifetime behavior, but does not
rasterize native fonts or prove touch layout, physical movement or printing.

## Browser preview

```sh
python3 client-preload/unified-ui/preview.py            # writes analysis/unified-ui-preview/index.html
python3 client-preload/unified-ui/preview.py --serve     # also serves it on http://127.0.0.1:8767/ (8766 is the openACE tracker)
```

`tests/unified_ui/screen_preview.cpp` runs the production views (Home mini tile,
Filament, Tools, XYZ raise-bed button, Home status prompt) against the fake LVGL
in `tests/unified_ui/fake_lvgl.hpp`, the same fake the lifecycle test uses, with
`fixture.json` and the screen1113 openACE fixture projected by `native::project()`.
`preview.py` draws the resulting widget trees as HTML. The vendor's page frames
(status bar, sidebar, Settings tabs, panel, XYZ and Home controls) are minimal
stand-ins drawn with a dashed outline. Fonts are browser fonts sized like the
stock Myriad Pro bitmaps, stock images are placeholders, padding is taken as
symmetric and the stock disabled style is approximated, so text width,
wrapping and exact pixels can differ from the printer.
