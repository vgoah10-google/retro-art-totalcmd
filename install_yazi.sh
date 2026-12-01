#!/usr/bin/env bash
# ============================================================================
# install_yazi.sh - Build retro_render and install it as a Yazi preview
#                   plugin on Linux/macOS.
#
# Usage:   ./install_yazi.sh
#          PREFIX=$HOME/.local ./install_yazi.sh     (custom install root)
#
# Steps:
#   1. Build retrocore + retro_render  (uses retrobin/build.sh)
#   2. Copy retro_render into $PREFIX/bin            (add to PATH)
#   3. Copy retro-art.yazi plugin into ~/.config/yazi/plugins/
#   4. Append the previewer rules to ~/.config/yazi/yazi.toml
#
# The binary is installed to a PATH directory so Yazi's Command() can find
# it; no sudo or system-wide changes are made.
# ============================================================================
set -euo pipefail
cd "$(dirname "$0")"

# Install root. The binary goes to $PREFIX/bin, plugin to ~/.config/yazi.
PREFIX="${PREFIX:-$HOME/.local}"
PLUGIN_DIR="${XDG_CONFIG_HOME:-$HOME/.config}/yazi/plugins/retro-art.yazi"
YAZI_TOML="${XDG_CONFIG_HOME:-$HOME/.config}/yazi/yazi.toml"

echo "[1/4] Building retro_render..."
bash retrobin/build.sh

echo "[2/4] Installing binary to $PREFIX/bin..."
mkdir -p "$PREFIX/bin"
install -m 0755 retrobin/build/retro_render "$PREFIX/bin/retro_render"

# Warn if $PREFIX/bin is not on PATH.
case ":$PATH:" in
  *":$PREFIX/bin:"*) : ;;
  *) echo "[WARN] $PREFIX/bin is not on your PATH." \
      "Add 'export PATH=\"$PREFIX/bin:\$PATH\"' to ~/.bashrc or ~/.zshrc." ;;
esac

echo "[3/4] Installing Yazi plugin to $PLUGIN_DIR..."
mkdir -p "$PLUGIN_DIR"
install -m 0644 retrobin/retro-art.yazi/init.lua "$PLUGIN_DIR/init.lua"

echo "[4/4] Configuring yazi.toml..."
if [ ! -f "$YAZI_TOML" ]; then
  echo "[ERROR] $YAZI_TOML not found."
  echo "        Create one (see Yazi docs: https://yazi-rs.github.io) then re-run."
  exit 1
fi

if grep -q "retro-art" "$YAZI_TOML"; then
  echo "[INFO] retro-art already configured in $YAZI_TOML."
elif grep -q '^\[plugin\]' "$YAZI_TOML"; then
  # Merge into the existing [plugin].prepend_previewers array so we never
  # create a duplicate [plugin] table (TOML forbids duplicate tables).
  awk '
    /^[ \t]*prepend_previewers[ \t]*=[ \t]*\[/ { in_arr = 1 }
    in_arr && /^[ \t]*\][ \t]*$/ && !done {
      print "  { name = \"*.nfo\", run = \"retro-art\" },"
      print "  { name = \"*.ans\", run = \"retro-art\" },"
      print "  { name = \"*.xb\",  run = \"retro-art\" },"
      print "  { name = \"*.rip\", run = \"retro-art\" },"
      print "  { name = \"*.cast\",run = \"retro-art\" },"
      print "]"; done = 1; next
    }
    { print }
  ' "$YAZI_TOML" > "$YAZI_TOML.tmp" && mv "$YAZI_TOML.tmp" "$YAZI_TOML"
  echo "[INFO] Merged retro-art previewers into existing [plugin] in $YAZI_TOML."
else
  # No [plugin] table yet; append a fresh one.
  cat >> "$YAZI_TOML" <<'EOF'

[plugin]
prepend_previewers = [
  { name = "*.nfo", run = "retro-art" },
  { name = "*.ans", run = "retro-art" },
  { name = "*.xb",  run = "retro-art" },
  { name = "*.rip", run = "retro-art" },
  { name = "*.cast",run = "retro-art" },
]
EOF
  echo "[INFO] Appended retro-art previewers to $YAZI_TOML."
fi

echo
echo "[OK] Yazi plugin installed."
echo "     Binary : $PREFIX/bin/retro_render"
echo "     Plugin : $PLUGIN_DIR"
echo "     Config : $YAZI_TOML"
echo
echo "     Restart Yazi (or run :ya toggle) for the previewer to take effect."
