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
    int charset = 0;             /* G0 charset: 0=ASCII, 1=DEC special graphics */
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
    /* DEC line attributes (ESC # 3/4/6) are a property of the *row*, not the
       cursor: they persist for the line and are re-read per cell written on
       it. Indexed by cursor row; entries default to RETRO_LINE_NORMAL.
       theattyr/vt100 render these; xmas.large uses them for its big text. */
    std::vector<uint8_t> lineAttr;
    std::vector<uint8_t> pending; /* partial ESC/CSI sequence carried across feeds */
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

/* Feed one byte to the ANSI emulator. Writes visible cells into `grid`
   (resizing it as needed). Returns 1 if the grid changed. */
int retro_ansi_feed(RetroTerm* t, std::vector<RetroCell>& grid,
                    int* gridCols, int* gridRows,
                    const uint8_t* data, size_t len);

#endif /* RETRO_INTERNAL_H */
