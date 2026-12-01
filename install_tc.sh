#!/usr/bin/env bash
# ============================================================================
# install_tc.sh - Note on Total Commander packaging for Linux/macOS.
#
# Total Commander is a Windows-only program, so the WLX Lister plugin
# (retroview/RetroArtView.wlx64) can only be built and installed on Windows.
# Use install_tc.bat there.
#
# This script prints that note and exits 0; it exists so a cross-platform
# build pipeline that calls both install scripts does not fail on Linux.
# ============================================================================
set -euo pipefail
cat <<'EOF'
[install_tc] Total Commander is Windows-only; the WLX plugin is built with
             install_tc.bat on Windows. Nothing to do on Linux/macOS.
             (The shared RetroArtCore engine and the Yazi renderer ARE
              cross-platform and are installed via install_yazi.sh.)
EOF
exit 0
