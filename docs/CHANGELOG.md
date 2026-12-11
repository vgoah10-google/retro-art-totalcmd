# Changelog

All notable releases of **RetroArt / RetroArtView** are documented in this file.
Versioning tracks the root [VERSION](file:///V:/pi-retro-art-totalcmd/VERSION) file, which is compiled into `RetroArtView.wlx64` (`About RetroArtView`) and packaged into `dist/RetroArtView-<ver>.zip` by [install_tc.bat](file:///V:/pi-retro-art-totalcmd/install_tc.bat).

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
