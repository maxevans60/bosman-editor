#!/bin/bash
# Runs inside the container of tools/linux/build.sh. Mounts: /src (repo, read-only), /out, /build (kept between runs),
# and /test/save.sav, /test/Data, /test/windows when given.
set -euo pipefail
export DEBIAN_FRONTEND=noninteractive
# The Ubuntu mirrors fail now and then while they sync ("File has unexpected size"): try again.
update() { for i in 1 2 3 4 5 6; do apt-get update -qq && return 0; sleep 30; done; return 1; }
update
# The -dev packages are the headers SDL2 needs for its video drivers; SDL2 loads their libraries at run time.
apt-get install -y -qq --no-install-recommends build-essential cmake ninja-build pkg-config python3 wget \
    ca-certificates libx11-dev libxext-dev libxrandr-dev libxcursor-dev libxi-dev libxinerama-dev libxss-dev \
    libxxf86vm-dev libxfixes-dev libxkbcommon-dev libwayland-dev wayland-protocols libdecor-0-dev libegl-dev \
    libgl-dev libgles-dev libdrm-dev libgbm-dev xvfb xauth libgl1-mesa-dri fonts-dejavu-core >/dev/null
if [ -n "${TEST_WINDOWS:-}" ]; then
    dpkg --add-architecture i386 && update && apt-get install -y -qq --no-install-recommends wine wine64 >/dev/null
fi

# 1. SDL2 from its source release, pinned by hash: the same SDL2 as the game's Linux and Windows builds.
SDL_VER=2.32.10
SDLP="/build/sdl2-$SDL_VER"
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
    python3 -I /src/tests/cli_test.py /work/win-cli /src/tests/data/schema-v1.json
    python3 -I /src/tests/contracts_test.py /work/win-cli /src/tests/data/schema-v1.json
    BOSMAN_TEST_SYSTEM=windows python3 -I /src/tests/saved_test.py /work/win-cli /src/tests/data/schema-v1.json
    if [ -f "$TEST_WINDOWS/labels_test.exe" ]; then wine "$TEST_WINDOWS/labels_test.exe"; fi
    if [ -n "${TEST_SAVE:-}" ]; then
        python3 -I /src/tests/search_test.py /work/win-cli /src/tests/data/schema-v1.json "$TEST_SAVE" \
            /src/tests/expected/search-cp-2008.json 2d7b84fe76e4f27659507341925efcd6
    fi
fi

# 3. The window opens and draws each Scout screen (tools/screenshots.py), on X11 under Xvfb; with --windows, the
#    Windows program as well, under Wine. The pictures go to /out/shots-linux and /out/shots-windows.
if [ -n "${TEST_SAVE:-}" ]; then
    rm -rf /out/shots-linux /out/shots-windows
    LD_LIBRARY_PATH="$SDLP/lib" xvfb-run -a -s "-screen 0 1600x1000x24" python3 -I /src/tools/screenshots.py \
        /work/build/bosman-editor /src/tests/data/schema-v1.json "$TEST_SAVE" /out/shots-linux
    if [ -n "${TEST_WINDOWS:-}" ]; then
        mkdir -p /out/shots-windows
        cp -r /out/shots-linux/tour /out/shots-windows/tour
        rm -rf /out/shots-windows/tour/shots /out/shots-windows/tour/settings
        mkdir /out/shots-windows/tour/settings
        BOSMAN_UI_TOUR='Z:\out\shots-windows\tour' xvfb-run -a -s "-screen 0 1600x1000x24" \
            wine "$TEST_WINDOWS/bosman-editor.exe"
        echo "windows tour: $(ls /out/shots-windows/tour/shots | wc -l) pictures"
    fi
fi

# 4. The programs and SDL2 for the packaging slice.
cp /work/build/bosman-editor /work/build/bosman-editor-cli /out/
cp -L "$SDLP/lib/libSDL2-2.0.so.0" /out/
strip /out/bosman-editor /out/bosman-editor-cli
