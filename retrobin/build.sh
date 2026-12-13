#!/usr/bin/env bash
# Build the cross-platform CLI renderer for Yazi: retro_render
#
# Produces:
#   retrocore/build/libretrocore.a + retrocore/build/retro_probe
#   retrobin/build/retro_render (ELF / Mach-O)
#
# Usage: ./build.sh   (or CXX=clang++ ./build.sh)
set -euo pipefail
cd "$(dirname "$0")"

ROOT="$(cd .. && pwd)"
BUILD=build
mkdir -p "$BUILD"

VER="1.6.0"
if [ -f "$ROOT/VERSION" ]; then
  VER="$(tr -d ' \r\n' < "$ROOT/VERSION")"
fi

CXX="${CXX:-}"
if [ -z "$CXX" ]; then
  if command -v g++ >/dev/null 2>&1; then CXX=g++
  elif command -v clang++ >/dev/null 2>&1; then CXX=clang++
  else echo "ERROR: no C++ compiler found (set CXX=...)" >&2; exit 1
  fi
fi

# Build core static library + retro_probe first.
CXX="$CXX" bash "$ROOT/retrocore/build.sh"

echo "[retrobin] compiling retro_render with $CXX (version $VER)"
"$CXX" -std=c++17 -O2 -DNDEBUG \
  -I"$ROOT/retrocore/include" \
  "-DRETRO_VER_STR=$VER" \
  retro_render.cpp \
  "$ROOT/retrocore/build/libretrocore.a" \
  -o "$BUILD/retro_render"

echo "[retrobin] OK -> $BUILD/retro_render"
