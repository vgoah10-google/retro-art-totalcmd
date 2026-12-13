# Changelog

All notable releases of **RetroArt / RetroArtView** are documented in this file.
Versioning tracks the root [VERSION](file:///V:/pi-retro-art-totalcmd/VERSION) file, which is compiled into `RetroArtView.wlx64` (`About RetroArtView`), `retro_render`, `retro_probe`, and stamped into all Total Commander & Yazi release packages and user guides.

---

## [1.7.0] - 2026-12-13

### Added
- **Complete Durdraw (`.dur`) format support** (`retrocore/src/retro_dur.cpp`, `retro_core.cpp`, `retro_json.cpp`, `retro_gzip.cpp`):
  - Supports format versions **v5 / v6 / v7 / v8+** (column-major & row-major `colorMap`, `sizeX`/`sizeY` & `columns`/`lines`), both **gzip-compressed** and **plain uncompressed JSON** `.dur` files.
  - Faithful Durdraw 16-color (1-based `fg` + `bg`) and 256-color (VGA 0..15 + xterm 16..255 + background stripping) palettes plus v5/v6 legacy upgrade tables (`legacy_256_to_256`, `legacy_16_to_256`, `legacy_16_to_16`).
  - UTF-16 surrogate pair (`\uD800-\uDBFF` + `\uDC00-\uDFFF`) → 4-byte UTF-8 JSON decoding and procedural pixel-exact Unicode rasterizer covering Block Elements (`U+2580–259F`), Diagonals (`U+2571–2573`), Triangles (`U+25E2–25E5`), Starbursts (`U+2733–2734`), and Unicode 13.0 Legacy Computing 60 Block Sextants (`U+1FB00–1FB3B`) & 44 Smooth Diagonal Wedges (`U+1FB3C–1FB6F`).
  - Per-frame variable `delay` playback timing (`delay > 0 ? delay : 1/fps`) and exact `end_percent == 1.0` replay reset.
  - Added 34-case `retrocore/test/test_dur_suite.py` covering 25 real Durdraw corpus files and Total Commander WLX64 detection.
- **UTF-8 ANSI & SGR 256-color support** (`retrocore/src/retro_ansi.cpp`, `retro_core.cpp`):
  - Strict multi-byte UTF-8 auto-detection (BOM or ≥3-byte sequences, zero false positives on CP437 `.ans`/`.nfo`/`.diz`) plus SGR `38;5;N` / `48;5;N`, fixing Durdraw UTF-8 ANSI exports (`examples/indyz-kali.utf8.ans`).
- **Total Commander `.dur` / `.xbin` / `.large` detection** (`retroview/retroview.c`):
  - Updated `ListGetDetectString` to include `EXT="DUR"`, `EXT="XBIN"`, `EXT="LARGE"`, and added dedicated bilingual `README.md` inside `dist/RetroArtView-1.7.0.zip`.
- **Cross-platform Yazi 25.x / 26.x release packages & 88-case test framework**:
  - Upgraded `retro-art.yazi` to `main.lua` (`@since 25.5.28`) with `preload`/`peek`/`seek` and `init.lua` compatibility shim; fixed asciicast v2 `.cast` JSON event decoding.
  - Added self-contained Windows (`package_yazi.bat` → `retro-art-yazi-1.7.0-win-x64.zip`) and Linux (`package_yazi.sh` → `retro-art-yazi-1.7.0-linux-x86_64.tar.gz`) release packages with `install`, `status` (version + live PNG self-test), `uninstall`, missing Yazi directory hints, and detailed usage guides.
  - Added full `--help` / `-h` and `--version` / `-V` documentation to `retro_render` and `retro_probe`.
- **Terminal-faithful VT100 rendering** (`retro_ansi.cpp`, `retro_core.cpp`):
  - G0/G1 + `SO`/`SI`, ECMA-48 CSI private prefix parsing, `cy == bot` scroll-region check, SGR 4 underline on spaces & scan-lines, body-band scan-lines, and removal of obsolete `scanLineJitter` / dead compile flags.

---

## [1.6.0] - 2026-12-12 (`feat/rip-engine` merged to `main`)

### Added
- **Self-contained RIPscrip engine** (`retrocore/src/retro_rip.cpp`, `retrocore/src/retro_rip_fonts.h`):
  - Full 640×400 EGA rendering with Borland `.CHR` stroked vector fonts (`BOLD`/`TRIP`/etc.), EGA-64 palette remapping (`Q`/`a`), BGI primitives (`L`/`R`/`C`/`O`/`V`/`A`/`I`/`i`/`P`/`p`/`B`/`Z`), 11 BGI fill patterns + patterned floodfill, COPY/XOR write modes, interactive buttons/icons/clipboard/mouse, and RIPtermJS-aligned tokenizer state machine (`ST_ANSI`, `^A`/`^B`, `\x1b[1!`/`\x1b[2!`).
  - Reaches **101/104 >= 90%** similarity on the RIPtermJS reference corpus (`cmp_rip_refs.py`, `BEAR.RIP` **98.7%** / `_bearscore.py` **95.2%**).
- **RIPscrip baud-rate playback & frame seeking** (`docs/RIP_playback_design.md`):
  - Opening `.rip` files renders full-speed immediately while populating toolbar playback controls (`▶`, `115.2k`, seekbar `0..1000` at end).
  - Pressing `▶` or `Space` replays from byte 0 at virtual serial rate (`bps / 10` bytes/sec under 8N1 framing, default **115.2 kbps**).
  - Clicking speed (`IDC_SPEED`) cycles `9.6k → 14.4k → 19.2k → 28.8k → 38.4k → 57.6k → 115.2k → 230.4k → 460.8k` via `retro_set_baud_rate()`.
  - Dragging the seekbar pauses playback and lands cleanly on discrete RIP command frames via snapshot-backed seek.
- **Public C ABI** (`retro_core.h`): `retro_get_format()`, `retro_set_baud_rate()`, `retro_get_baud_rate()`.
- **Unified versioning**: introduced root `VERSION` file consumed by both `retroview/build.bat` (`RAV_VER_STR`) and `install_tc.bat`, fixing the About vs. dist version mismatch (`1.1.0` vs. `1.5.0`).
- **Tests**: `retrocore/test_rip_playback.cpp`, expanded `retroview/test_wlx_host.cpp`, `cmp_rip_refs.py`, and `browsertest/` harness.

---

## [1.5.0] - 2026-12-07
- Initial 640×400 RIPscrip rendering backend integration and packaging bump (`1.5.0`).

## [1.4.0] - 2026-12-06
- Snapshot-based seeking for fixed-screen VT animations; `Esc` closes preview even when seekbar holds focus; restored `.nfo`/`.diz` background defaults (`1.4.0`).

## [1.3.0] - 2026-12-05
- Bounds-guarded DEC staircase detector, compile-time golden scan-line defaults (`golden_defaults.bat`), Durdraw `.dur` regression coverage (`1.3.0`).

## [1.2.0] - 2026-12-04
- Per-format cell height support, DEC scan-line dash length / alignment / jitter settings, OOB cell-width crash fix (`1.2.0`).

## [1.1.0] - 2026-12-04
- Updated TC installer packaging (`1.1.0`), settings dialog and INI persistence beside DLL.

## [1.0.0] - 2026-12-03
- Initial release: unified `retrocore` engine, `RetroArtView.wlx64` Total Commander plugin, and `retrobin` Yazi renderer.
