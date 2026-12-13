#!/usr/bin/env bash
# Build RetroArtCore static library + retro_probe CLI on Linux/macOS.
#
# Produces:
#   retrocore/build/libretrocore.a
#   retrocore/build/retro_probe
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

RETRO_SCAN_THICKNESS="${RETRO_SCAN_THICKNESS:-1}"
RETRO_SCAN_DASH="${RETRO_SCAN_DASH:-45}"
RETRO_SCAN_ALIGN="${RETRO_SCAN_ALIGN:-1}"

CXXFLAGS=(
  -std=c++17 -O2 -DNDEBUG
  -Iinclude -Isrc
  "-DRETRO_VER_STR=$VER"
  "-DRETRO_GOLDEN_SCAN_THICKNESS=$RETRO_SCAN_THICKNESS"
  "-DRETRO_GOLDEN_SCAN_DASH=$RETRO_SCAN_DASH"
  "-DRETRO_GOLDEN_SCAN_ALIGN=$RETRO_SCAN_ALIGN"
)

echo "[retrocore] compiling with $CXX (version $VER)"
for src in retro_core retro_ansi retro_gzip retro_json retro_dur retro_rip; do
  "$CXX" "${CXXFLAGS[@]}" -c "src/${src}.cpp" -o "$BUILD/${src}.o"
done

ar rcs "$BUILD/libretrocore.a" \
  "$BUILD/retro_core.o" \
  "$BUILD/retro_ansi.o" \
  "$BUILD/retro_gzip.o" \
  "$BUILD/retro_json.o" \
  "$BUILD/retro_dur.o" \
  "$BUILD/retro_rip.o"

"$CXX" "${CXXFLAGS[@]}" probe.cpp "$BUILD/libretrocore.a" -o "$BUILD/retro_probe"

echo "[retrocore] OK -> $BUILD/libretrocore.a, $BUILD/retro_probe"
