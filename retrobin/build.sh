#!/usr/bin/env bash
# Build the cross-platform CLI renderer for Yazi: retro_render
#
# Produces build/retro_render (ELF) from the shared RetroArtCore sources.
# Usage: ./build.sh            (or CXX=g++ ./build.sh to force a compiler)
set -euo pipefail
cd "$(dirname "$0")"

ROOT="$(cd .. && pwd)"
BUILD=build
mkdir -p "$BUILD"

# Pick a compiler: $CXX, then clang++, then g++.
CXX="${CXX:-}"
if [ -z "$CXX" ]; then
  if command -v clang++ >/dev/null 2>&1; then CXX=clang++; \
  elif command -v g++ >/dev/null 2>&1; then CXX=g++; \
  else echo "ERROR: no C++ compiler found (set CXX=...)" >&2; exit 1; fi
fi

# Compile core + CLI in one go (no need for a separate static lib on Linux,
# but keep the same sources). -std=c++17, optimised, no external deps.
echo "[retrobin] compiling with $CXX"
"$CXX" -std=c++17 -O2 -DNDEBUG \
  -I"$ROOT/retrocore/include" \
  "$ROOT/retrocore/src/retro_core.cpp" \
  "$ROOT/retrocore/src/retro_ansi.cpp" \
  retro_render.cpp \
  -o "$BUILD/retro_render"

echo "[retrobin] OK -> $BUILD/retro_render"
