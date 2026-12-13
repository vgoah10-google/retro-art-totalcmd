#!/usr/bin/env bash
# ============================================================================
# package_yazi.sh - Build RetroArtCore + CLI tools and package a standalone
#                   Yazi plugin release tarball for Linux/macOS:
#                     dist/retro-art-yazi-<VERSION>-<os>-<arch>.tar.gz
#
# Usage: ./package_yazi.sh
# ============================================================================
set -euo pipefail
cd "$(dirname "$0")"

VER="1.6.0"
if [ -f VERSION ]; then
  VER="$(tr -d ' \r\n' < VERSION)"
fi

OS_RAW="$(uname -s | tr '[:upper:]' '[:lower:]')"
case "$OS_RAW" in
  darwin) OS_NAME="macos" ;;
  *)      OS_NAME="$OS_RAW" ;;
esac
ARCH_NAME="$(uname -m)"

echo "[1/3] Building retrocore and retro_render (v${VER}, ${OS_NAME}-${ARCH_NAME})..."
bash retrobin/build.sh

echo "[2/3] Staging release package..."
PKG_NAME="retro-art-yazi-${VER}-${OS_NAME}-${ARCH_NAME}"
STAGE_ROOT="dist/_stage_yazi_unix"
PKG_DIR="${STAGE_ROOT}/${PKG_NAME}"
OUT_TGZ="dist/${PKG_NAME}.tar.gz"

mkdir -p dist
rm -rf "$STAGE_ROOT" "$OUT_TGZ"
mkdir -p "$PKG_DIR/bin" "$PKG_DIR/plugin/retro-art.yazi" "$PKG_DIR/samples"

cp -f VERSION "$PKG_DIR/VERSION"
sed "s/@VERSION@/${VER}/g" retrobin/yazi_pkg/README.txt | tr -d '\r' > "$PKG_DIR/README.txt"
cp -f "$PKG_DIR/README.txt" "$PKG_DIR/README.md"

for shf in install.sh status.sh uninstall.sh yazi_manage.sh; do
  tr -d '\r' < "retrobin/yazi_pkg/$shf" > "$PKG_DIR/$shf"
  chmod 0755 "$PKG_DIR/$shf"
done

install -m 0755 retrobin/build/retro_render "$PKG_DIR/bin/retro_render"
install -m 0755 retrocore/build/retro_probe "$PKG_DIR/bin/retro_probe"

cp -f retrobin/retro-art.yazi/main.lua "$PKG_DIR/plugin/retro-art.yazi/main.lua"
cp -f retrobin/retro-art.yazi/init.lua "$PKG_DIR/plugin/retro-art.yazi/init.lua"
cp -f VERSION "$PKG_DIR/plugin/retro-art.yazi/VERSION"

cp -f examples/belinda.ans "$PKG_DIR/samples/sample.ans"
cp -f retrobin/fixtures/sample.cast "$PKG_DIR/samples/sample.cast"

echo "[3/3] Creating ${OUT_TGZ} ..."
tar -C "$STAGE_ROOT" -czf "$OUT_TGZ" "$PKG_NAME"
rm -rf "$STAGE_ROOT"

echo ""
echo "[OK] Created release package: ${OUT_TGZ}"
echo "     Extract and run ./install.sh / ./status.sh / ./uninstall.sh"
