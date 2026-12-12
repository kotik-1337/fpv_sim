#!/usr/bin/env bash
# Linux-таргет (нативно или внутри WSL). Требует: cmake, ninja, g++ (>= C++14), SDL2 dev.
set -euo pipefail
cd "$(dirname "$0")/.."
BUILD="${BUILD_DIR:-build-linux}"
CONFIG="${CONFIG:-Release}"

command -v cmake >/dev/null || { echo "cmake not found: apt install cmake"; exit 1; }
command -v ninja >/dev/null || { echo "ninja not found: apt install ninja-build"; exit 1; }
command -v g++   >/dev/null || { echo "g++ not found: apt install g++"; exit 1; }

# Ubuntu: libsdl2-dev. Если SDL2 нет — всё равно соберём без него (FS_WITH_SDL2=OFF).
WITH_SDL2=ON
if ! pkg-config --exists sdl2 2>/dev/null; then
  echo "SDL2 dev not found — building without SDL2 window (TASK-02 smoke test skipped)"
  WITH_SDL2=OFF
fi

cmake -S . -B "$BUILD" -G Ninja -DCMAKE_BUILD_TYPE="$CONFIG" -DFS_WITH_SDL2="$WITH_SDL2"
cmake --build "$BUILD" -j "$(nproc)"
if [ "$WITH_SDL2" = ON ]; then
  ctest --test-dir "$BUILD" --output-on-failure
fi
echo "LINUX OK: $BUILD/ace"
