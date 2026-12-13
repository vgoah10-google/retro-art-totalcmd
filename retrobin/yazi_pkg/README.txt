retro-art.yazi - Retro Art Preview Plugin for Yazi (v25.x / v26.x)
==================================================================

Supported formats:
  .nfo / .diz   CP437 static text art (SAUCE-aware)
  .ans          ANSI X3.64 static art & ANSImation
  .xb / .xbin   XBin binary snapshots (custom palette/font, RLE)
  .rip          RIPscrip v1.54+ vector art (640x400 EGA)
  .vt / .large  VT100 terminal animations
  .cast         asciicast v2 NDJSON recordings
  .dur          Durdraw multi-frame gzip JSON animations

QUICK START
-----------
Windows (extract zip first):
  install.bat                  Install plugin, CLI binaries, and yazi.toml rules
  install.bat --init           Same, creating %APPDATA%\yazi\config if missing
  status.bat                   Check installed version, config, and run self-test
  uninstall.bat                Cleanly remove plugin, yazi.toml rules, and CLI

Linux / macOS (extract tar.gz first):
  ./install.sh                 Install plugin, CLI binaries, and yazi.toml rules
  ./install.sh --init          Same, creating ~/.config/yazi if missing
  ./status.sh                  Check installed version, config, and run self-test
  ./uninstall.sh               Cleanly remove plugin, yazi.toml rules, and CLI

CUSTOM PATHS
------------
  --yazi-dir <dir>   Override Yazi config folder (or set YAZI_CONFIG_HOME)
  --bin-dir <dir>    Override CLI install folder (default: %LOCALAPPDATA%\retro-art\bin
                     on Windows, ~/.local/bin on Linux/macOS)
  --help             Print full usage help

CLI HELP
--------
  retro_render --help          Full renderer feature list, parameters & examples
  retro_probe  --help          Metadata & diagnostic inspector help
