/*
 * retro_internal.h - private shared declarations for RetroArtCore.
 */
#ifndef RETRO_INTERNAL_H
#define RETRO_INTERNAL_H

#include <stdint.h>
#include <stddef.h>
#include <vector>
#include <string>
#include <memory>

#include "retro_core.h"

/* One character cell. fg/bg are palette indices (0..15), or -1 to mean
   "use the document default". code is a glyph index: values < 0x100 are
   CP437 glyphs (0..255); values >= 0x100 are Unicode box/half-block
   characters rendered directly (e.g. U+23BA-23BD for DEC scan lines).
   attr is a bitmask of RETRO_ATTR_* (reverse video, underline, blink). */
#define RETRO_ATTR_REVERSE   0x01
#define RETRO_ATTR_UNDERLINE 0x02
#define RETRO_ATTR_BLINK     0x04
/* DEC line attributes (ESC # 3/4/6), stored per-cell from the row's line mode:
   0=normal, 3=double-height top half, 4=double-height bottom half,
   6=double-width. theattyr/vt100 render these; xmas.large uses them for its
   large readable text. */
#define RETRO_LINE_NORMAL 0
#define RETRO_LINE_DH_TOP 3
#define RETRO_LINE_DH_BOT 4
#define RETRO_LINE_DW     6
struct RetroCell {
    uint32_t code;
    uint16_t fg;
    uint16_t bg;
    uint8_t attr;
    uint8_t line;
};

struct RetroRGB { uint8_t r, g, b; };

/* ANSI terminal emulator state. */
struct RetroTerm {
    int cx = 0, cy = 0;          /* cursor */
    int saveCx = 0, saveCy = 0;  /* saved cursor (ESC[s / ESC[u) */
    uint8_t fg = 7, bg = 0;      /* current SGR palette indices */
    uint8_t defFg = 7, defBg = 0;
    int bold = 0;
    uint8_t attr = 0;            /* current RETRO_ATTR_* from SGR */
    int wrapCols = 80;           /* terminal width used for autowrap */
    uint8_t g0 = 0;              /* G0 charset: 0=ASCII, 1=DEC special graphics */
    uint8_t g1 = 0;              /* G1 charset: 0=ASCII, 1=DEC special graphics */
    uint8_t gl = 0;              /* active GL slot: 0=G0 (SI 0x0F), 1=G1 (SO 0x0E) */
    /* True DEC double rendering: when on, the cursor advances 2 cells per
       character on double-width / double-height rows (so scaled glyphs don't
       overlap). Mirrors RetroContext::decDouble; propagated on term reset. */
    int decDouble = 0;
    /* Scroll region (DECSTBM), 0-based inclusive row bounds. Defaults to the
       full screen; set by ESC[r. linefeed/RI scroll only within this band. */
    int scrollTop = 0, scrollBot = 0x7fffffff;
    int originMode = 0;          /* DECOM (?6): CUP coords relative to scrollTop */
    int fixed = 0;               /* 1 = fixed screen that scrolls (VT animation);
                                    0 = growable canvas (NFO/ANS static). */
    int utf8Mode = 0;            /* 1 = decode UTF-8 multi-byte codepoints (UTF-8 .ans / .cast) */
    /* DEC line attributes (ESC # 3/4/6) are a property of the *row*, not the
       cursor: they persist for the line and are re-read per cell written on
       it. Indexed by cursor row; entries default to RETRO_LINE_NORMAL.
       theattyr/vt100 render these; xmas.large uses them for its big text. */
    std::vector<uint8_t> lineAttr;
    std::vector<uint8_t> pending; /* partial ESC/CSI sequence carried across feeds */
};

/* A saved terminal state at a known stream offset, used for O(1) seek of
   fixed-screen (scroll-region) VT animations. Capturing RetroTerm (scroll
   region, origin mode, charset, line attrs) + the full grid + cursor lets a
   seek RESTORE the exact cumulative screen and only re-feed the remaining
   bytes, instead of replaying the whole stream from byte 0 (which is both
   slow for large files and, because a fresh reset + ESC[2J + scroll-region
   rebuild does not faithfully reproduce the accumulated screen, rendered
   fixed-screen streams blank). Replay-from-snapshot is byte-for-byte
   equivalent to replay-from-zero for the same target, so growable streams
   are unaffected. */
struct RetroVtSnapshot {
    size_t pos = 0;                    /* stream byte offset AFTER feeding up to here */
    int cx = 0, cy = 0;                /* cursor at this point */
    int cols = 0, rows = 0;
    RetroTerm term;                    /* full terminal state (incl. scroll region, charset, lineAttr, pending) */
    std::vector<RetroCell> grid;       /* cell grid at this point */
};

/* Format detection result. */
enum class RetroKind { Unknown, Nfo, Ans, XBin, Rip, Cast };

/* Parsed SAUCE metadata (optional, trailing record). */
struct RetroSauce {
    bool present = false;
    int columns = 0;
    int rows = 0;
    int dataType = 0;   /* 1=char, 6=xbin */
    int fileType = 0;   /* 1=static, 2=ansimation */
    bool iceColors = false;
    bool ninePixel = false;
};

/* Sniff a byte buffer for a format. */
RetroKind retro_sniff(const uint8_t* data, size_t len);

/* Find and strip a trailing SAUCE record. On return, `outLen` is the
   effective data length with SAUCE (+ trailing 0x1A) removed, and `sauce`
   is filled when a record was found. */
void retro_strip_sauce(const uint8_t* data, size_t len,
                       size_t* outLen, RetroSauce* sauce);

/* Render a whole .rip byte stream (data/len) into a 640x400 BGRA raster.
   On success returns 1, sets *outW/*outH to 640/400 and fills outPixels
   (width*height*4 bytes, BGRA, top-down). */
int retro_rip_render(const uint8_t* data, size_t len,
                     std::vector<uint8_t>& outPixels, int* outW, int* outH);

/* Incremental / seekable RIPscrip playback state (implemented in retro_rip.cpp). */
struct RipPlayback;
RipPlayback* retro_rip_create(const uint8_t* data, size_t len,
                              std::vector<uint8_t>& outPixels, int* outW, int* outH);
void   retro_rip_destroy(RipPlayback* p);
int    retro_rip_get_frame_count(const RipPlayback* p);
size_t retro_rip_get_stream_pos(const RipPlayback* p);
size_t retro_rip_get_stream_size(const RipPlayback* p);
int    retro_rip_advance_to_byte(RipPlayback* p, size_t targetByte,
                                 std::vector<uint8_t>& outPixels);
void   retro_rip_seek_byte(RipPlayback* p, size_t targetByte,
                           std::vector<uint8_t>& outPixels);
void   retro_rip_seek_frame(RipPlayback* p, int frame,
                            std::vector<uint8_t>& outPixels);

/* Map a Unicode codepoint to a CP437 byte (<0x100) or direct procedural
   Unicode glyph (>=0x100). Defined in retro_dur.cpp, shared with retro_ansi.cpp. */
uint32_t retro_unicode_to_cell_code(uint32_t cp);

/* Feed one byte to the ANSI emulator. Writes visible cells into `grid`
   (resizing it as needed). Returns 1 if the grid changed. */
int retro_ansi_feed(RetroTerm* t, std::vector<RetroCell>& grid,
                    int* gridCols, int* gridRows,
                    const uint8_t* data, size_t len);

#endif /* RETRO_INTERNAL_H */
