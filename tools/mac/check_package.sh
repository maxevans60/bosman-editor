#!/bin/bash
# Checks the Mac download as a player gets it: the .dmg is signed, notarised and accepted by Gatekeeper; the app,
# copied out of it and marked as downloaded (quarantine), is accepted by Gatekeeper; the program is universal and
# needs only system libraries and the SDL2 in the app; each architecture starts and reads the test save; and the
# window opens the test save and walks through the Scout screens (tools/screenshots.py, 22 pictures).
# Usage: tools/mac/check_package.sh --dmg <file> --schema <schema.json> --save <save.sav> --out <folder> [--unsigned]
#   --unsigned  for a test build of make_app.sh --unsigned: skips the Gatekeeper and notarisation checks
set -euo pipefail
REPO="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
DMG=""; SCHEMA=""; SAVE=""; OUT=""; UNSIGNED=0
while [ $# -gt 0 ]; do
    case "$1" in
        --dmg) DMG="${2:-}"; shift 2 ;;
        --schema) SCHEMA="${2:-}"; shift 2 ;;
        --save) SAVE="${2:-}"; shift 2 ;;
        --out) OUT="${2:-}"; shift 2 ;;
        --unsigned) UNSIGNED=1; shift ;;
        *) echo "check_package.sh: unknown option $1" >&2; exit 2 ;;
    esac
done
[ -f "$DMG" ] && [ -f "$SCHEMA" ] && [ -f "$SAVE" ] && [ -n "$OUT" ] ||
    { echo "check_package.sh: give --dmg, --schema, --save and --out." >&2; exit 2; }
VERSION="$(sed -n 's/^project([^)]*VERSION \([0-9][0-9.]*\).*/\1/p' "$REPO/CMakeLists.txt" | head -n 1)"
rm -rf "$OUT"; mkdir -p "$OUT"; OUT="$(cd "$OUT" && pwd)"
fail() { echo "check_package.sh: $*" >&2; exit 1; }

if [ "$UNSIGNED" = 0 ]; then
    codesign --verify --strict "$DMG"
    xcrun stapler validate "$DMG"
    spctl -a -vv -t open --context context:primary-signature "$DMG" 2>&1 | tee "$OUT/spctl-dmg.txt"
    grep -q "accepted" "$OUT/spctl-dmg.txt" && grep -q "source=Notarized Developer ID" "$OUT/spctl-dmg.txt" ||
        fail "Gatekeeper does not accept the .dmg as notarised."
fi

MNT="$(mktemp -d "$OUT/mount.XXXXXX")"
hdiutil attach -nobrowse -readonly -mountpoint "$MNT" "$DMG" >/dev/null
trap 'hdiutil detach "$MNT" >/dev/null 2>&1 || true' EXIT
[ -L "$MNT/Applications" ] || fail "the .dmg has no link to Applications."
[ -d "$MNT/Bosman Editor.app" ] || fail "the .dmg has no Bosman Editor.app."
APP="$OUT/Bosman Editor.app"
ditto "$MNT/Bosman Editor.app" "$APP"
hdiutil detach "$MNT" >/dev/null; trap - EXIT; rmdir "$MNT"

BIN="$APP/Contents/MacOS/bosman-editor"
[ "$(/usr/libexec/PlistBuddy -c 'Print :CFBundleShortVersionString' "$APP/Contents/Info.plist")" = "$VERSION" ] ||
    fail "Info.plist does not hold version $VERSION."
for f in "$BIN" "$APP/Contents/Frameworks/libSDL2-2.0.0.dylib"; do
    archs="$(lipo -archs "$f")"
    [ "$archs" = "x86_64 arm64" ] || [ "$archs" = "arm64 x86_64" ] || fail "$f is $archs, not universal."
done
# Only system libraries and the bundled SDL2; nothing from Homebrew or from the build folders.
bad="$(otool -L "$BIN" "$APP/Contents/Frameworks/libSDL2-2.0.0.dylib" | grep -v ':$' | awk '{print $1}' |
       grep -v -E '^(/usr/lib/|/System/Library/|@rpath/libSDL2-2\.0\.0\.dylib$)' || true)"
[ -z "$bad" ] || fail "the program needs libraries outside the app: $bad"
# Each architecture has one rpath, to Frameworks, and none of the build machine.
for a in arm64 x86_64; do
    RPATHS="$(otool -arch "$a" -l "$BIN" | grep -A2 LC_RPATH | sed -n 's/^ *path \(.*\) (offset.*/\1/p')"
    [ "$RPATHS" = "@executable_path/../Frameworks" ] || fail "the $a program has the rpaths: $RPATHS"
done
for l in GPL-3.0 SDL2-zlib Dear-ImGui-MIT Barlow-OFL-1.1 Inter-OFL-1.1 JetBrains-Mono-OFL-1.1 Lucide-ISC zstd-BSD; do
    ls "$APP/Contents/Resources/licences/"*"$l"* >/dev/null 2>&1 || fail "the app has no $l licence file."
done
codesign --verify --strict --deep "$APP"

if [ "$UNSIGNED" = 0 ]; then
    codesign -dv --verbose=2 "$APP" > "$OUT/codesign-app.txt" 2>&1
    grep -q "Authority=Developer ID Application" "$OUT/codesign-app.txt" || fail "the app is not signed with a Developer ID."
    grep -q "flags=0x10000(runtime)" "$OUT/codesign-app.txt" || fail "the app does not use the hardened runtime."
    # As a browser marks a download: Gatekeeper then checks the app as on a first start.
    xattr -w com.apple.quarantine "0081;$(printf '%x' "$(date +%s)");Safari;" "$APP"
    spctl -a -vv -t execute "$APP" 2>&1 | tee "$OUT/spctl-app.txt"
    grep -q "accepted" "$OUT/spctl-app.txt" && grep -q "source=Notarized Developer ID" "$OUT/spctl-app.txt" ||
        fail "Gatekeeper does not accept the app as notarised."
    xattr -d com.apple.quarantine "$APP"
fi

# Each architecture starts and reads the test save. The settings go to a new folder, so none of this Mac's are used.
export BOSMAN_SETTINGS="$OUT/settings"
for a in arm64 x86_64; do
    arch "-$a" "$BIN" --version > "$OUT/version-$a.txt"
    grep -q "^Bosman Editor $VERSION" "$OUT/version-$a.txt" || fail "the $a program does not start."
    arch "-$a" "$BIN" --schema "$SCHEMA" --save "$SAVE" --tables > "$OUT/tables-$a.txt"
    grep -q -E '^staff +[0-9]+' "$OUT/tables-$a.txt" || fail "the $a program does not read the test save."
done
cmp -s "$OUT/tables-arm64.txt" "$OUT/tables-x86_64.txt" || fail "arm64 and x86_64 read the save differently."
# Each architecture finds the game (app, install folder, AppImage) and falls back to the built-in 0.8.3 schema
# (tests/game_test.py). The wrapper uses exec, so no process stays when the test stops it.
for a in arm64 x86_64; do
    printf '#!/bin/sh\nexec arch -%s "%s" "$@"\n' "$a" "$BIN" > "$OUT/cli-$a"
    chmod +x "$OUT/cli-$a"
    python3 -I "$REPO/tests/game_test.py" "$OUT/cli-$a" "$SCHEMA" > "$OUT/game-$a.txt" 2>&1 ||
        { cat "$OUT/game-$a.txt"; fail "the $a program does not find the game or use the built-in schema."; }
    BOSMAN_GAME_PLACES= arch "-$a" "$BIN" --save "$SAVE" --tables > "$OUT/tables-built-in-$a.txt" \
        2> "$OUT/built-in-$a.err" || true
    cmp -s "$OUT/tables-$a.txt" "$OUT/tables-built-in-$a.txt" || fail "the built-in schema reads the save differently ($a)."
done
# The window opens the test save and draws every Scout screen, arm64 and x86_64 (under Rosetta).
python3 -I "$REPO/tools/screenshots.py" "$BIN" "$SCHEMA" "$SAVE" "$OUT/shots-arm64" --arch arm64 --width 800 >/dev/null
python3 -I "$REPO/tools/screenshots.py" "$BIN" "$SCHEMA" "$SAVE" "$OUT/shots-x86_64" --arch x86_64 --width 800 >/dev/null
for a in arm64 x86_64; do rm -rf "$OUT/shots-$a/tour"; done
rm -rf "$APP"
echo "check_package.sh: the Mac download passes ($(ls "$OUT/shots-arm64" | wc -l | tr -d ' ') pictures each)"
