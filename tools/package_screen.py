#!/usr/bin/env python3
"""Copy a built native screen into client-preload/unified-screen1113.

Run at a release point after client-preload/unified-ui/native/build-arm.sh.
It writes screen.so, bundle.json (client profile and ELF loader facts) and
candidate-manifest.json (the UI build id the installer compares against).

    python3 tools/package_screen.py [--candidate analysis/unified-ui-native] [--client PATH]
    python3 tools/package_screen.py --check

--client is the vendor 1.1.13 client binary; without it the current
bundle.json profile is kept. --check only reports whether the committed
screen.so was built from the UI sources in this checkout.
"""
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import sys

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
import preload_bundle  # noqa: E402

PACKAGE = ROOT / preload_bundle.CURRENT_BUNDLE


def sha(data):
    return hashlib.sha256(data).hexdigest()


def package(candidate, client=None):
    manifest = json.loads((candidate / 'manifest.json').read_text(encoding='utf-8'))
    artifact = candidate / manifest['artifact']['path']
    data = artifact.read_bytes()
    if sha(data) != manifest['artifact']['sha256']:
        raise ValueError('Built screen differs from its build manifest; rebuild it')
    if client is not None:
        client_data = client.read_bytes()
        expected = json.loads((ROOT / 'client-preload/unified-ui/native/profile1113.json')
                              .read_text(encoding='utf-8'))['client_sha256']
        if sha(client_data) != expected:
            raise ValueError('Client binary is not the 1.1.13 client the screen was compiled for')
        profile = {'firmware': '1.1.13', 'sha256': sha(client_data), 'size': len(client_data)}
    else:
        profile = json.loads((PACKAGE / 'bundle.json').read_text(encoding='utf-8'))['profile']
    PACKAGE.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(artifact, PACKAGE / 'screen.so')
    descriptor = {'version': 2, 'profile': profile,
                  'artifact': dict(file='screen.so', sha256=sha(data), size=len(data),
                                   **preload_bundle.elf_contract(PACKAGE / 'screen.so'))}
    (PACKAGE / 'bundle.json').write_text(json.dumps(descriptor, indent=2) + '\n', encoding='utf-8')
    shutil.copyfile(candidate / 'manifest.json', PACKAGE / 'candidate-manifest.json')
    preload_bundle.load_bundle(ROOT)
    return descriptor


def main():
    parser = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    parser.add_argument('--candidate', type=Path, default=ROOT / 'analysis/unified-ui-native')
    parser.add_argument('--client', type=Path)
    parser.add_argument('--check', action='store_true')
    args = parser.parse_args()
    if args.check:
        warning = preload_bundle.stale_build_warning(ROOT)
        print(warning or 'screen.so matches the UI sources in this checkout')
        return 1 if warning else 0
    try:
        descriptor = package(args.candidate, args.client)
    except (OSError, ValueError, KeyError) as error:
        parser.exit(1, str(error) + '\n')
    print('Packaged screen.so', descriptor['artifact']['sha256'])
    return 0


if __name__ == '__main__':
    sys.exit(main())
