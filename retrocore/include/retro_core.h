/*
 * retro_core.h - RetroArtCore public C ABI
 *
 * A single unified engine that parses retro text/vector art formats
 * (NFO / ANS / XBin / RIP / CAST) and rasterizes them into a shared
 * 32-bit BGRA pixel framebuffer, plus an optional ANSI/UTF-8 text
 * export for terminal frontends.
 *
 * Design goals (from docs/what.md):
 *   - Format parsing is the ONLY per-format code.
 *   - All formats converge on a unified character grid / RGBA framebuffer.
 *   - Animation uses a virtual-clock ticker (baud-rate / timestamp driven).
 *   - The frontends (Total Commander .wlx, Yazi CLI) share this engine.
 *
 * License: MIT (see LICENSE)
 */
#ifndef RETRO_CORE_H
#define RETRO_CORE_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Opaque engine context. */
typedef struct RetroContext RetroContext;

/* Format hint / auto-detection result. */
typedef enum RetroFormat {
    RETRO_FMT_AUTO = 0,   /* sniff from magic + SAUCE */
    RETRO_FMT_NFO,        /* plain CP437 text, 80-col wrap */
    RETRO_FMT_ANS,        /* ANSI X3.64 stream (static or ANSImation) */
    RETRO_FMT_XBIN,       /* eXtended BIN (binary screen snapshot) */
    RETRO_FMT_RIP,        /* RIPscrip vector script */
    RETRO_FMT_CAST,       /* asciicast v2 (NDJSON timeline) */
    RETRO_FMT_VT,         /* VT100 stream, played as animation */
    RETRO_FMT_DUR         /* Durdraw .dur (gzip JSON frame animation) */
} RetroFormat;

/* ------------------------------------------------------------------ */
/* Lifecycle                                                           */
/* ------------------------------------------------------------------ */

/* Create a context. Returns NULL on allocation failure. */
RetroContext* retro_create(void);

/* Destroy a context (NULL-safe). */
void retro_destroy(RetroContext* ctx);

/* Load a file by wide-character path (UTF-16 on Windows, UTF-32 on POSIX).
   `hint` may be RETRO_FMT_AUTO to sniff. Returns 1 on success, 0 on failure. */
int retro_load_file(RetroContext* ctx, const wchar_t* path, RetroFormat hint);

/* Load a file by UTF-8 path. Works on all platforms (Windows converts to
   UTF-16 internally). Prefer this for cross-platform callers. */
int retro_load_file_utf8(RetroContext* ctx, const char* path, RetroFormat hint);

/* Load from an in-memory buffer. `hint` may be RETRO_FMT_AUTO. */
int retro_load_memory(RetroContext* ctx, const uint8_t* data, size_t len,
                      RetroFormat hint);

/* Last error message (static, valid until next call on this context). */
const char* retro_last_error(const RetroContext* ctx);

/* ------------------------------------------------------------------ */
/* Document information                                                */
/* ------------------------------------------------------------------ */

/* Character-grid dimensions (columns x rows). */
int retro_get_cols(const RetroContext* ctx);
int retro_get_rows(const RetroContext* ctx);

/* True when the stream carries multiple frames / an animation timeline. */
int retro_is_animated(const RetroContext* ctx);

/* Active document format (RETRO_FMT_*). Returns RETRO_FMT_AUTO if unloaded. */
RetroFormat retro_get_format(const RetroContext* ctx);

/* True when the ANSI stream uses iCE colors (16 backgrounds, no blink). */
int retro_is_ice_colors(const RetroContext* ctx);

/* Embedded font metrics in pixels (width is 8, or 9 for 9-px line font). */
int retro_get_font_width(const RetroContext* ctx);
int retro_get_font_height(const RetroContext* ctx);

/* Character-cell width override (pixels). 0 = auto (fontW, default 8 for the
   8x16 font, a 1:2 cell aspect matching the DEC VT100's physical ~1:2.08).
   A value > 0 stretches each glyph horizontally (nearest-neighbour from the
   8-dot source font) and lengthens the DEC scan-line dashes to fill the wider
   cell, so they connect more -- closer to how a wider terminal font renders
   them. The raster size (retro_get_width) follows this width. */
void retro_set_cell_width(RetroContext* ctx, int w);
int  retro_get_cell_width(const RetroContext* ctx);

/* Character-cell height override (pixels). 0 = auto (fontH, default 16 for the
   8x16 font, a 1:2 cell aspect). A value > 0 resamples each glyph vertically
   (nearest-neighbour from the 16-row source font) to fill the taller cell,
   spreading rows apart -- e.g. to match a Linux terminal's taller line pitch
   (the gap between a DEC bullet-head's top/bottom lines). The raster size
   (retro_get_height) follows this height. Use with cell_width to set the exact
   cell aspect: 8x16 = DEC VT100, ~8x18 = Linux terminal. */
void retro_set_cell_height(RetroContext* ctx, int h);
int  retro_get_cell_height(const RetroContext* ctx);

/* ------------------------------------------------------------------ */
/* Unified pixel framebuffer (32-bit BGRA, top-down rows)              */
/* ------------------------------------------------------------------ */

/* Full raster size in pixels. */
int retro_get_width(const RetroContext* ctx);
int retro_get_height(const RetroContext* ctx);

/* Pointer to the raster. Layout: width*height*4 bytes, row-major,
   each pixel BGRA (B,G,R,A) in memory. Owned by the context; valid
   until the next load / tick. Returns NULL if nothing rendered. */
const uint8_t* retro_get_pixels(const RetroContext* ctx);

/* ------------------------------------------------------------------ */
/* Animation / playback control                                        */
/* ------------------------------------------------------------------ */

/* Advance the virtual clock by `delta_seconds` and consume the byte
   stream accordingly. Returns 1 if the framebuffer changed (needs a
   redraw), 0 if unchanged. For static documents always returns 0. */
int retro_tick(RetroContext* ctx, double delta_seconds);

/* Jump to a fractional play position 0.0..1.0. */
void retro_seek_percent(RetroContext* ctx, double percent);

/* Current play position 0.0..1.0. */
double retro_get_percent(const RetroContext* ctx);

/* Number of discrete frames for ANSImation streams (count of 0x1A
   frame separators). Returns 0 for static documents. */
int retro_get_frame_count(const RetroContext* ctx);

/* Jump to a specific frame (0-based). For static documents this is a
   no-op. Clamps to the valid range. */
void retro_seek_frame(RetroContext* ctx, int frame);

/* Query or override the virtual serial baud rate (bits per second) used by
   baud-driven animations (default: 14400 for ANSImation/VT, 115200 for RIP).
   Bytes per second = baud / 10.0 (8N1 framing).  Clamped to >= 300 bps. */
void retro_set_baud_rate(RetroContext* ctx, int bps);
int  retro_get_baud_rate(const RetroContext* ctx);

/* ------------------------------------------------------------------ */
/* Text export (for terminal frontends)                                */
/* ------------------------------------------------------------------ */

/* Render the character grid as UTF-8 + ANSI SGR color codes.
   Writes at most `outcap` bytes (including a terminating NUL) into `out`
   starting from `skip_rows` for `max_rows` rows (0 = all).
   Returns the number of bytes written (excluding NUL). */
size_t retro_export_text(const RetroContext* ctx, char* out, size_t outcap,
                         int skip_rows, int max_rows);

/* ------------------------------------------------------------------ */
/* Cell-level access (diagnostics / tooling)                           */
/* ------------------------------------------------------------------ */

/* Reads one cell. `code` (0..255), `fg`/`bg` (0..15). Returns 0 if the
   cell is out of bounds or no grid is loaded. */
int retro_get_cell(const RetroContext* ctx, int col, int row,
                   uint8_t* code, uint8_t* fg, uint8_t* bg);

/* ------------------------------------------------------------------ */
/* Rendering options                                                   */
/* ------------------------------------------------------------------ */

/* Enable true DEC double-width / double-height rendering (default off).
   When off (0), DEC line attributes (ESC # 3/4/6) are ignored and each
   character is drawn in a single cell, matching theattyr's vt100 crate.
   When on (non-zero), characters on double-width lines are drawn 2 cells
   wide and double-height lines are drawn 2x tall, split across the
   top/bottom row pair. Call before/after loading; takes effect on next
   render (tick / seek / rebuild). */
void retro_set_dec_double(RetroContext* ctx, int enable);

/* Returns non-zero if true DEC double rendering is enabled. */
int retro_get_dec_double(const RetroContext* ctx);

/* DEC horizontal scan-line thickness (aesthetics knob, default 2px). Controls
   how many pixels tall the U+23BA-23BD / U+2500 bands are drawn. 1 = hairline,
   2 = normal (faithful to a real terminal font), 4 = thick, 8 = very thick.
   Purely visual -- does not change the grid. Values are clamped to 1..8. */
void retro_set_scan_line_scale(RetroContext* ctx, int scale);
int retro_get_scan_line_scale(const RetroContext* ctx);

/* DEC scan-line dash length as a percent of the cell width, centred. 100
   (default) = full cell width, so horizontally-adjacent scan-line chars connect
   into a solid line. A smaller value (e.g. 45) draws a shorter centred dash,
   leaving gaps between neighbours -- the DASHED look a Linux terminal's font
   gives these characters (measured ~44% duty cycle). Purely cosmetic. */
void retro_set_scan_line_dash(RetroContext* ctx, int pct);
int retro_get_scan_line_dash(const RetroContext* ctx);

/* Horizontal alignment of the DEC scan-line dash inside its cell.
   0 = centred (default), 1 = flush-left (Linux-terminal look). Cosmetic. */
void retro_set_scan_line_align(RetroContext* ctx, int mode);
int retro_get_scan_line_align(const RetroContext* ctx);

/* Per-character jitter of the DEC scan-line dash length/offset (0=off,
   1-100). Deterministic per grid position (stable across frames), mimics
   the ragged uneven dash lengths of a real terminal font. Cosmetic. */
void retro_set_scan_line_jitter(RetroContext* ctx, int pct);
int retro_get_scan_line_jitter(const RetroContext* ctx);

#ifdef __cplusplus
}
#endif

#endif /* RETRO_CORE_H */
