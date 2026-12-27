#!/usr/bin/env bash
# Builds NVWorkshop.dll with the mingw-w64 i686 cross-compiler (Linux: apt install g++-mingw-w64-i686; macOS: brew install mingw-w64).
# -mstackrealign: the game keeps its stack aligned to 4 bytes, and the engine's SSE code reads some of our locals.
set -euo pipefail
cd "$(dirname "$0")"
i686-w64-mingw32-g++ -std=c++17 -O2 -mstackrealign -Wall -Wno-unused-function -shared -static -static-libgcc -static-libstdc++ \
  -o NVWorkshop.dll nvworkshop.cpp -Wl,--kill-at -s
ls -la NVWorkshop.dll
