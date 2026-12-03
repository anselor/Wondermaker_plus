# Native screen package

`client-preload/unified-screen1113/` holds the prebuilt native screen that the
`preload` component installs as `~/wmp/lib/libwmp_openace-compat.so`:

| File | Content |
|---|---|
| `screen.so` | AArch64 shared library: the original C Resume/heater hooks plus the C++ native screen |
| `bundle.json` | Target client profile (firmware 1.1.13, client size and SHA-256) and the artifact size, SHA-256, ELF machine, NODELETE flag and `DT_NEEDED` libraries |
| `candidate-manifest.json` | Build manifest from `build-arm.sh`; `ui_build_id` identifies the UI sources it was built from |

The package is built once at a release point. Commits that change installer,
config or `klipper_extras` files do not touch it.

## Building

```sh
client-preload/unified-ui/native/build-arm.sh          # writes analysis/unified-ui-native/
python3 tools/package_screen.py [--client PATH-TO-1.1.13-client]
python3 tools/package_screen.py --check                # 0 when screen.so matches this checkout's UI sources
```

`package_screen.py` copies the built library to `screen.so`, writes
`bundle.json` from its ELF headers, and copies the build manifest. Without
`--client` it keeps the client profile already in `bundle.json`.

## Install-time checks

Local, before anything is sent:

- `bundle.json` fields are well formed and `screen.so` matches its recorded
  size and SHA-256;
- the ELF is AArch64 with NODELETE set, and its `DT_NEEDED` list matches;
- if `ui_build_id` differs from the build id of this checkout's UI sources, a
  warning says the screen is older than its sources. It never refuses.

On the printer, in a temporary directory:

- the client at `~/TM_T1/bin/client` must match the recorded 1.1.13 size and
  SHA-256. Any other client refuses the preload install with that message;
- `ldd -r screen.so` must resolve every library and symbol. `ldd` never runs the
  library's constructors.

After the restart the installer compares the running `wm_material` and
`wmp_recovery` protocol versions and registered commands with
`client-preload/unified-ui/native/backend_contract.json` and prints any
difference as a warning. It does not roll back.

## Historical package

`client-preload/openace-compat/screen1113/` is the earlier UI121 package. It is
used only when `unified-screen1113/` is absent, which no current checkout is.
`tests/fixtures/native-screen-control` keeps the original control-only bundle
for the packaging tests.
