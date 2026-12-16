#!/bin/bash
# Runs inside the container of tools/linux/build.sh. Mounts: /src (repo, read-only), /out, /build (kept between runs),
# and /test/save.sav, /test/Data, /test/windows and /icon.png when given.
set -euo pipefail
export DEBIAN_FRONTEND=noninteractive
# The Ubuntu mirrors fail now and then while they sync ("File has unexpected size"): try again.
update() { for i in 1 2 3 4 5 6; do apt-get update -qq && return 0; sleep 30; done; return 1; }
update
# The -dev packages are the headers SDL2 needs for its video and audio drivers (the click sounds); SDL2 loads their
# libraries at run time.
apt-get install -y -qq --no-install-recommends build-essential cmake ninja-build pkg-config python3 wget \
    ca-certificates libx11-dev libxext-dev libxrandr-dev libxcursor-dev libxi-dev libxinerama-dev libxss-dev \
    libxxf86vm-dev libxfixes-dev libxkbcommon-dev libwayland-dev wayland-protocols libdecor-0-dev libegl-dev \
    libgl-dev libgles-dev libdrm-dev libgbm-dev libasound2-dev libpulse-dev libpipewire-0.3-dev xvfb xauth libgl1-mesa-dri fonts-dejavu-core squashfs-tools file \
    >/dev/null
if [ -n "${TEST_WINDOWS:-}" ]; then
    dpkg --add-architecture i386 && update && apt-get install -y -qq --no-install-recommends wine wine64 >/dev/null
fi

# 1. SDL2 from its source release, pinned by hash: the same SDL2 as the game's Linux and Windows builds.
SDL_VER=2.32.10
SDLP="/build/sdl2-$SDL_VER-audio" # -audio: built with the audio headers, so an older cached SDL2 is not taken
if [ ! -f "$SDLP/lib/libSDL2-2.0.so.0" ]; then
    mkdir -p /work && cd /work
    wget -q -O sdl2.tar.gz "https://github.com/libsdl-org/SDL/releases/download/release-$SDL_VER/SDL2-$SDL_VER.tar.gz"
    echo "5f5993c530f084535c65a6879e9b26ad441169b3e25d789d83287040a9ca5165  sdl2.tar.gz" | sha256sum -c -
    tar xzf sdl2.tar.gz
    cmake -S "SDL2-$SDL_VER" -B sdl2-build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$SDLP" \
        -DSDL_SHARED=ON -DSDL_STATIC=OFF -DSDL_TEST=OFF >/dev/null
    cmake --build sdl2-build
    cmake --install sdl2-build >/dev/null
    cd /
fi

# 2. Build and test. The source is read-only, so the build folder is in the container.
cmake -S /src -B /work/build -G Ninja -DCMAKE_BUILD_TYPE=Release -DSDL2_DIR="$SDLP/lib/cmake/SDL2" \
    -DBOSMAN_TEST_SAVE="${TEST_SAVE:-}" -DBOSMAN_TEST_DATA="${TEST_DATA:-}" >/dev/null
cmake --build /work/build
cd /work/build
LD_LIBRARY_PATH="$SDLP/lib" ctest --output-on-failure
if [ -n "${TEST_WINDOWS:-}" ]; then
    # The Windows command line under Wine, with the same test script.
    printf '#!/bin/sh\nexec wine %s/bosman-editor-cli.exe "$@"\n' "$TEST_WINDOWS" > /work/win-cli
    chmod +x /work/win-cli
    export WINEDEBUG=-all WINEPREFIX=/work/wine
    wine wineboot --init >/dev/null 2>&1 || true
    # A program that crashes prints Wine's backtrace and stops. Wine's crash dialog would wait under Xvfb for ever.
    wine reg add 'HKEY_CURRENT_USER\Software\Wine\WineDbg' /v ShowCrashDialog /t REG_DWORD /d 0 /f >/dev/null 2>&1
    # Each step has a time limit, so a program that hangs fails the build.
    timeout 900 python3 -I /src/tests/cli_test.py /work/win-cli /src/tests/data/schema-v1.json
    timeout 900 python3 -I /src/tests/contracts_test.py /work/win-cli /src/tests/data/schema-v1.json
    timeout 900 python3 -I /src/tests/edit_test.py /work/win-cli /src/tests/data/schema-0.8.4.json /src/tests/data/schema-v1.json
    timeout 900 python3 -I /src/tests/move_test.py /work/win-cli /src/tests/data/schema-0.8.4.json
    timeout 900 python3 -I /src/tests/edit_form_test.py /work/win-cli /src/tests/data/schema-0.8.4.json
    BOSMAN_TEST_SYSTEM=windows timeout 900 python3 -I /src/tests/database_edit_test.py /work/win-cli \
        /src/tests/data/schema-0.8.4.json
    timeout 900 python3 -I /src/tests/database_check_test.py /work/win-cli /src/tests/data/schema-0.8.4.json
    timeout 900 python3 -I /src/tests/names_test.py /work/win-cli /src/tests/data/schema-0.8.4.json
    timeout 900 python3 -I /src/tests/create_test.py /work/win-cli /src/tests/data/schema-0.8.4.json
    timeout 900 python3 -I /src/tests/delete_test.py /work/win-cli /src/tests/data/schema-v1-g8.json \
        /src/tests/data/schema-0.8.4.json
    BOSMAN_TEST_SYSTEM=windows timeout 900 python3 -I /src/tests/saved_test.py /work/win-cli /src/tests/data/schema-v1.json
    BOSMAN_TEST_SYSTEM=windows timeout 900 python3 -I /src/tests/game_test.py /work/win-cli /src/tests/data/schema-v1.json
    if [ -f "$TEST_WINDOWS/labels_test.exe" ]; then timeout 300 wine "$TEST_WINDOWS/labels_test.exe"; fi
    # The Edit screens of the Windows window program (slice 12) on the Xvfb display, in a new Wine session (see the
    # note of step 3 on the session that the command-line tests started).
    wineserver -k || true
    wineserver -w
    BOSMAN_TEST_SYSTEM=windows timeout 900 xvfb-run -a -s "-screen 0 1600x1000x24" python3 -I /src/tests/ui_edit_test.py \
        "$TEST_WINDOWS/bosman-editor.exe" /work/win-cli /src/tests/data/schema-0.8.4.json
    wineserver -k || true
    wineserver -w
    # The database check, create, delete and names screens (full editor slice 7), again in a new Wine session.
    BOSMAN_TEST_SYSTEM=windows timeout 900 xvfb-run -a -s "-screen 0 1600x1000x24" python3 -I /src/tests/ui_screens_test.py \
        "$TEST_WINDOWS/bosman-editor.exe" /work/win-cli /src/tests/data/schema-0.8.4.json /src/tests/data/schema-v1-g8.json
    wineserver -k || true
    wineserver -w
    if [ -n "${TEST_SAVE:-}" ]; then
        timeout 1800 python3 -I /src/tests/search_test.py /work/win-cli /src/tests/data/schema-v1.json "$TEST_SAVE" \
            /src/tests/expected/search-cp-2008.json 2d7b84fe76e4f27659507341925efcd6
    fi
fi

# 3. The window opens and draws each Scout screen (tools/screenshots.py) and each Edit screen (tools/edit_screenshots.py),
#    on X11 under Xvfb; with --windows, the Windows program as well, under Wine. The tours use --tour-save (else the
#    sample save) and --tour-data (else the sample Data folder). The pictures go to /out/shots-linux,
#    /out/shots-linux-edit, /out/shots-windows and /out/shots-windows-edit.
SHOT_SAVE="${TOUR_SAVE:-${TEST_SAVE:-}}"
SHOT_DATA="${TOUR_DATA:-${TEST_DATA:-}}"
if [ -n "$SHOT_SAVE" ]; then
    rm -rf /out/shots-linux /out/shots-linux-edit /out/shots-windows /out/shots-windows-edit
    LD_LIBRARY_PATH="$SDLP/lib" timeout 600 xvfb-run -a -s "-screen 0 1600x1000x24" python3 -I /src/tools/screenshots.py \
        /work/build/bosman-editor /src/tests/data/schema-v1.json "$SHOT_SAVE" /out/shots-linux
    # The Edit tour needs a save of the schema-0.8.4 game (--tour-save), so it runs only with one.
    if [ -n "${TOUR_SAVE:-}" ]; then
        LD_LIBRARY_PATH="$SDLP/lib" timeout 600 xvfb-run -a -s "-screen 0 1600x1000x24" python3 -I \
            /src/tools/edit_screenshots.py /work/build/bosman-editor /src/tests/data/schema-0.8.4.json "$SHOT_SAVE" \
            /out/shots-linux-edit ${SHOT_DATA:+--database "$SHOT_DATA"}
    fi
    if [ -n "${TEST_WINDOWS:-}" ]; then
        # The command-line tests above started Wine's session (wineserver and its desktop) with no X display, and it
        # stays a few seconds after the last program. A window program started in that session gets no display
        # ("No displays available") or a page fault in Wine's gdi32 (the hung run of 10 December). Stop the session,
        # so that the window program starts a new one on the Xvfb display.
        wineserver -k || true
        wineserver -w
        timeout 600 xvfb-run -a -s "-screen 0 1600x1000x24" python3 -I /src/tools/screenshots.py \
            "$TEST_WINDOWS/bosman-editor.exe" /src/tests/data/schema-v1.json "$SHOT_SAVE" /out/shots-windows --wine
        wineserver -k || true
        wineserver -w
        if [ -n "${TOUR_SAVE:-}" ]; then
            timeout 600 xvfb-run -a -s "-screen 0 1600x1000x24" python3 -I /src/tools/edit_screenshots.py \
                "$TEST_WINDOWS/bosman-editor.exe" /src/tests/data/schema-0.8.4.json "$SHOT_SAVE" \
                /out/shots-windows-edit ${SHOT_DATA:+--database "$SHOT_DATA"} --wine
            wineserver -k || true
            wineserver -w
        fi
    fi
fi

# 4. The programs and SDL2 for the packaging slice.
cp /work/build/bosman-editor /work/build/bosman-editor-cli /out/
cp -L "$SDLP/lib/libSDL2-2.0.so.0" /out/
strip /out/bosman-editor /out/bosman-editor-cli

# 5. The AppImage of the download (with --appimage): the program, SDL2, the licence files, a launcher, a desktop file
#    and the icon, then the type 2 runtime (pinned by hash) and the squashfs of the folder. appimagetool is not used,
#    because it does not run under the Rosetta of the container (as the game's Linux build).
if [ -n "${APPIMAGE_VERSION:-}" ]; then
    A=/work/Bosman-Editor.AppDir
    rm -rf "$A" && mkdir -p "$A/usr/bin" "$A/usr/lib" "$A/usr/share/licences"
    cp /out/bosman-editor /out/bosman-editor-cli "$A/usr/bin/"
    cp /out/libSDL2-2.0.so.0 "$A/usr/lib/"
    for l in LICENSE third_party/imgui/LICENSE.txt third_party/inter/OFL.txt third_party/barlow/OFL.txt \
        third_party/jetbrains-mono/OFL.txt \
             third_party/lucide/LICENSE third_party/zstd/LICENSE; do test -f "/src/$l"; done
    cp /src/LICENSE "$A/usr/share/licences/LICENSE-Bosman-Editor-GPL-3.0.txt"
    cp "/work/SDL2-$SDL_VER/LICENSE.txt" "$A/usr/share/licences/LICENSE-SDL2-zlib.txt" 2>/dev/null ||
        { wget -q -O /work/sdl2.tar.gz "https://github.com/libsdl-org/SDL/releases/download/release-$SDL_VER/SDL2-$SDL_VER.tar.gz" &&
          echo "5f5993c530f084535c65a6879e9b26ad441169b3e25d789d83287040a9ca5165  /work/sdl2.tar.gz" | sha256sum -c - >/dev/null &&
          tar xzf /work/sdl2.tar.gz -C /work "SDL2-$SDL_VER/LICENSE.txt" &&
          cp "/work/SDL2-$SDL_VER/LICENSE.txt" "$A/usr/share/licences/LICENSE-SDL2-zlib.txt"; }
    cp /src/third_party/imgui/LICENSE.txt "$A/usr/share/licences/LICENSE-Dear-ImGui-MIT.txt"
    cp /src/third_party/inter/OFL.txt "$A/usr/share/licences/LICENSE-Inter-OFL-1.1.txt"
    cp /src/third_party/barlow/OFL.txt "$A/usr/share/licences/LICENSE-Barlow-OFL-1.1.txt"
    cp /src/third_party/jetbrains-mono/OFL.txt "$A/usr/share/licences/LICENSE-JetBrains-Mono-OFL-1.1.txt"
    cp /src/third_party/lucide/LICENSE "$A/usr/share/licences/LICENSE-Lucide-ISC.txt"
    cp /src/third_party/zstd/LICENSE "$A/usr/share/licences/LICENSE-zstd-BSD.txt"
    # The programs have the RPATH $ORIGIN, and AppRun names the library folder as well.
    cat > "$A/AppRun" <<'RUN'
#!/bin/sh
HERE="$(dirname "$(readlink -f "$0")")"
export LD_LIBRARY_PATH="$HERE/usr/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
exec "$HERE/usr/bin/bosman-editor" "$@"
RUN
    chmod +x "$A/AppRun"
    cat > "$A/bosman-editor.desktop" <<'DESK'
[Desktop Entry]
Type=Application
Name=Bosman Editor
Comment=Search the players, staff and clubs of a CM 01/02 Bosman Edition save
Exec=bosman-editor
Icon=bosman-editor
Categories=Utility;
DESK
    cp /icon.png "$A/bosman-editor.png"
    ln -s bosman-editor.png "$A/.DirIcon"
    cd /work
    [ -f runtime ] || wget -q -O runtime https://github.com/AppImage/type2-runtime/releases/download/20251108/runtime-x86_64
    echo "2fca8b443c92510f1483a883f60061ad09b46b978b2631c807cd873a47ec260d  runtime" | sha256sum -c - >/dev/null
    NAME="Bosman-Editor-$APPIMAGE_VERSION-x86_64.AppImage"
    rm -f /work/app.sqfs "/out/$NAME"
    mksquashfs "$A" /work/app.sqfs -root-owned -noappend -comp zstd -quiet
    cat runtime app.sqfs > "/out/$NAME"
    chmod +x "/out/$NAME"
    # Check: an x86-64 ELF that holds the files the AppImage catalogue needs, and the program takes the bundled SDL2.
    file "/out/$NAME" | grep -q "x86-64" || { echo "check: not an x86-64 AppImage" >&2; exit 1; }
    rm -rf /work/x && mkdir -p /work/x
    unsquashfs -q -d /work/x/root -o "$(stat -c %s /work/runtime)" "/out/$NAME" >/dev/null
    for f in AppRun bosman-editor.desktop bosman-editor.png .DirIcon usr/bin/bosman-editor \
             usr/share/licences/LICENSE-SDL2-zlib.txt usr/share/licences/LICENSE-zstd-BSD.txt \
             usr/share/licences/LICENSE-Barlow-OFL-1.1.txt usr/share/licences/LICENSE-Inter-OFL-1.1.txt; do
        [ -e "/work/x/root/$f" ] || { echo "check: the AppImage has no $f" >&2; exit 1; }
    done
    LD_LIBRARY_PATH=/work/x/root/usr/lib ldd /work/x/root/usr/bin/bosman-editor |
        grep -q "=> /work/x/root/usr/lib/libSDL2-2.0.so.0" || { echo "check: the program does not take the bundled SDL2" >&2; exit 1; }
    echo "check: AppImage $NAME"
fi
