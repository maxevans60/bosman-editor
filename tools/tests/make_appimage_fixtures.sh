#!/bin/bash
# Makes the two small AppImages that tests/game_test.py reads: the game's Linux download as the app sees it, an ELF
# start with "AI" 2 at byte 8, then a squashfs file system made with mksquashfs -comp zstd (as the game makes it).
#   tests/data/game-fixture.AppImage      usr/share/game/schema.json (tests/data/schema-v1.json) and changes.txt
#   tests/data/old-game-fixture.AppImage  usr/share/game/cm0102.exe only: a game from before release 0.8.3
# The ELF start is 64 bytes with no program in it: its section table ends at byte 64, where the squashfs starts. A
# block size of 4 KB puts schema.json in several blocks and a fragment, so the test reads both kinds.
# Usage: tools/tests/make_appimage_fixtures.sh   (needs Docker; the files are in the repo, so run it only to remake them)
set -euo pipefail
REPO="$(cd "$(dirname "$0")/../.." && pwd)"
docker run --rm -v "$REPO":/src ubuntu:22.04 bash -c '
set -euo pipefail
apt-get update -qq >/dev/null && apt-get install -y -qq --no-install-recommends squashfs-tools python3 >/dev/null
make() { # <tree> <out>
    rm -f /tmp/fs
    mksquashfs "$1" /tmp/fs -comp zstd -b 4096 -noappend -all-root -mkfs-time 0 -all-time 0 -quiet >/dev/null
    python3 - "$2" <<PY
import struct, sys
h = bytearray(64)
h[0:4] = b"\x7fELF"; h[4] = 2; h[5] = 1; h[6] = 1; h[8:11] = b"AI\x02"
struct.pack_into("<HHI", h, 16, 2, 62, 1)        # e_type, e_machine (x86-64), e_version
struct.pack_into("<Q", h, 0x28, 0)                # e_shoff
struct.pack_into("<HHH", h, 0x3a, 64, 1, 0)       # e_shentsize, e_shnum, e_shstrndx
open(sys.argv[1], "wb").write(bytes(h) + open("/tmp/fs", "rb").read())
PY
}
mkdir -p /tmp/new/usr/share/game /tmp/old/usr/share/game
cp /src/tests/data/schema-v1.json /tmp/new/usr/share/game/schema.json
printf "A game AppImage for the tests of Bosman Editor.\n" > /tmp/new/usr/share/game/changes.txt
printf "a game of 0.8.2: no schema.json\n" > /tmp/old/usr/share/game/cm0102.exe
make /tmp/new /src/tests/data/game-fixture.AppImage
make /tmp/old /src/tests/data/old-game-fixture.AppImage
'
ls -l "$REPO"/tests/data/*.AppImage
