# RetroArt - Unified Retro Art Engine for Total Commander & Yazi

> **Version: `v1.7.0`** (single-source `VERSION` synced with Git tags, Total Commander `About RetroArtView`, CLI `--version`, and release packages)

A single **C/C++ core engine** (`retrocore`) that parses retro text/vector art
formats and rasterizes them into a shared 32-bit BGRA pixel framebuffer,
driving **two frontends**:

| Frontend | Target | Form |
|----------|--------|------|
| `retroview` | Total Commander / Double Commander Lister | `.wlx64` DLL (Windows) |
| `retrobin`  | Yazi file manager preview pane | `retro_render` CLI + `retro-art.yazi` Lua plugin (cross-platform) |

This matches the architecture in `docs/what.md`:
- **Format parsing is the only per-format code.** NFO / ANS / XBin / CAST
  converge on a unified character grid → RGBA framebuffer. RIP is the one
  exception: it is pixel-addressed vector art, so the built-in self-contained
  RIPscrip engine renders straight to the BGRA raster and sets `pixelsReady`,
  bypassing the cell grid (see `retrocore/src/retro_rip.cpp`).
- Animation uses a virtual-clock ticker (baud-rate for ANSImation and RIPscrip).
- Both frontends consume the core's BGRA buffer (Win32 DIB for the Lister,
  PNG for Yazi's image protocol).

## Supported formats

| Format | Type | Notes |
|--------|------|-------|
| `.nfo` / `.diz` | Static | CP437 text, wrapped at SAUCE width |
| `.ans` | Static + **animated** + **UTF-8** | ANSI X3.64 state machine; SAUCE `FileType=2` → ANSImation; auto-detected UTF-8 ANSI (e.g. Durdraw exports) + 256-color SGR (`38;5;N` / `48;5;N`) |
| `.xb` / `.xbin` | Static | XBin binary snapshot (custom palette/font, RLE) |
| `.rip` | Static + **playable** | Self-contained RIPscrip v1.54+ vector engine (`101/104 >= 90%` on RIPtermJS corpus) — 640×400 EGA (4:3), Borland `.CHR` stroked fonts, BGI primitives/fill patterns/floodfill; loads full-speed immediately, replays from start at 115.2 kbps (`9.6k..460.8k`), supports exact command-frame seeking |
| `.cast` | **animated** | asciicast v2 NDJSON timeline (JSON header + event stream decoder) |
| `.vt` / `.large` | **animated** | VT100 terminal animation stream (G0/G1 `SO`/`SI`, DECSTBM, scan-lines) |
| `.dur` | Static + **animated** | Durdraw full format support (v5–v8, gzip & plain JSON, 16/256-color palettes & legacy upgrades, Unicode Block/Mosaic/Legacy Computing sextants & wedges, per-frame variable delays) |

## Project layout

```
VERSION                 Single source of truth for RetroArtView release version (About + dist ZIP)
retrocore/              Shared engine (static lib, C ABI)
  include/retro_core.h  Public C API
  src/retro_core.cpp    Context, format dispatch, rasterizer, animation
  src/retro_ansi.cpp    ANSI X3.64 terminal state machine (NFO/ANS/CAST)
  src/retro_dur.cpp     Durdraw .dur parser (gzip + JSON + frames)
  src/retro_gzip.cpp    Minimal gzip inflate (RFC 1951/1952)
  src/retro_json.cpp    Minimal JSON DOM parser
  src/retro_font.h      Embedded CP437 8x16 font (from moebius CP437.F16)
  src/retro_rip.cpp     Self-contained RIPscrip engine + snapshot-based playback/seek
  src/retro_rip_fonts.h Embedded Borland .CHR vector fonts
docs/CHANGELOG.md       Release changelog (v1.0.0 .. v1.6.0)
docs/RIP_playback_design.md  RIPscrip baud-rate playback & frame-seek design + test report
  build.bat             Windows: builds retrocore.lib + retro_probe.exe
  build.sh              Linux/macOS: builds libretrocore.a + retro_probe
retroview/              Total Commander Lister plugin
  retroview.c           WLX v2.13 implementation, DIB + StretchBlt, zoom/pan
  retroview.def         Exported WLX symbols
  build.bat             Builds RetroArtView.wlx64
retrobin/               Yazi plugin & CLI tools (cross-platform)
  retro_render.cpp      CLI: renders any format to PNG / ANSI text (`--help` for full docs)
  retro-art.yazi/
    main.lua            Yazi 25.x / 26.x previewer & preloader plugin
    init.lua            Compatibility shim for older Yazi releases
  yazi_pkg/             Self-contained release package scripts (install/status/uninstall)
  test_yazi_plugin.py   Cross-platform 5-suite (82-case) Yazi & CLI test framework
  test_yazi_lua.lua     Headless LuaJIT Yazi runtime harness
  build.bat             Windows: builds retro_render.exe
  build.sh              Linux/macOS: builds retrocore + retro_render (ELF)
```

## Packaging & install scripts

| Script | Platform | Purpose |
|--------|----------|---------|
| `install_tc.bat` | Windows | Build `retroview` + package `dist/RetroArtView-<ver>.zip` auto-install package |
| `package_yazi.bat` | Windows | Build core/CLI + package standalone `dist/retro-art-yazi-<ver>-win-x64.zip` |
| `package_yazi.sh` | Linux/macOS | Build core/CLI + package standalone `dist/retro-art-yazi-<ver>-<os>-<arch>.tar.gz` |
| `install_yazi.bat` | Windows | One-shot build, package, and install Yazi plugin + CLI binaries |
| `install_yazi.sh` | Linux/macOS | One-shot build, package, and install Yazi plugin + CLI binaries |
| `install_tc.sh` | Linux/macOS | Note: TC is Windows-only (no-op) |
| `make_tc_install.ps1` | Windows | Helper: write `pluginst.inf` (UTF-16 LE) + zip the TC auto-install package |

Both Yazi release managers merge `prepend_previewers` and `prepend_preloaders`
into an existing `[plugin]` table (never creating a duplicate, which TOML
forbids), strip any legacy `run = "retro-art"` rules on upgrade, and write
UTF-8 without BOM.

## Build

### Windows (MSVC x64)

1. Build the core:
   ```
   cd retrocore && build.bat
   ```
2. Build the Total Commander Lister plugin:
   ```
   cd retroview && build.bat      → build\RetroArtView.wlx64
   ```
3. Build the Yazi renderer:
   ```
   cd retrobin && build.bat       → build\retro_render.exe
   ```

Requires Visual Studio 2022 Community (or adjust `VSDIR` in each `build.bat`).

### Linux / macOS (clang++ or g++)

```
cd retrobin && ./build.sh        → build/retro_render (ELF)
```

`build.sh` compiles the core + CLI together with `-std=c++17`, no external
libraries. Set `CXX` to pick a compiler (`CXX=g++ ./build.sh`).

### One-shot packaging & install

- Windows Total Commander: `install_tc.bat` → `dist/RetroArtView-<ver>.zip`
- Windows Yazi release package: `package_yazi.bat` → `dist/retro-art-yazi-<ver>-win-x64.zip`
- Linux/macOS Yazi release package: `./package_yazi.sh` → `dist/retro-art-yazi-<ver>-<os>-<arch>.tar.gz`
- Dev one-shot build + install: `install_yazi.bat` (Windows) / `./install_yazi.sh` (Linux/macOS)

## Install

### Total Commander

**Auto-install (recommended):** run `install_tc.bat` to build
`dist/RetroArtView-<ver>.zip`, then open that zip in Total Commander (>= 6.5)
or double-click it. TC detects `pluginst.inf` and offers to install the plugin
into `plugins\wlx\RetroArtView\` automatically.

**Manual:** copy `retroview\build\RetroArtView.wlx64` to your Total Commander
plugins directory, then add it as a Lister plugin (`Configuration > Options >
Lister > Add`). The `ListGetDetectString` registers `.nfo/.ans/.xb/.xbin/.rip/
.cast/.diz/.vt/.dur/.large`.

Ini options (`[Settings]` section of the plugin ini):

```ini
Center=1            ; center when smaller than the window (default: on)
Background=         ; empty = the default white window background
Text=               ; empty = black (when the art has no explicit colour)
FitToWindow=0       ; start in fit-to-window mode
Speed=1             ; initial playback speed (0.5 / 1 / 2 / 4)
```

By default the area around the art is the **default white window background**
(no Lister colour is read). Set `Background=RRGGBB` (or `BgColor=`) in the
plugin ini to override. Colour values may be decimal 0..16777215 or hex RRGGBB.

The plugin reads and writes its settings from a `RetroArtView.ini` located
**beside the plugin DLL** (in the plugin's own directory). This file is
auto-created with defaults the first time the plugin loads, so you can find
and edit it next to `RetroArtView.wlx64` (see
`retroview/RetroArtView.ini.example`).

Only the viewer/UI options above (plus `DecDouble=0/1`) are configurable.
The **DEC scan-line look** (`RETRO_SCAN_THICKNESS=1`, `RETRO_SCAN_DASH=45`,
`RETRO_SCAN_ALIGN=1`) is compiled into `retrocore.lib` via
`retrocore/golden_defaults.bat` and intentionally not exposed as ini keys — see
`docs/VT100 扫描线平滑原理（pv 子弹轨迹）.md` for the rationale and how to
override them at build time.

**Animation & RIP playback controls** (shown on the toolbar for animated `.ans`/`.cast`/`.vt`/`.dur` and `.rip` files):

| Control | Function |
|---------|----------|
| `▶` / `⏸` | Single play/pause toggle button (for `.rip`, clicking `▶` at end restarts from byte 0) |
| Speed (`x1` / `115.2k`) | Cycle `x0.5 → x1 → x2 → x4` (VT/ANS/CAST/DUR) or `9.6k .. 460.8k` serial kbps (`.rip`, default `115.2k`) |
| Time bar | Drag to seek (for `.rip`, pauses during drag and stops cleanly on discrete RIP command frames) |

When playback reaches the end of the stream it **stops automatically on the
last frame** and the button returns to `▶`. `.vt` files play as a timeline
animation from the beginning (like [theattyr](https://github.com/orhun/theattyr));
`.rip` files render at full speed on open (seekbar at end, `▶` ready to replay at 115.2 kbps).

Keyboard: mouse wheel = scroll, `Ctrl`+wheel = zoom, `+`/`-`/`0` = zoom,
`F` = fit, `Space` = play/pause animation.

View rendering uses a persistent double-buffer (no flicker) and smooth
scaling (`HALFTONE` for non-integer zoom, crisp `COLORONCOLOR` for integer
zoom) so panning/zooming is smooth without sharp geometric distortion.
Toggling fit returns to a true **1:1 (100%)** view, and the last fit/1:1
choice is remembered in the plugin ini for the next window. Animation canvases
are locked to their final size so the viewport does not resize mid-playback.

### Yazi (v25.x / v26.x)

#### 1. Build a self-contained release package (optional)

- **Windows:** run `package_yazi.bat` → produces `dist/retro-art-yazi-<ver>-win-x64.zip`
- **Linux / macOS:** run `./package_yazi.sh` → produces `dist/retro-art-yazi-<ver>-<os>-<arch>.tar.gz`

Each release archive is completely self-contained (`bin/retro_render`,
`bin/retro_probe`, `plugin/retro-art.yazi/{main.lua,init.lua,VERSION}`,
offline test `samples/`, and `install` / `status` / `uninstall` scripts).

#### 2. Install, check status/test, and uninstall from the release package

**Windows** (extract `retro-art-yazi-<ver>-win-x64.zip` and run inside the extracted folder):
```bat
install.bat                  :: Install CLI binaries, plugin, and yazi.toml rules
install.bat --init           :: Same, auto-creating %APPDATA%\yazi\config if missing
status.bat                   :: Print version, check config, and run live PNG self-test
uninstall.bat                :: Cleanly remove plugin, yazi.toml rules, and CLI binaries
```

**Linux / macOS** (extract `retro-art-yazi-<ver>-<os>-<arch>.tar.gz` and run inside the extracted folder):
```bash
tar -xzf retro-art-yazi-<ver>-linux-x86_64.tar.gz
cd retro-art-yazi-<ver>-linux-x86_64
./install.sh                 # Install CLI binaries, plugin, and yazi.toml rules
./install.sh --init          # Same, auto-creating ~/.config/yazi if missing
./status.sh                  # Print version, check config, and run live PNG self-test
./uninstall.sh               # Cleanly remove plugin, yazi.toml rules, and CLI binaries
```

> **Missing Yazi config directory:** If the default Yazi config directory
> (`%APPDATA%\yazi\config` on Windows, `~/.config/yazi` on Linux/macOS) does
> not exist, `install` exits cleanly with code `2` and prints clear hints:
> initialize Yazi once, re-run with `--init`, or specify a custom directory via
> `--yazi-dir <path>` (or environment variable `YAZI_CONFIG_HOME`). You can
> also override the binary install path with `--bin-dir <path>`.

#### 3. Manual configuration reference (`yazi.toml`)

```toml
[plugin]
prepend_preloaders = [
  { url = "*.{nfo,NFO,diz,DIZ,ans,ANS,xb,XB,xbin,XBIN,rip,RIP,cast,CAST,vt,VT,dur,DUR,large,LARGE}", run = "retro-art" },
]
prepend_previewers = [
  { url = "*.{nfo,NFO,diz,DIZ,ans,ANS,xb,XB,xbin,XBIN,rip,RIP,cast,CAST,vt,VT,dur,DUR,large,LARGE}", run = "retro-art" },
]
```

#### 4. CLI usage & `--help`

Both CLI executables provide built-in documentation, parameter explanations,
and concrete examples:

```bash
retro_render --help          # Full renderer features, options, and examples
retro_render --version
retro_probe  --help          # Metadata & diagnostic inspector options
retro_probe  --version
```

## Core API (retrocore/include/retro_core.h)

```c
RetroContext* retro_create(void);
void          retro_destroy(RetroContext*);
int  retro_load_file(RetroContext*, const wchar_t* path, RetroFormat hint);
int  retro_load_file_utf8(RetroContext*, const char* utf8_path, RetroFormat hint);
int  retro_load_memory(RetroContext*, const uint8_t* data, size_t len, RetroFormat hint);
int  retro_is_animated(const RetroContext*);
RetroFormat retro_get_format(const RetroContext*);
void retro_set_baud_rate(RetroContext*, int bps);
int  retro_get_baud_rate(const RetroContext*);
int  retro_tick(RetroContext*, double delta_seconds);   /* 1 = redraw, 2 = end */
void retro_seek_percent(RetroContext*, double percent);
double retro_get_percent(const RetroContext*);
void retro_seek_frame(RetroContext*, int frame);
int  retro_get_frame_count(const RetroContext*);
int  retro_get_width(const RetroContext*);               /* px */
int  retro_get_height(const RetroContext*);              /* px */
const uint8_t* retro_get_pixels(const RetroContext*);    /* BGRA, top-down */
size_t retro_export_text(const RetroContext*, char* out, size_t cap,
                         int skip_rows, int max_rows);
```

## Testing

- **Yazi plugin, CLI & release package test framework (Windows & Linux, 82 cases):**
  ```bash
  python3 retrobin/test_yazi_plugin.py
  ```
  Covers CLI `--help`/`--version` & options, local Yazi installation, real
  LuaJIT `main.lua` execution (`preload`/`peek`/`seek`/cache invalidation),
  all 10 supported formats across every file in `examples/` + `.xbin`/`.cast`,
  and the full release-package lifecycle (extract, missing-dir hint,
  `install --init`, idempotent upgrade, `status` self-test, `uninstall`).
  See `docs/Yazi_插件测试框架与全格式验证报告.md` for full test tables and results.
- **Quick CLI inspection:**
  `retrocore\build\retro_probe.exe <file> [--text] [--out f.ppm]` (Windows) or
  `retrobin/build/retro_render <file> --probe` (Linux) dumps metadata and can
  render to PPM/PNG for inspection. Example outputs in `examples/`.

### Rendering regression standard (golden master)

`python retrocore/test/regr_render.py` renders every `examples/` file with the
golden defaults and compares each output byte-for-byte against a committed
baseline in `retrocore/test/golden_renders/`. **Any refactor that changes a
render fails the test** — features cannot be silently lost.

- `PASS` = all formats byte-identical to baseline.
- A failure means output changed. **Do not re-base just to go green**; first
  prove the change is an intended feature update.
- For an intentional visual change: `python retrocore/test/regr_render.py
  --rebase`, then commit the refreshed baselines and describe *what* changed
  and *why* in the commit message.

Run it after any change to `retrocore/` (the rendering path).

## Reference implementations studied

- `nfohex-tc` (github.com/vgoah10-google/nfohex-tc) — WLX Lister plugin,
  off-screen DIB rasterization + HALFTONE StretchBlt, ANSI terminal emulator.
- `moebiusXBIN` (in this repo) — XBin/font/palette parsing & rendering.
- `libansilove` (github.com/ansilove/libansilove) — canonical XBin decoder
  (attribute byte high-nibble=bg, low-nibble=fg; 6-bit→8-bit palette).
