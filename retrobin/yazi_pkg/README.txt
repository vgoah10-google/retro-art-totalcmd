retro-art.yazi v@VERSION@ — Retro Art Preview Plugin for Yazi (v25.x / v26.x)
=============================================================================
Release Version / Git Tag : v@VERSION@
Repository                : https://github.com/vgoah10-google/retro-art-totalcmd

1. SUPPORTED FORMATS (支持格式)
-------------------------------
  .nfo / .diz   CP437 static text art (SAUCE width-aware)
  .ans          Classic CP437 ANSI, SAUCE FileType=2 ANSImation, and UTF-8 ANSI
                (auto-detected with 256-color SGR 38;5;N / 48;5;N support)
  .xb / .xbin   XBin binary snapshots (custom palette/font, RLE)
  .rip          RIPscrip v1.54+ vector art (640x400 EGA, Borland .CHR fonts)
  .vt / .large  VT100 terminal animations (G0/G1 SO/SI, DECSTBM, scan-lines)
  .cast         asciicast v2 NDJSON recordings
  .dur          Durdraw animations (v5-v8, gzip/plain JSON, 16/256-color,
                Unicode Block/Mosaic/Legacy Computing glyphs, variable delays)

2. PACKAGE CONTENTS (发行包内容)
--------------------------------
  VERSION                       Package version stamp (@VERSION@)
  README.txt / README.md        This detailed usage guide (v@VERSION@)
  bin/retro_render(.exe)        Prebuilt RetroArtCore PNG/ANSI CLI renderer
  bin/retro_probe(.exe)         Prebuilt RetroArtCore metadata inspector
  plugin/retro-art.yazi/        Yazi 25.x / 26.x Lua plugin (main.lua + init.lua + VERSION)
  samples/                      Offline self-test samples (sample.ans, sample.cast)
  Windows scripts:              install.bat, status.bat, uninstall.bat, yazi_manage.ps1
  Linux/macOS scripts:          install.sh,  status.sh,  uninstall.sh,  yazi_manage.sh

3. INSTALLATION (安装步骤)
--------------------------
[Windows]
  1) Extract retro-art-yazi-@VERSION@-win-x64.zip to any folder.
  2) Open PowerShell / CMD inside the extracted folder and run:

       install.bat              Install binaries, plugin, and merge yazi.toml rules
       install.bat --init       Same, auto-creating %APPDATA%\yazi\config if missing
       status.bat               Show installed version, config status & run PNG self-test
       uninstall.bat            Cleanly remove plugin, yazi.toml rules, binaries & PATH

[Linux / macOS]
  1) Extract the tarball and enter the folder:

       tar -xzf retro-art-yazi-@VERSION@-linux-x86_64.tar.gz
       cd retro-art-yazi-@VERSION@-linux-x86_64

  2) Run the management scripts:

       ./install.sh             Install binaries, plugin, and merge yazi.toml rules
       ./install.sh --init      Same, auto-creating ~/.config/yazi if missing
       ./status.sh              Show installed version, config status & run PNG self-test
       ./uninstall.sh           Cleanly remove plugin, yazi.toml rules & binaries

  Note (Linux): If ~/.local/bin is not yet in your PATH, add:
       export PATH="$HOME/.local/bin:$PATH"
  to your ~/.bashrc or ~/.zshrc and open a new terminal.

4. MISSING YAZI DIRECTORY & CUSTOM PATHS (目录缺失提示与自定义路径)
-------------------------------------------------------------------
  Default Yazi config directory:
    Windows     : %YAZI_CONFIG_HOME%  or  %APPDATA%\yazi\config
    Linux/macOS : $YAZI_CONFIG_HOME   or  ${XDG_CONFIG_HOME:-~/.config}/yazi

  If the Yazi config directory does not exist, `install` safely exits with
  code 2 (no partial writes) and guides you to:
    - Run Yazi once to initialize its config directory, OR
    - Re-run with `--init` to auto-create the directory and `yazi.toml`, OR
    - Pass `--yazi-dir <dir>` (or set `YAZI_CONFIG_HOME`).

  Optional flags supported by install / status / uninstall:
    --yazi-dir <dir>   Override Yazi config directory
    --bin-dir <dir>    Override CLI install directory
                       (default: %LOCALAPPDATA%\retro-art\bin or ~/.local/bin)
    --init             Auto-create missing Yazi config directory (install only)
    --no-path          Skip editing Windows user PATH (Windows only)
    -h, --help         Print full help

5. PREVIEWING & SCROLLING IN YAZI (在 Yazi 中使用)
--------------------------------------------------
  - Restart Yazi after installation (or clear old preview cache:
      Yazi 26.x: `ya cache clear`
      Yazi 25.x: `yazi --clear-cache`).
  - Hover over any supported art file to preview it at native resolution via
    Yazi's image protocol (Kitty / Sixel / iTerm2 / Chafa).
  - Use Yazi's preview scroll keys (default `K` / `J` or `Shift+Up/Down`):
      * Static tall art (.nfo/.diz/.ans/.xb/.xbin): pans vertically in 160px steps
      * Animations & RIP (.vt/.large/.cast/.rip): scrubs forward/back in 5% steps
      * Durdraw (.dur): steps through animation frames by frame index

6. CLI TOOLS & --help EXAMPLES (命令行用法)
-------------------------------------------
  retro_render --help          Full feature list, all options & 6 usage examples
  retro_render --version       Prints: retro_render @VERSION@
  retro_probe  --help          Metadata & diagnostic inspector options
  retro_probe  --version       Prints: retro_probe @VERSION@

  Examples:
    retro_render art.rip --out art.png
    retro_render anim.vt --preview --out preview.png
    retro_render movie.dur --time 2 --out frame2.png
    retro_render banner.ans --crop-y 320 --crop-h 640 --out slice.png

7. STATUS CHECK & UNINSTALL (状态检查与卸载)
--------------------------------------------
  - Run `status.bat` / `./status.sh` anytime to verify:
      * Yazi CLI version & config directory
      * Installed `retro_render` / `retro_probe` version (should match @VERSION@)
      * Installed plugin version & valid `yazi.toml` rules
      * Live PNG rendering self-test on bundled `samples/sample.ans` & `sample.cast`
      * Exit codes: 0 = INSTALLED & HEALTHY, 3 = NOT INSTALLED, 1 = ISSUES FOUND
  - Run `uninstall.bat` / `./uninstall.sh` to remove `retro-art.yazi`, strip
    only `run = "retro-art"` entries from `yazi.toml` (keeping all other user
    settings and plugins intact), and remove the installed CLI binaries.
