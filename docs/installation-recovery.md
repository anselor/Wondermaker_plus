# Recovering an interrupted installation

`tools/deploy.py install` restores earlier components itself when a later
component or the final restart fails. This page covers an install or uninstall
that stopped before it could do that, for example after a lost connection or a
closed laptop.

## What to run

Run the same install or uninstall again while the printer is idle. Before it
checks or changes anything, it finishes or undoes what the earlier run left
unfinished, using only state kept on the printer:

| Component | Printer-side state | What happens |
|---|---|---|
| `config` | `~/printer_data/config/.wmp-config-backup-*/journal.json` in state `prepared`, `restoring` or `rollback-unconfirmed` | The config files are restored from that backup |
| `moonraker` | `~/wmp/backups/moonraker-*-managed/service.json` with an unfinished phase | The patch operation is finished or undone and Moonraker restarted |
| `touchscreen` | `/opt/wondermaker_plus-transactions/*.json` and `factory-pending` | The touchscreen transaction settles them itself under its lock |
| `preload` | `~/wmp/preload-stage-*` | The next install publishes a complete set over a half-published one |

If that recovery fails, nothing else runs and the error says why. A file edited
after the installation wrote it is never overwritten: the screen bridge keeps it
and names it, and the other components refuse with the file's name.

After a successful run the installer deletes the attempt's backups, stages and
journals; only the stock baseline stays.

Helpers published under `~/klipper/klippy/extras` by an interrupted install are
left in place; the next install or `uninstall material config` replaces or
removes them through their ownership inventory.

`tools/deploy.py recover <component>` still exists for running one recovery by
hand; normal use does not need it.
