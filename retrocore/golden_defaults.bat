@echo off
REM ============================================================
REM  Golden rendering defaults for RetroArtCore (compile-time).
REM
REM  These set the curated DEC scan-line / cell-geometry look that the
REM  engine uses out of the box. They are passed to the compiler as /D
REM  macros and consumed by #ifndef guards at the top of retro_core.cpp.
REM
REM  Override any value before building by setting the matching RETRO_*
REM  environment variable, e.g.:
REM      set RETRO_CELL_WIDTH=11
REM      set RETRO_CELL_HEIGHT=24
REM      retrocore\build.bat
REM
REM  NOTE: keep this file pure ASCII (no non-ASCII comments). cmd.exe
REM  parses .bat in the OEM codepage, so UTF-8 text here corrupts parsing.
REM  Rationale lives in the docs (VT100 scan-line smoothness).
REM ============================================================

REM Character-cell width in px (8 = native CP437 font width, VT100 8x16 cell).
if not defined RETRO_CELL_WIDTH     set "RETRO_CELL_WIDTH=8"
REM Character-cell height in px (16 = native font height, VT100 1:2 aspect).
if not defined RETRO_CELL_HEIGHT    set "RETRO_CELL_HEIGHT=16"
REM DEC scan-line band thickness in px (1 = crisp terminal hairline at 8x16).
if not defined RETRO_SCAN_THICKNESS set "RETRO_SCAN_THICKNESS=1"
REM DEC scan-line dash length as %% of cell width (45 = ~5px/11px terminal dash).
if not defined RETRO_SCAN_DASH      set "RETRO_SCAN_DASH=45"
REM DEC scan-line dash alignment (1 = flush-left matching Windows Terminal, 0 = centred).
if not defined RETRO_SCAN_ALIGN     set "RETRO_SCAN_ALIGN=1"
REM DEC scan-line per-char jitter %% (0 = off; real terminal dashes have 0px jitter).
if not defined RETRO_SCAN_JITTER    set "RETRO_SCAN_JITTER=0"
REM True DEC double-width/height rendering (0 = off, faithful default).
if not defined RETRO_DEC_DOUBLE     set "RETRO_DEC_DOUBLE=0"

set "GOLDEN_DEFINES=/DRETRO_GOLDEN_CELL_WIDTH=%RETRO_CELL_WIDTH% /DRETRO_GOLDEN_CELL_HEIGHT=%RETRO_CELL_HEIGHT% /DRETRO_GOLDEN_SCAN_THICKNESS=%RETRO_SCAN_THICKNESS% /DRETRO_GOLDEN_SCAN_DASH=%RETRO_SCAN_DASH% /DRETRO_GOLDEN_SCAN_ALIGN=%RETRO_SCAN_ALIGN% /DRETRO_GOLDEN_SCAN_JITTER=%RETRO_SCAN_JITTER% /DRETRO_GOLDEN_DEC_DOUBLE=%RETRO_DEC_DOUBLE%"
exit /b 0