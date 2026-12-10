#!/bin/bash
# Checks the Windows zip and the Linux AppImage on clean machines: new containers that hold none of the build tools.
# In each, the program starts, its command line reads the test save, and the window opens the test save and walks
# through the Scout screens (tools/screenshots.py, 20 pictures).
# Usage: tools/release/check_clean.sh --schema <schema.json> --save <save.sav> --out <folder>
#                                     [--windows <zip>] [--appimage <AppImage>]
#   --windows   unpacked and run under Wine in a new Ubuntu 22.04 container (a new Wine prefix: no mingw runtime,
#               no SDL2 but the one in the zip)
#   --appimage  run in new Debian 12 and Arch Linux containers that hold only an X server and the X and GL
#               libraries of a desktop. Containers have no FUSE, so the AppImage runs with APPIMAGE_EXTRACT_AND_RUN.
#   --out       gets windows/, debian/ and arch/ with the pictures and a log of each check
# Needs Docker (on a Mac, Colima with --vz-rosetta: the containers are linux/amd64).
set -euo pipefail
REPO="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
SCHEMA=""; SAVE=""; OUT=""; ZIP=""; APPIMAGE=""
while [ $# -gt 0 ]; do
    case "$1" in
        --schema) SCHEMA="${2:-}"; shift 2 ;;
        --save) SAVE="${2:-}"; shift 2 ;;
        --out) OUT="${2:-}"; shift 2 ;;
        --windows) ZIP="${2:-}"; shift 2 ;;
        --appimage) APPIMAGE="${2:-}"; shift 2 ;;
        *) echo "check_clean.sh: unknown option $1" >&2; exit 2 ;;
    esac
done
[ -f "$SCHEMA" ] && [ -f "$SAVE" ] && [ -n "$OUT" ] || { echo "check_clean.sh: give --schema, --save and --out." >&2; exit 2; }
[ -n "$ZIP$APPIMAGE" ] || { echo "check_clean.sh: give --windows or --appimage." >&2; exit 2; }
command -v docker >/dev/null || { echo "check_clean.sh: Docker is not installed." >&2; exit 2; }
abs() { echo "$(cd "$(dirname "$1")" && pwd)/$(basename "$1")"; }
mkdir -p "$OUT"; OUT="$(cd "$OUT" && pwd)"
MOUNTS=(-v "$REPO/tools/screenshots.py:/check/screenshots.py:ro" -v "$(abs "$SCHEMA"):/check/schema.json:ro"
        -v "$(abs "$SAVE"):/check/save.sav:ro")

# The checks in the container, the same for each system. $1 is the command that runs the program. The save has the
# tables staff and club; --tables must list both with rows.
COMMON='set -euo pipefail
run() { "$@"; }
check_program() {
    local v; v="$(run "$@" --version 2>&1 | tr -d "\r")"
    echo "$v"; echo "$v" | grep -q "^Bosman Editor $VERSION" || { echo "check: the program does not start" >&2; exit 1; }
    run "$@" --schema /check/schema.json --save /check/save.sav --tables | tr -d "\r" > /tmp/tables.txt
    grep -E "^staff +[0-9]+" /tmp/tables.txt && grep -E "^club +[0-9]+" /tmp/tables.txt ||
        { cat /tmp/tables.txt; echo "check: the command line does not read the test save" >&2; exit 1; }
    run "$@" --schema /check/schema.json --save /check/save.sav --search player --where "nation=Argentina" \
        --sort -current_ability --limit 3 | tr -d "\r" > /tmp/search.txt
    cat /tmp/search.txt
    grep -q "Lionel Messi" /tmp/search.txt && grep -q "^2398 found of 59377 player rows" /tmp/search.txt ||
        { echo "check: the search on the test save is wrong" >&2; exit 1; }
}
'
VERSION="$(sed -n 's/^project([^)]*VERSION \([0-9][0-9.]*\).*/\1/p' "$REPO/CMakeLists.txt" | head -n 1)"

if [ -n "$ZIP" ]; then
    echo "== Windows zip under Wine: $(basename "$ZIP")"
    rm -rf "$OUT/windows"; mkdir -p "$OUT/windows"
    docker run --rm --platform linux/amd64 "${MOUNTS[@]}" -v "$(abs "$ZIP"):/check/download.zip:ro" \
        -v "$OUT/windows:/out" -e VERSION="$VERSION" ubuntu:22.04 bash -c "$COMMON"'
        export DEBIAN_FRONTEND=noninteractive WINEDEBUG=-all WINEPREFIX=/tmp/wine
        for i in 1 2 3 4 5; do apt-get update -qq && break; sleep 20; done
        dpkg --add-architecture i386 && apt-get update -qq
        apt-get install -y -qq --no-install-recommends wine wine64 xvfb xauth python3 unzip >/dev/null
        mkdir /tmp/d && cd /tmp/d && unzip -q /check/download.zip
        D="/tmp/d/Bosman Editor $VERSION"
        ls "$D" "$D/licences"
        for f in bosman-editor.exe bosman-editor-cli.exe SDL2.dll README.txt licences/LICENSE-Bosman-Editor-GPL-3.0.txt; do
            [ -f "$D/$f" ] || { echo "check: the zip has no $f" >&2; exit 1; }
        done
        wine wineboot --init >/dev/null 2>&1 || true
        # A crash prints Wine'"'"'s backtrace and stops: the crash dialog would wait under Xvfb for ever.
        wine reg add "HKEY_CURRENT_USER\\Software\\Wine\\WineDbg" /v ShowCrashDialog /t REG_DWORD /d 0 /f >/dev/null 2>&1
        check_program timeout 600 wine "$D/bosman-editor-cli.exe"
        # The window program with options runs the command line too.
        timeout 300 wine "$D/bosman-editor.exe" --version | tr -d "\r" > /tmp/v.txt
        grep -q "^Bosman Editor $VERSION" /tmp/v.txt || { echo "check: the window program does not run the command line" >&2; exit 1; }
        # The Wine session of the steps above has no X display; the window must start a new one on Xvfb
        # (tools/linux/in_container.sh says why).
        wineserver -k || true; wineserver -w
        timeout 600 xvfb-run -a -s "-screen 0 1600x1000x24" python3 -I /check/screenshots.py "$D/bosman-editor.exe" \
            /check/schema.json /check/save.sav /out --wine
        cp /out/tour/shots/*.bmp /out/ && rm -rf /out/tour
        echo "check: Windows zip passes"
    ' 2>&1 | tee "$OUT/windows.log"
fi

if [ -n "$APPIMAGE" ]; then
    # Each image: the packages of a desktop's X and GL libraries, an X server, and Python for the tour script.
    for sys in debian arch; do
        case "$sys" in
            debian) IMAGE=debian:12
                    SETUP='export DEBIAN_FRONTEND=noninteractive
                           for i in 1 2 3 4 5; do apt-get update -qq && break; sleep 20; done
                           apt-get install -y -qq --no-install-recommends xvfb xauth python3 libx11-6 libxext6 \
                               libxcursor1 libxi6 libxrandr2 libxss1 libxkbcommon0 libgl1 libegl1 libgl1-mesa-dri \
                               >/dev/null' ;;
            arch)   IMAGE=archlinux:latest
                    SETUP='pacman -Syu --noconfirm --needed xorg-server-xvfb xorg-xauth python libx11 libxext \
                               libxcursor libxi libxrandr libxss libxkbcommon mesa which >/dev/null' ;;
        esac
        echo "== AppImage on $IMAGE: $(basename "$APPIMAGE")"
        rm -rf "$OUT/$sys"; mkdir -p "$OUT/$sys"
        docker run --rm --platform linux/amd64 "${MOUNTS[@]}" -v "$(abs "$APPIMAGE"):/check/download.AppImage:ro" \
            -v "$OUT/$sys:/out" -e VERSION="$VERSION" "$IMAGE" bash -c "$COMMON
            $SETUP"'
            # xvfb-run is a Debian script; Arch has it in xorg-server-xvfb as well.
            export APPIMAGE_EXTRACT_AND_RUN=1
            cp /check/download.AppImage /tmp/app.AppImage && chmod +x /tmp/app.AppImage
            check_program timeout 600 /tmp/app.AppImage
            timeout 600 xvfb-run -a -s "-screen 0 1600x1000x24" python3 -I /check/screenshots.py /tmp/app.AppImage \
                /check/schema.json /check/save.sav /out
            cp /out/tour/shots/*.bmp /out/ && rm -rf /out/tour
            echo "check: AppImage passes"
        ' 2>&1 | tee "$OUT/$sys.log"
    done
fi
