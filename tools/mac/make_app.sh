#!/bin/bash
# Makes the Mac download: "Bosman Editor.app", one universal program (arm64 and x86_64) with SDL2 in it, in a .dmg.
# Usage: tools/mac/make_app.sh --sdl2-mac <folder> [--out <folder>] [--unsigned]
#   --sdl2-mac  a folder with mac-arm64 and mac-x86_64, the SDL2 builds of the game's tools/mac/build_sdl2.sh
#               (SDL2 2.32.10 for macOS 11 and later)
#   --out       default build/mac-release
#   --unsigned  an ad hoc signature and no notarisation, for a test on this Mac only. Gatekeeper refuses such a
#               download on another Mac, so the release script never passes it.
# Signing (environment):
#   MAC_SIGN_ID         a "Developer ID Application: ..." identity in the keychain. Default: the first such identity
#                       that `security find-identity -v -p codesigning` lists.
#   MAC_NOTARY_PROFILE  a profile that "xcrun notarytool store-credentials" saved in the keychain. Required unless
#                       --unsigned.
# The app is signed inside out with the hardened runtime and a timestamp. It needs no entitlements: it writes no
# code at run time, and SDL2 is signed with the same Team ID. Apple notarises the .dmg and the ticket is stapled to it.
set -euo pipefail
REPO="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
SDL_MAC=""; OUT="$REPO/build/mac-release"; UNSIGNED=0
while [ $# -gt 0 ]; do
    case "$1" in
        --sdl2-mac) SDL_MAC="${2:-}"; shift 2 ;;
        --out) OUT="${2:-}"; shift 2 ;;
        --unsigned) UNSIGNED=1; shift ;;
        *) echo "make_app.sh: unknown option $1" >&2; exit 2 ;;
    esac
done
[ -d "$SDL_MAC/mac-arm64" ] && [ -d "$SDL_MAC/mac-x86_64" ] ||
    { echo "make_app.sh: give --sdl2-mac <folder with mac-arm64 and mac-x86_64>." >&2; exit 2; }
SDL_MAC="$(cd "$SDL_MAC" && pwd)"
VERSION="$(sed -n 's/^project([^)]*VERSION \([0-9][0-9.]*\).*/\1/p' "$REPO/CMakeLists.txt" | head -n 1)"
if [ "$UNSIGNED" = 0 ]; then
    if [ -z "${MAC_SIGN_ID:-}" ]; then
        MAC_SIGN_ID="$(security find-identity -v -p codesigning | sed -n 's/.*"\(Developer ID Application: [^"]*\)".*/\1/p' | head -n 1)"
        [ -n "$MAC_SIGN_ID" ] || { echo "make_app.sh: no Developer ID Application identity in the keychain." >&2; exit 2; }
    fi
    [ -n "${MAC_NOTARY_PROFILE:-}" ] || { echo "make_app.sh: set MAC_NOTARY_PROFILE (or give --unsigned for a test)." >&2; exit 2; }
fi
mkdir -p "$OUT"; OUT="$(cd "$OUT" && pwd)"

# 1. One build for each architecture (tools/mac/build.sh: macOS 11 and later), in folders of their own.
for a in arm64 x86_64; do
    rm -rf "$OUT/thin-$a"
    "$REPO/tools/mac/build.sh" "$SDL_MAC/mac-$a" "$a" "$OUT/thin-$a" >/dev/null
    lipo -info "$OUT/thin-$a/bosman-editor" | grep -q "architecture: $a\$" ||
        { echo "make_app.sh: the $a build is not $a only." >&2; exit 1; }
done

# 2. The bundle. The program finds SDL2 in Contents/Frameworks.
APP="$OUT/Bosman Editor.app"
rm -rf "$APP"
mkdir -p "$APP/Contents/MacOS" "$APP/Contents/Frameworks" "$APP/Contents/Resources"
lipo -create "$OUT/thin-arm64/bosman-editor" "$OUT/thin-x86_64/bosman-editor" -output "$APP/Contents/MacOS/bosman-editor"
lipo -create "$OUT/thin-arm64/libSDL2-2.0.0.dylib" "$OUT/thin-x86_64/libSDL2-2.0.0.dylib" \
    -output "$APP/Contents/Frameworks/libSDL2-2.0.0.dylib"
install_name_tool -delete_rpath "@executable_path" "$APP/Contents/MacOS/bosman-editor"
install_name_tool -add_rpath "@executable_path/../Frameworks" "$APP/Contents/MacOS/bosman-editor"
sed -e "s/@VERSION@/$VERSION/g" "$REPO/tools/mac/Info.plist.in" > "$APP/Contents/Info.plist"
plutil -lint "$APP/Contents/Info.plist" >/dev/null
printf 'APPL????' > "$APP/Contents/PkgInfo"
"$REPO/tools/release/licences.sh" "$APP/Contents/Resources/licences" "$SDL_MAC/mac-arm64/share/licenses/SDL2/LICENSE.txt"

# The icon: the "B" mark of the window icon, drawn by the program at 1024 pixels, in each size an .icns holds.
ICONS="$OUT/AppIcon.iconset"
rm -rf "$ICONS"; mkdir -p "$ICONS"
BOSMAN_ICON_PNG="$OUT/icon-1024.png" "$OUT/thin-arm64/bosman-editor"
for s in 16 32 128 256 512; do
    sips -z $s $s "$OUT/icon-1024.png" --out "$ICONS/icon_${s}x${s}.png" >/dev/null
    sips -z $((s * 2)) $((s * 2)) "$OUT/icon-1024.png" --out "$ICONS/icon_${s}x${s}@2x.png" >/dev/null
done
iconutil -c icns "$ICONS" -o "$APP/Contents/Resources/AppIcon.icns"
sips -z 256 256 "$OUT/icon-1024.png" --out "$OUT/icon-256.png" >/dev/null # the Linux icon

# 3. Signature, inside out.
if [ "$UNSIGNED" = 0 ]; then
    SIGN=(codesign --force --options runtime --timestamp --sign "$MAC_SIGN_ID")
else
    SIGN=(codesign --force --sign -)
fi
"${SIGN[@]}" "$APP/Contents/Frameworks/libSDL2-2.0.0.dylib"
"${SIGN[@]}" "$APP/Contents/MacOS/bosman-editor"
"${SIGN[@]}" "$APP"
codesign --verify --strict --deep "$APP"

# 4. The .dmg: the app and a link to Applications.
DMG="$OUT/Bosman-Editor-$VERSION-mac.dmg"
STAGE="$OUT/dmg"
rm -rf "$STAGE" "$DMG"; mkdir -p "$STAGE"
cp -R "$APP" "$STAGE/"
ln -s /Applications "$STAGE/Applications"
hdiutil create -volname "Bosman Editor $VERSION" -srcfolder "$STAGE" -ov -format UDZO "$DMG" >/dev/null
rm -rf "$STAGE"

# 5. Sign the .dmg, notarise it, staple the ticket and ask Gatekeeper.
if [ "$UNSIGNED" = 0 ]; then
    codesign --force --timestamp --sign "$MAC_SIGN_ID" "$DMG"
    codesign --verify --strict "$DMG"
    xcrun notarytool submit "$DMG" --keychain-profile "$MAC_NOTARY_PROFILE" --wait | tee "$OUT/notarytool.log"
    grep -q "status: Accepted" "$OUT/notarytool.log" || { echo "make_app.sh: notarisation was not accepted." >&2; exit 1; }
    xcrun stapler staple "$DMG"
    xcrun stapler validate "$DMG"
    spctl -a -vv -t open --context context:primary-signature "$DMG"
fi
echo "== $DMG"
