@echo off
REM ============================================================
REM  Golden VT100 DEC scan-line defaults for RetroArtCore (compile-time).
REM
REM  Consumed ONLY by retrocore\src\retro_core.cpp via #ifndef guards.
REM  Override before building by setting the matching RETRO_* env var, e.g.:
REM      set RETRO_SCAN_ALIGN=0
REM      retrocore\build.bat
REM
REM  Removed obsolete/dead build flags:
REM    - RETRO_SCAN_JITTER : removed (real terminals have 0px jitter)
REM    - RETRO_CELL_WIDTH / RETRO_CELL_HEIGHT : dead (overwritten by every
REM      format loader's native fontW/fontH; use CLI --cell-width/--cell-height
REM      for runtime geometry experiments)
REM    - RETRO_DEC_DOUBLE  : redundant (runtime DecDouble setting in
REM      RetroArtView.ini / Settings dialog and CLI --dec-double, default 0)
REM
REM  NOTE: keep this file pure ASCII (cmd.exe parses .bat in OEM codepage).
REM ============================================================

REM DEC scan-line band thickness in px (1 = crisp terminal hairline at 8x16; 2 = bold).
if not defined RETRO_SCAN_THICKNESS set "RETRO_SCAN_THICKNESS=1"
REM DEC U+23BA-23BD dash width as %% of cell width (45 = ~5px/11px Windows Terminal; 100 = solid).
if not defined RETRO_SCAN_DASH      set "RETRO_SCAN_DASH=45"
REM DEC U+23BA-23BD dash alignment (1 = flush-left Windows Terminal, 0 = centred symmetric).
if not defined RETRO_SCAN_ALIGN     set "RETRO_SCAN_ALIGN=1"

set "GOLDEN_DEFINES=/DRETRO_GOLDEN_SCAN_THICKNESS=%RETRO_SCAN_THICKNESS% /DRETRO_GOLDEN_SCAN_DASH=%RETRO_SCAN_DASH% /DRETRO_GOLDEN_SCAN_ALIGN=%RETRO_SCAN_ALIGN%"
exit /b 0
