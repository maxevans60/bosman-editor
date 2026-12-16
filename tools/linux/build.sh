#!/bin/bash
# Builds and tests the Linux programs in an Ubuntu 22.04 x86-64 container, as the game's Linux build does, with the
# SDL2 2.32.10 source release (Ubuntu's own SDL2 is 2.0.20).
# Usage: tools/linux/build.sh [--out <folder>] [--save <cp-2008.sav>] [--data <Data folder>] [--windows <folder>]
#                             [--appimage <icon.png>] [--tour-save <save>] [--tour-data <Data folder>]
#   --out      gets bosman-editor, bosman-editor-cli and libSDL2-2.0.so.0 (default build/linux/out)
#   --save     the save of the test sample_save, --data the Data folder of sample_database (each skips without it)
#   --windows  a folder from tools/windows/build.sh: its bosman-editor-cli.exe also runs the tests cli and, with
#              --save, the search test under Wine
#   --tour-save a save for the screenshot tours only (tools/screenshots.py and tools/edit_screenshots.py), when it is not
#              the save of the sample tests; --tour-data a database for the Edit tour's database picture
#   --appimage the 256-pixel icon (tools/mac/make_app.sh makes it): also make the x86-64 AppImage of the download,
#              Bosman-Editor-<version>-x86_64.AppImage in the out folder
# Needs Docker (on a Mac, Colima: colima start --arch aarch64 --cpu 6 --memory 8 --vm-type vz --vz-rosetta).
set -euo pipefail
REPO="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
OUT="$REPO/build/linux/out"; SAVE=""; DATA=""; WIN=""; ICON=""; TOUR_SAVE=""; TOUR_DATA=""
while [ $# -gt 0 ]; do
    case "$1" in
        --out) OUT="$2"; shift 2 ;;
        --save) SAVE="$2"; shift 2 ;;
        --data) DATA="$2"; shift 2 ;;
        --windows) WIN="$2"; shift 2 ;;
        --appimage) ICON="$2"; shift 2 ;;
        --tour-save) TOUR_SAVE="$2"; shift 2 ;;
        --tour-data) TOUR_DATA="$2"; shift 2 ;;
        *) echo "build.sh: unknown option $1" >&2; exit 2 ;;
    esac
done
command -v docker >/dev/null || { echo "build.sh: Docker is not installed." >&2; exit 2; }
mkdir -p "$OUT"; OUT="$(cd "$OUT" && pwd)"
MOUNTS=(-v "$REPO:/src:ro" -v "$OUT:/out" -v "${LINUX_BUILD_VOLUME:-bosman-editor-linux-build}:/build")
ENVS=()
if [ -n "$SAVE" ]; then MOUNTS+=(-v "$(cd "$(dirname "$SAVE")" && pwd)/$(basename "$SAVE"):/test/save.sav:ro"); ENVS+=(-e TEST_SAVE=/test/save.sav); fi
if [ -n "$DATA" ]; then MOUNTS+=(-v "$(cd "$DATA" && pwd):/test/Data:ro"); ENVS+=(-e TEST_DATA=/test/Data); fi
if [ -n "$TOUR_SAVE" ]; then MOUNTS+=(-v "$(cd "$(dirname "$TOUR_SAVE")" && pwd)/$(basename "$TOUR_SAVE"):/test/tour.sav:ro"); ENVS+=(-e TOUR_SAVE=/test/tour.sav); fi
if [ -n "$TOUR_DATA" ]; then MOUNTS+=(-v "$(cd "$TOUR_DATA" && pwd):/test/TourData:ro"); ENVS+=(-e TOUR_DATA=/test/TourData); fi
if [ -n "$WIN" ]; then
    # The Windows programs must be built from this commit or later, or Wine tests an old build.
    OLD="$(python3 -c 'import os,sys,glob; t=int(sys.argv[2]); print(" ".join(os.path.basename(f) for f in glob.glob(os.path.join(sys.argv[1],"*.exe")) if os.path.getmtime(f) < t))' "$WIN" "$(git -C "$REPO" log -1 --format=%ct)")"
    if [ -n "$OLD" ]; then
        echo "build.sh: $OLD in $WIN is older than the last commit. Run tools/windows/build.sh first." >&2
        exit 2
    fi
fi
if [ -n "$WIN" ]; then MOUNTS+=(-v "$(cd "$WIN" && pwd):/test/windows:ro"); ENVS+=(-e TEST_WINDOWS=/test/windows); fi
if [ -n "$ICON" ]; then
    [ -f "$ICON" ] || { echo "build.sh: no icon $ICON." >&2; exit 2; }
    VERSION="$(sed -n 's/^project([^)]*VERSION \([0-9][0-9.]*\).*/\1/p' "$REPO/CMakeLists.txt" | head -n 1)"
    MOUNTS+=(-v "$(cd "$(dirname "$ICON")" && pwd)/$(basename "$ICON"):/icon.png:ro")
    ENVS+=(-e APPIMAGE_VERSION="$VERSION")
fi
docker run --rm --platform linux/amd64 "${MOUNTS[@]}" "${ENVS[@]+"${ENVS[@]}"}" ubuntu:22.04 bash /src/tools/linux/in_container.sh
echo "== $OUT"
