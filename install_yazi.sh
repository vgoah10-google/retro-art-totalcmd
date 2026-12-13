#!/usr/bin/env bash
# ============================================================================
# install_yazi.sh - Build the Linux/macOS Yazi release tarball and install it.
#
# Usage:
#   ./install_yazi.sh [--yazi-dir <dir>] [--bin-dir <dir>] [--init]
#
# For standalone distribution without a C++ compiler, run ./package_yazi.sh
# and distribute dist/retro-art-yazi-<VERSION>-<os>-<arch>.tar.gz.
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

bash package_yazi.sh

PKG_NAME="retro-art-yazi-${VER}-${OS_NAME}-${ARCH_NAME}"
TGZ_FILE="dist/${PKG_NAME}.tar.gz"
TMP_EXTRACT="$(mktemp -d "${TMPDIR:-/tmp}/retro_art_yazi_install.XXXXXX")"
trap 'rm -rf "$TMP_EXTRACT"' EXIT

tar -xzf "$TGZ_FILE" -C "$TMP_EXTRACT"
"$TMP_EXTRACT/$PKG_NAME/install.sh" "$@"
