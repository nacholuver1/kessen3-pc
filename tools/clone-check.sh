#!/bin/sh
# Checks that a fresh clone of this repository configures and builds.
#   tools/clone-check.sh <new-folder> [--local-deps]
# <new-folder> must not exist. --local-deps takes raylib, imgui, rlImGui and FFmpeg from this tree's
# external/ instead of letting CMake download them. The game code (needs your own disc) is not built.
set -eu
ROOT=$(cd "$(dirname "$0")/.." && pwd -W 2>/dev/null || pwd)
[ $# -ge 1 ] || { echo "usage: $0 <new-folder> [--local-deps]" >&2; exit 2; }
[ ! -e "$1" ] || { echo "$1 already exists; move it or name another folder" >&2; exit 1; }

git clone --recurse-submodules "$ROOT" "$1"
CLONE=$(cd "$1" && pwd -W 2>/dev/null || pwd)
sh "$CLONE/tools/fetch-pcsx2.sh"
sh "$CLONE/tools/fetch-pcsx2-deps.sh"

if [ "${2:-}" = "--local-deps" ]; then
    set -- -DFETCHCONTENT_FULLY_DISCONNECTED=ON \
        "-DFETCHCONTENT_SOURCE_DIR_RAYLIB=$ROOT/external/_deps/raylib-src" \
        "-DFETCHCONTENT_SOURCE_DIR_IMGUI=$ROOT/external/_deps/imgui-src" \
        "-DFETCHCONTENT_SOURCE_DIR_RLIMGUI=$ROOT/external/_deps/rlimgui-src" \
        "-DPS2X_FFMPEG_LOCAL_DIR=$ROOT/external/ffmpeg"
else
    set --
fi

# Ninja: the GS library does not build under the Visual Studio generator (see tools/vsenv.bat).
MSYS2_ARG_CONV_EXCL='*' cmd /c "$CLONE/tools/vsenv.bat" cmake -S "$CLONE" -B "$CLONE/out/kessen3" \
    -G "Ninja Multi-Config" -DCMAKE_CONFIGURATION_TYPES=Release "$@"
MSYS2_ARG_CONV_EXCL='*' cmd /c "$CLONE/tools/vsenv.bat" cmake --build "$CLONE/out/kessen3" \
    --config Release --target kessen3
echo "clone-check: build OK in $CLONE"
