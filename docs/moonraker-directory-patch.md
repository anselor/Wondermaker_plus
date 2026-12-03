# Moonraker responsiveness and HTTP error patches

The reviewed WM Moonraker file manager can block status requests while listing
configuration files. This patch yields between entries while retaining the
synchronous internal API, metadata and permission checks. Only the reviewed
method fingerprints are accepted. Other Moonraker versions need review first.

The dedicated installer is included in the unified delivery staging export.
`tools/deploy.py install preload` includes it as a dependency when installing the
unified screen on its exact supported client.
It can also be selected explicitly:

```sh
python3 tools/deploy.py install moonraker
python3 tools/deploy.py status moonraker
python3 tools/deploy.py uninstall moonraker
```

The host installer handles both the directory and HTTP error patches. It records
both prior states in one in-memory rollback receipt before preparing or publishing
either source. Each file retains its own printer-side backup and service journal.
The next install or uninstall first finishes or undoes an interrupted service
operation from those journals. A previously installed patch is
preserved when rolling back a later installation. `--no-restart` only defers the
final Klipper restart; it does not defer the Moonraker component's service lifecycle.
Uninstall leaves an unmanaged Moonraker source untouched.

## Printer-side modules

`tools/deploy.py` runs these modules on the printer; there is no separate
on-printer command:

- `moonraker_directory_install.py`
- `moonraker_directory_service.py`
- `moonraker_directory_transaction.py`
- `moonraker_directory_patch.py`
- `moonraker_http_error_patch.py`

An install prepares the source, requires an idle Ready printer, stops Moonraker,
publishes, starts Moonraker, and verifies unchanged Klipper identity and
filament state. It never sends G-code or restarts Klipper. An already installed
source is verified without restarting Moonraker. If startup fails, the installer
restores and starts the prior source. Subsequent source edits are never
deliberately overwritten.

## HTTP command-error responses

The reviewed vendor HTTP handler puts the complete Klipper error into the HTTP
status phrase. Multiline macro errors therefore break response serialization and
appear to callers as a disconnect. The separate HTTP patch retains the full error
and traceback in JSON, while using the standard status phrase (for example,
400 Bad Request). It does not change command execution or JSON-RPC.

Each patch has its own state directory; receipts are bound to their target file
and are rejected for another target. Both patches use the same idle admission,
service stop/readiness and rollback protections, and both are selected by the
`deploy.py` `moonraker` component. Rollback restores each patch to its own prior
state. Uninstall restores both managed sources and leaves unmanaged sources alone.
