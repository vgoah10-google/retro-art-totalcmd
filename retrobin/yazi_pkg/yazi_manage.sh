#!/usr/bin/env bash
# yazi_manage.sh - Self-contained install / status+test / uninstall manager
#                  for the retro-art Yazi plugin release package (Linux/macOS).
#
# Usage:
#   ./install.sh   [--yazi-dir <dir>] [--bin-dir <dir>] [--init]
#   ./status.sh    [--yazi-dir <dir>] [--bin-dir <dir>]
#   ./uninstall.sh [--yazi-dir <dir>] [--bin-dir <dir>]
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
PKG_VERSION="unknown"
if [ -f "$SCRIPT_DIR/VERSION" ]; then
  PKG_VERSION="$(tr -d ' \r\n' < "$SCRIPT_DIR/VERSION")"
fi

ACTION=""
YAZI_DIR=""
BIN_DIR=""
INIT_MISSING=0
SHOW_HELP=0

while [ $# -gt 0 ]; do
  case "$1" in
    install|status|test|uninstall)
      if [ -z "$ACTION" ]; then ACTION="$1"; else echo "[ERROR] Unexpected argument: $1" >&2; exit 2; fi
      ;;
    --yazi-dir)
      [ $# -ge 2 ] || { echo "[ERROR] --yazi-dir requires a path" >&2; exit 2; }
      YAZI_DIR="$2"; shift
      ;;
    --bin-dir)
      [ $# -ge 2 ] || { echo "[ERROR] --bin-dir requires a path" >&2; exit 2; }
      BIN_DIR="$2"; shift
      ;;
    --init)
      INIT_MISSING=1
      ;;
    -h|--help)
      SHOW_HELP=1
      ;;
    *)
      echo "[ERROR] Unknown argument: $1" >&2
      exit 2
      ;;
  esac
  shift
done

show_usage() {
  cat <<EOF
retro-art.yazi Release Manager v${PKG_VERSION} (Linux/macOS)

USAGE:
  ./install.sh   [--yazi-dir <dir>] [--bin-dir <dir>] [--init]
  ./status.sh    [--yazi-dir <dir>] [--bin-dir <dir>]
  ./uninstall.sh [--yazi-dir <dir>] [--bin-dir <dir>]

OPTIONS:
  --yazi-dir <dir>  Override Yazi config dir (default: \$YAZI_CONFIG_HOME or ~/.config/yazi)
  --bin-dir <dir>   Override CLI binary dir  (default: \${PREFIX:-\$HOME/.local}/bin)
  --init            Auto-create Yazi config dir if missing during install
  -h, --help        Show this help message
EOF
}

if [ "$SHOW_HELP" -eq 1 ] || [ -z "$ACTION" ]; then
  show_usage
  exit 0
fi

if [ -z "$YAZI_DIR" ]; then
  if [ -n "${YAZI_CONFIG_HOME:-}" ]; then
    YAZI_DIR="$YAZI_CONFIG_HOME"
  else
    YAZI_DIR="${XDG_CONFIG_HOME:-$HOME/.config}/yazi"
  fi
fi

if [ -z "$BIN_DIR" ]; then
  BIN_DIR="${PREFIX:-$HOME/.local}/bin"
fi

PLUGIN_DST="$YAZI_DIR/plugins/retro-art.yazi"
YAZI_TOML="$YAZI_DIR/yazi.toml"
RULE_LINE='  { url = "*.{nfo,NFO,diz,DIZ,ans,ANS,xb,XB,xbin,XBIN,rip,RIP,cast,CAST,vt,VT,dur,DUR,large,LARGE}", run = "retro-art" },'

merge_yazi_toml() {
  local toml="$1"
  if [ ! -f "$toml" ]; then
    cat > "$toml" <<EOF
# yazi.toml
[plugin]
prepend_preloaders = [
${RULE_LINE}
]
prepend_previewers = [
${RULE_LINE}
]
EOF
    echo "created"
    return 0
  fi

  if command -v python3 >/dev/null 2>&1; then
    python3 - "$toml" "$RULE_LINE" <<'PYEOF'
import re, sys
from pathlib import Path

toml_path = Path(sys.argv[1])
rule_line = sys.argv[2]
lines = [l for l in toml_path.read_text(encoding="utf-8").splitlines()
         if not re.search(r'run\s*=\s*"retro-art"', l)]

def find_section(arr, hdr_re):
    start = -1
    for i, l in enumerate(arr):
        if re.match(hdr_re, l):
            start = i
            break
    if start < 0:
        return -1, -1
    end = len(arr)
    for i in range(start + 1, len(arr)):
        if re.match(r'^\s*\[[^\]]+\]\s*$', arr[i]):
            end = i
            break
    return start, end

def upsert_array(arr, key, rule):
    p_start, p_end = find_section(arr, r'^\s*\[plugin\]\s*$')
    if p_start < 0:
        arr.extend(["", "[plugin]", f"{key} = [", rule, "]"])
        return
    a_start = a_close = -1
    for i in range(p_start + 1, p_end):
        if re.match(rf'^\s*{re.escape(key)}\s*=\s*\[\s*$', arr[i]):
            a_start = i
            for j in range(i + 1, p_end):
                if re.match(r'^\s*\]\s*$', arr[j]):
                    a_close = j
                    break
            break
    if a_close >= 0:
        for k in range(a_close - 1, a_start, -1):
            s = arr[k].strip()
            if not s or s.startswith("#"):
                continue
            if not s.endswith(","):
                arr[k] = arr[k] + ","
            break
        arr.insert(a_close, rule)
    else:
        pos = p_start + 1
        arr.insert(pos, f"{key} = [")
        arr.insert(pos + 1, rule)
        arr.insert(pos + 2, "]")

upsert_array(lines, "prepend_previewers", rule_line)
upsert_array(lines, "prepend_preloaders", rule_line)
toml_path.write_text("\n".join(lines) + "\n", encoding="utf-8")
PYEOF
    echo "updated"
    return 0
  fi

  # Pure awk fallback when python3 is unavailable
  local tmp="${toml}.tmp.$$"
  awk -v rule="$RULE_LINE" '
    /run[ \t]*=[ \t]*"retro-art"/ { next }
    /^\[plugin\][ \t]*$/ { has_plugin = 1 }
    /^[ \t]*prepend_previewers[ \t]*=[ \t]*\[/ { in_prev = 1; saw_prev = 1 }
    in_prev && /^[ \t]*\][ \t]*$/ { print rule; print "]"; in_prev = 0; next }
    /^[ \t]*prepend_preloaders[ \t]*=[ \t]*\[/ { in_prel = 1; saw_prel = 1 }
    in_prel && /^[ \t]*\][ \t]*$/ { print rule; print "]"; in_prel = 0; next }
    { print }
    END {
      if (!has_plugin) {
        print ""
        print "[plugin]"
      }
      if (!saw_prel) {
        print "prepend_preloaders = ["
        print rule
        print "]"
      }
      if (!saw_prev) {
        print "prepend_previewers = ["
        print rule
        print "]"
      }
    }
  ' "$toml" > "$tmp" && mv "$tmp" "$toml"
  echo "updated"
}

clean_yazi_toml() {
  local toml="$1"
  if [ ! -f "$toml" ]; then
    echo 0
    return 0
  fi
  local count
  count="$(grep -Ec 'run[[:space:]]*=[[:space:]]*"retro-art"' "$toml" || true)"
  if [ "$count" -gt 0 ]; then
    local tmp="${toml}.tmp.$$"
    grep -Ev 'run[[:space:]]*=[[:space:]]*"retro-art"' "$toml" > "$tmp" || true
    mv "$tmp" "$toml"
  fi
  echo "$count"
}

test_png_valid() {
  local p="$1"
  [ -s "$p" ] || return 1
  local hdr
  hdr="$(od -An -tx1 -N8 "$p" 2>/dev/null | tr -d ' \n')"
  [ "$hdr" = "89504e470d0a1a0a" ]
}

find_yazi_cli() {
  if command -v yazi >/dev/null 2>&1; then
    command -v yazi
  elif [ -x "$HOME/.local/bin/yazi" ]; then
    echo "$HOME/.local/bin/yazi"
  elif [ -x "$HOME/.cargo/bin/yazi" ]; then
    echo "$HOME/.cargo/bin/yazi"
  else
    echo ""
  fi
}

# ==============================================================================
# ACTION: INSTALL
# ==============================================================================
if [ "$ACTION" = "install" ]; then
  echo "=== retro-art.yazi Installer v${PKG_VERSION} (Linux/macOS) ==="

  if [ ! -d "$YAZI_DIR" ]; then
    if [ "$INIT_MISSING" -ne 1 ]; then
      echo "[WARN] Yazi config directory not found: $YAZI_DIR"
      echo ""
      echo "  Please choose one of the following:"
      echo "    1. Install Yazi and run it once so it creates its config folder, then re-run ./install.sh."
      echo "    2. Run './install.sh --init' to automatically create '$YAZI_DIR' and yazi.toml."
      echo "    3. Specify a custom Yazi config folder: './install.sh --yazi-dir <path>'"
      echo "       (or set environment variable YAZI_CONFIG_HOME)."
      exit 2
    fi
    mkdir -p "$YAZI_DIR"
    echo "[INFO] Created Yazi config directory: $YAZI_DIR"
  fi

  SRC_RENDER="$SCRIPT_DIR/bin/retro_render"
  SRC_PROBE="$SCRIPT_DIR/bin/retro_probe"
  SRC_PLUGIN="$SCRIPT_DIR/plugin/retro-art.yazi"
  if [ ! -f "$SRC_RENDER" ]; then
    echo "[ERROR] Missing package binary: $SRC_RENDER" >&2
    exit 1
  fi
  if [ ! -f "$SRC_PLUGIN/main.lua" ]; then
    echo "[ERROR] Missing package plugin: $SRC_PLUGIN/main.lua" >&2
    exit 1
  fi

  echo "[1/3] Installing CLI binaries to $BIN_DIR ..."
  mkdir -p "$BIN_DIR"
  install -m 0755 "$SRC_RENDER" "$BIN_DIR/retro_render"
  if [ -f "$SRC_PROBE" ]; then
    install -m 0755 "$SRC_PROBE" "$BIN_DIR/retro_probe"
  fi
  case ":$PATH:" in
    *":$BIN_DIR:"*)
      echo "      '$BIN_DIR' already on PATH."
      ;;
    *)
      echo "      [NOTE] '$BIN_DIR' is not on your current PATH."
      echo "             Add: export PATH=\"$BIN_DIR:\$PATH\" to ~/.bashrc or ~/.zshrc"
      ;;
  esac

  echo "[2/3] Installing Yazi plugin to $PLUGIN_DST ..."
  mkdir -p "$PLUGIN_DST"
  cp -f "$SRC_PLUGIN/main.lua" "$PLUGIN_DST/main.lua"
  [ -f "$SRC_PLUGIN/init.lua" ] && cp -f "$SRC_PLUGIN/init.lua" "$PLUGIN_DST/init.lua"
  [ -f "$SRC_PLUGIN/VERSION" ] && cp -f "$SRC_PLUGIN/VERSION" "$PLUGIN_DST/VERSION"

  echo "[3/3] Configuring $YAZI_TOML ..."
  if [ -f "$YAZI_TOML" ]; then
    cp -f "$YAZI_TOML" "${TMPDIR:-/tmp}/yazi_toml.bak" 2>/dev/null || true
  fi
  TOML_RES="$(merge_yazi_toml "$YAZI_TOML")"
  echo "      yazi.toml ${TOML_RES} (Yazi 25.x/26.x url= previewer & preloader rules)."

  echo ""
  echo "[OK] retro-art.yazi v${PKG_VERSION} installed successfully!"
  echo "     Binaries : $BIN_DIR"
  echo "     Plugin   : $PLUGIN_DST"
  echo "     Config   : $YAZI_TOML"
  echo ""
  echo "Next steps:"
  echo "  - Run './status.sh' to verify version, config, and live rendering."
  echo "  - Restart Yazi (or clear cache) to preview .nfo/.diz/.ans/.xb/.rip/.vt/.cast/.dur files."
  exit 0
fi

# ==============================================================================
# ACTION: STATUS / TEST
# ==============================================================================
if [ "$ACTION" = "status" ] || [ "$ACTION" = "test" ]; then
  echo "=== retro-art.yazi Status & Self-Test (Package v${PKG_VERSION}) ==="
  ISSUES=0
  INSTALLED_ANY=0

  YAZI_BIN="$(find_yazi_cli)"
  if [ -n "$YAZI_BIN" ]; then
    YVER="$("$YAZI_BIN" --version 2>&1 | head -n 2 | tr '\n' ' ')"
    echo "  [OK]   Yazi CLI        : $YVER ($YAZI_BIN)"
  else
    echo "  [WARN] Yazi CLI        : not found on PATH"
  fi

  if [ -d "$YAZI_DIR" ]; then
    echo "  [OK]   Yazi config dir : $YAZI_DIR"
  else
    echo "  [MISS] Yazi config dir : $YAZI_DIR (not found)"
    ISSUES=$((ISSUES + 1))
  fi

  DST_RENDER="$BIN_DIR/retro_render"
  DST_PROBE="$BIN_DIR/retro_probe"
  BIN_VER=""
  if [ -x "$DST_RENDER" ]; then
    INSTALLED_ANY=1
    BIN_VER="$("$DST_RENDER" --version 2>&1 | head -n 1)"
    echo "  [OK]   retro_render    : $DST_RENDER ($BIN_VER)"
  else
    echo "  [MISS] retro_render    : $DST_RENDER"
    ISSUES=$((ISSUES + 1))
  fi

  if [ -x "$DST_PROBE" ]; then
    PVER="$("$DST_PROBE" --version 2>&1 | head -n 1)"
    echo "  [OK]   retro_probe     : $DST_PROBE ($PVER)"
  else
    echo "  [WARN] retro_probe     : not found at $DST_PROBE"
  fi

  PLUG_VER="unknown"
  [ -f "$PLUGIN_DST/VERSION" ] && PLUG_VER="$(tr -d ' \r\n' < "$PLUGIN_DST/VERSION")"
  if [ -f "$PLUGIN_DST/main.lua" ]; then
    INSTALLED_ANY=1
    echo "  [OK]   Plugin main.lua : $PLUGIN_DST (v${PLUG_VER})"
  else
    echo "  [MISS] Plugin main.lua : $PLUGIN_DST"
    ISSUES=$((ISSUES + 1))
  fi

  if [ -f "$YAZI_TOML" ]; then
    if command -v python3 >/dev/null 2>&1; then
      TOML_CHK="$(python3 - "$YAZI_TOML" <<'PYEOF'
import sys
try:
    import tomllib
except ImportError:
    print("NO_TOMLLIB")
    sys.exit(0)
from pathlib import Path
try:
    cfg = tomllib.loads(Path(sys.argv[1]).read_text(encoding="utf-8"))
except Exception as e:
    print(f"INVALID:{e}")
    sys.exit(0)
pl = cfg.get("plugin", {})
has_prev = any(r.get("run") == "retro-art" for r in pl.get("prepend_previewers", []))
has_prel = any(r.get("run") == "retro-art" for r in pl.get("prepend_preloaders", []))
if has_prev and has_prel:
    print("BOTH")
elif has_prev:
    print("PREV_ONLY")
else:
    print("NONE")
PYEOF
)"
      case "$TOML_CHK" in
        BOTH)
          INSTALLED_ANY=1
          echo "  [OK]   yazi.toml rules : valid TOML, previewers & preloaders configured"
          ;;
        PREV_ONLY)
          INSTALLED_ANY=1
          echo "  [WARN] yazi.toml rules : valid TOML, previewers configured (preloaders missing)"
          ;;
        NONE)
          echo "  [MISS] yazi.toml rules : no retro-art rules in $YAZI_TOML"
          ISSUES=$((ISSUES + 1))
          ;;
        NO_TOMLLIB)
          if grep -Eq 'run[[:space:]]*=[[:space:]]*"retro-art"' "$YAZI_TOML"; then
            INSTALLED_ANY=1
            echo "  [OK]   yazi.toml rules : retro-art rules present"
          else
            echo "  [MISS] yazi.toml rules : no retro-art rules in $YAZI_TOML"
            ISSUES=$((ISSUES + 1))
          fi
          ;;
        INVALID:*)
          echo "  [FAIL] yazi.toml       : ${TOML_CHK#INVALID:}"
          ISSUES=$((ISSUES + 1))
          ;;
      esac
    else
      if grep -Eq 'run[[:space:]]*=[[:space:]]*"retro-art"' "$YAZI_TOML"; then
        INSTALLED_ANY=1
        echo "  [OK]   yazi.toml rules : retro-art rules present"
      else
        echo "  [MISS] yazi.toml rules : no retro-art rules in $YAZI_TOML"
        ISSUES=$((ISSUES + 1))
      fi
    fi
  else
    echo "  [MISS] yazi.toml       : not found at $YAZI_TOML"
    ISSUES=$((ISSUES + 1))
  fi

  # Live rendering self-test against bundled samples
  if [ -x "$DST_RENDER" ]; then
    for sname in sample.ans sample.cast; do
      spath="$SCRIPT_DIR/samples/$sname"
      [ -f "$spath" ] || continue
      tmp_png="$(mktemp "${TMPDIR:-/tmp}/retro_selftest.XXXXXX.png")"
      if "$DST_RENDER" "$spath" --preview --out "$tmp_png" >/dev/null 2>&1 && test_png_valid "$tmp_png"; then
        sz="$(wc -c < "$tmp_png" | tr -d ' ')"
        echo "  [OK]   Self-test $sname : rendered valid PNG (${sz} bytes)"
      else
        echo "  [FAIL] Self-test $sname : render failed"
        ISSUES=$((ISSUES + 1))
      fi
      rm -f "$tmp_png"
    done
  fi

  echo ""
  if [ "$ISSUES" -eq 0 ]; then
    echo "[STATUS] INSTALLED & HEALTHY (Package v${PKG_VERSION}, Binary: ${BIN_VER}, Plugin: v${PLUG_VER})"
    exit 0
  elif [ "$INSTALLED_ANY" -eq 0 ]; then
    echo "[STATUS] NOT INSTALLED (run './install.sh' to install)"
    exit 3
  else
    echo "[STATUS] PARTIALLY INSTALLED (${ISSUES} issue(s) found; re-run './install.sh')"
    exit 1
  fi
fi

# ==============================================================================
# ACTION: UNINSTALL
# ==============================================================================
if [ "$ACTION" = "uninstall" ]; then
  echo "=== retro-art.yazi Uninstaller v${PKG_VERSION} (Linux/macOS) ==="

  echo "[1/3] Removing Yazi plugin..."
  if [ -d "$PLUGIN_DST" ]; then
    rm -rf "$PLUGIN_DST"
    echo "      Removed: $PLUGIN_DST"
  else
    echo "      Not present (already clean): $PLUGIN_DST"
  fi

  echo "[2/3] Cleaning retro-art rules from yazi.toml..."
  if [ -f "$YAZI_TOML" ]; then
    REM="$(clean_yazi_toml "$YAZI_TOML")"
    echo "      Removed ${REM} retro-art rule line(s) from $YAZI_TOML"
  else
    echo "      Not present: $YAZI_TOML"
  fi

  echo "[3/3] Removing CLI binaries..."
  for b in retro_render retro_probe; do
    if [ -f "$BIN_DIR/$b" ]; then
      rm -f "$BIN_DIR/$b"
      echo "      Removed: $BIN_DIR/$b"
    fi
  done

  echo ""
  echo "[OK] retro-art.yazi cleanly uninstalled."
  exit 0
fi

echo "[ERROR] Unknown action: $ACTION" >&2
show_usage
exit 2
