#!/usr/bin/env python3
"""Puts a fresh build into web/ so GitHub Pages can serve it.

    python3 tools/stage_web.py <arduino-cli output dir>

Copies the parts the installer ships, sets the version it shows, and writes
web/firmware/latest.json: what a board needs to know to update itself over
WiFi (version, size, sha256). Run by .github/workflows/build.yml. Unlike
build_web.sh it leaves the sprite packs alone, so it works from a plain clone.
"""
import hashlib
import json
import os
import re
import shutil
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
FW = os.path.join(ROOT, 'web', 'firmware')
SLOT = 0x300000        # app0/app1 in app3M_fat9M_16MB


def main():
    out = sys.argv[1]
    src = open(os.path.join(ROOT, 'TamaPoke.ino'), encoding='utf-8').read()
    version = re.search(r'#define FW_VERSION "([0-9.]+)"', src).group(1)

    app = open(os.path.join(out, 'TamaPoke.ino.bin'), 'rb').read()
    if app[:1] != b'\xe9':
        raise SystemExit('that is not an ESP32 app image')
    if len(app) > SLOT:
        raise SystemExit('the app is %d bytes, over the %d byte slot' % (len(app), SLOT))
    if version.encode() not in app:
        raise SystemExit('the build does not contain version ' + version)

    # The layout must never change under a board in the field: a WiFi update
    # cannot rewrite the partition table, and moving it would lose the save.
    new = open(os.path.join(out, 'TamaPoke.ino.partitions.bin'), 'rb').read()
    old = open(os.path.join(FW, 'partitions.bin'), 'rb').read()
    if new != old:
        raise SystemExit('the partition table changed -- check the FQBN')

    # boot_app0.bin is a constant and is already committed
    for a, b in (('TamaPoke.ino.bin', 'app.bin'),
                 ('TamaPoke.ino.bootloader.bin', 'bootloader.bin')):
        shutil.copyfile(os.path.join(out, a), os.path.join(FW, b))
    # Boards fetch it under a name that changes with the version: Pages caches for
    # ten minutes, and a new latest.json beside an old app.bin would not match.
    named = 'app-%s.bin' % version
    shutil.copyfile(os.path.join(out, 'TamaPoke.ino.bin'), os.path.join(FW, named))
    # the merged image is stale now, and nothing on the page uses it
    merged = os.path.join(FW, 'tamapoke.bin')
    if os.path.exists(merged):
        os.remove(merged)

    path = os.path.join(ROOT, 'web', 'manifest.json')
    m = json.load(open(path))
    m['version'] = version
    json.dump(m, open(path, 'w'), indent=2)

    json.dump({'version': version, 'file': named, 'size': len(app),
               'sha256': hashlib.sha256(app).hexdigest()},
              open(os.path.join(FW, 'latest.json'), 'w'), indent=2)
    print('staged v%s, %d bytes (%d%% of the slot)' % (version, len(app), len(app) * 100 // SLOT))


if __name__ == '__main__':
    main()
