/*
 * retro_core.cpp - RetroArtCore unified engine.
 *
 * Owns the document model (grid / palette / font), the format parsers
 * and the unified BGRA rasterizer. Frontends (Total Commander .wlx,
 * Yazi CLI) link against this.
 */
#include "retro_core.h"
#include "retro_internal.h"
#include "retro_font.h"
#include "retro_dur.h"

#include <cstring>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>
#include <map>

/* ------------------------------------------------------------------
   Golden rendering defaults (compile-time overridable).
   These set the curated DEC scan-line / cell-geometry look. The build
   script retrocore\golden_defaults.bat passes them as /D macros (itself
   overridable via RETRO_* env vars); the #ifndef guards below are the
   fallback when compiling without the build script. See
   docs/VT100 扫描线平滑原理（pv 子弹轨迹）.md for the rationale.
   ------------------------------------------------------------------ */
#ifndef RETRO_GOLDEN_CELL_WIDTH
#  define RETRO_GOLDEN_CELL_WIDTH 8
#endif
#ifndef RETRO_GOLDEN_CELL_HEIGHT
#  define RETRO_GOLDEN_CELL_HEIGHT 16
#endif
#ifndef RETRO_GOLDEN_SCAN_THICKNESS
#  define RETRO_GOLDEN_SCAN_THICKNESS 2
#endif
#ifndef RETRO_GOLDEN_SCAN_DASH
#  define RETRO_GOLDEN_SCAN_DASH 45
#endif
#ifndef RETRO_GOLDEN_SCAN_ALIGN
#  define RETRO_GOLDEN_SCAN_ALIGN 1
#endif
#ifndef RETRO_GOLDEN_SCAN_JITTER
#  define RETRO_GOLDEN_SCAN_JITTER 50
#endif
#ifndef RETRO_GOLDEN_DEC_DOUBLE
#  define RETRO_GOLDEN_DEC_DOUBLE 0
#endif

#ifdef _WIN32
#  include <windows.h>
#endif

/* ------------------------------------------------------------------ */
/* Default VGA 16-color palette (RGB).                                 */
/* ------------------------------------------------------------------ */
static const RetroRGB k_vga[16] = {
    {0x00,0x00,0x00}, {0x00,0x00,0xAA}, {0x00,0xAA,0x00}, {0x00,0xAA,0xAA},
    {0xAA,0x00,0x00}, {0xAA,0x00,0xAA}, {0xAA,0x55,0x00}, {0xAA,0xAA,0xAA},
    {0x55,0x55,0x55}, {0x55,0x55,0xFF}, {0x55,0xFF,0x55}, {0x55,0xFF,0xFF},
    {0xFF,0x55,0x55}, {0xFF,0x55,0xFF}, {0xFF,0xFF,0x55}, {0xFF,0xFF,0xFF}
};

/* ------------------------------------------------------------------ */
/* Context                                                             */
/* ------------------------------------------------------------------ */
struct RetroContext {
    RetroKind kind = RetroKind::Unknown;
    RetroFormat format = RETRO_FMT_AUTO;
    std::string error;

    /* Document model */
    int cols = 0, rows = 0;
    int fixedCols = 0, fixedRows = 0;  /* locked canvas size (animations) */
    bool isFixedScreen = false;        /* VT scroll-region animation (80x24 viewport) */
    /* Per-row DEC line attribute (0=normal, 3=DH top, 4=DH bottom, 6=DW),
       parallel to grid rows. Set by ESC # 3/4/6 and consumed by rasterize. */
    std::vector<uint8_t> lineAttr;
    /* When true, DEC double-width / double-height line attributes are rendered
       as real scaled glyphs (2x wide, and 2x tall split across the top/bottom
       row pair). When false (default) they are ignored and each char is drawn
       in a single cell, matching theattyr's vt100 crate. */
    bool decDouble = (RETRO_GOLDEN_DEC_DOUBLE != 0);
    /* DEC horizontal scan-line (U+23BA-23BD / U+2500) band height in pixels.
       Each scan-line char marks one of 9 vertical positions in the cell; this
       controls how many px tall the drawn line is. 1 = hairline, 2 = normal
       (default, faithful to a real terminal font), 4 = thick, 8 = very thick.
       Purely a rendering/aesthetics knob -- it does not affect the grid. */
    int scanLineThickness = RETRO_GOLDEN_SCAN_THICKNESS;
    /* DEC horizontal scan-line dash length as a percentage of the cell width.
       GOLDEN DEFAULT 45: draws a short flush dash leaving gaps between
       neighbours -- the DASHED look a Linux terminal's font gives these chars
       (measured ~44% duty cycle: ~5px dash / ~6px gap per cell).
       Compile-time overridable (see top of file). */
    int scanLineDash = RETRO_GOLDEN_SCAN_DASH;
    /* Horizontal alignment of the drawn scan-line dash inside its cell.
       GOLDEN DEFAULT 1 = flush-left (the dash starts at the cell's left
       boundary, ragged right edge), which is how real terminal fonts (and the
       Linux reference) render these characters. */
    int scanLineAlign = RETRO_GOLDEN_SCAN_ALIGN;
    /* Per-character jitter of the scan-line dash. GOLDEN DEFAULT 50: adds a
       deterministic, position-seeded variation to each dash's length and
       horizontal offset, mimicking the ragged uneven dash lengths a real
       CRT/terminal font shows. STABLE across animation frames (no flicker).
       RESTRICTED: jitter is applied ONLY inside a "staircase" run (see
       rasterize) -- never on an isolated scan-line char and never on ordinary
       horizontal rules. */
    int scanLineJitter = RETRO_GOLDEN_SCAN_JITTER;
    /* Effective character-cell width/height OVERRIDES. 0 = auto: the cell
       follows the format's native fontW/fontH (set by each loader). The GOLDEN
       DEFAULT (8x16) lives in fontW/fontH below, so formats that don't set an
       explicit height (NFO/ANS/XB) inherit the faithful VT100 8x16 cell, while
       formats with their own native height (RIP = fontH 14) are respected.
       These fields are for explicit user overrides only -- initialising them
       to the golden value would clobber per-format heights (RIP regression). */
    int cellWidth = 0;
    int cellHeight = 0;
    int fontW = RETRO_GOLDEN_CELL_WIDTH, fontH = RETRO_GOLDEN_CELL_HEIGHT;
    bool iceColors = false;
    bool ninePixel = false;
    bool animated = false;
    std::vector<RetroCell> grid;
    RetroRGB palette[256];
    RetroRGB artFg = {135, 206, 235};   /* NFO art colour (iNFekt default) */
    const uint8_t* font = retro_font_cp437_8x16; /* embedded CP437 by default */
    size_t fontLen = 4096;

    /* Animation state */
    std::vector<uint8_t> stream;   /* raw byte stream (ANS anim / CAST payload) */
    size_t streamPos = 0;          /* bytes consumed so far */
    double streamByteFrac = 0.0;   /* fractional byte accumulator for tick */
    int baudRate = 14400;          /* virtual baud for ANSImation / RIP */
    RetroTerm term;                /* live ANSI terminal for animation */
    double streamT = 0.0, streamDur = 0.0;
    bool dirty = true;

    /* Snapshot-based seek for fixed-screen (scroll-region) VT animations.
       Built lazily on first seek; each entry restores the exact cumulative
       terminal + grid so a seek only re-feeds bytes after the snapshot
       instead of replaying the whole stream from byte 0. */
    std::vector<RetroVtSnapshot> vtSnapshots;
    bool vtSnapshotsBuilt = false;

    /* Durdraw frame animation (.dur) */
    std::vector<std::vector<RetroCell>> durFrames;
    double fps = 6.0;

    /* RIPscrip (RIPlib backend): set when parse_rip has produced the final
       BGRA raster directly (RIP is pixel-addressed, not cell-based).  When
       true, rasterize() returns immediately -- the cell-grid/font path used
       by every other format is never engaged for RIP.  See retro_rip.cpp. */
    RipPlayback* rip = nullptr;
    bool pixelsReady = false;
    int durFrame = 0;

    /* Rendered raster (BGRA). */
    std::vector<uint8_t> pixels;
};

/* ------------------------------------------------------------------ */
/* Helpers                                                             */
/* ------------------------------------------------------------------ */
static void set_error(RetroContext* c, const char* msg) {
    c->error = msg ? msg : "unknown error";
}

static int clamp_int(int v, int lo, int hi) {
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

static void init_palette(RetroContext* c) {
    memcpy(c->palette, k_vga, sizeof(k_vga));
    /* Xterm-256 extension (16-231 cube, 232-255 greyscale). */
    static const int cube[6] = {0, 95, 135, 175, 215, 255};
    for (int r = 0; r < 6; r++)
        for (int g = 0; g < 6; g++)
            for (int b = 0; b < 6; b++) {
                int idx = 16 + r * 36 + g * 6 + b;
                c->palette[idx].r = (uint8_t)cube[r];
                c->palette[idx].g = (uint8_t)cube[g];
                c->palette[idx].b = (uint8_t)cube[b];
            }
    for (int i = 0; i < 24; i++) {
        int v = 8 + i * 10;
        c->palette[232 + i].r = c->palette[232 + i].g = c->palette[232 + i].b = (uint8_t)v;
    }
}

/* ------------------------------------------------------------------ */
/* Sniff                                                               */
/* ------------------------------------------------------------------ */
RetroKind retro_sniff(const uint8_t* data, size_t len) {
    if (!data || len < 5) return RetroKind::Nfo;
    if (memcmp(data, "XBIN\x1a", 5) == 0) return RetroKind::XBin;
    /* RIPscrip: '!|' (or rare ^A| / ^B|) is at offset 0 in most files, but
       some lead with form-feed, BBS macros (@NOPAUSE@/@NOSTOP@), or a short
       ANSI header before the first RIP command line.  Scan up to 512 bytes
       for '!|', '^A|', or '^B|' within the first 8 bytes or at the start of a
       line, so those are detected as RIP without misclassifying ANSI prose. */
    {
        size_t limit = len < 512 ? len : 512;
        for (size_t i = 0; i + 1 < limit; i++) {
            uint8_t b = data[i];
            if ((b == '!' || b == 1 || b == 2) && data[i + 1] == '|') {
                if (i < 8 || data[i - 1] == '\n' || data[i - 1] == '\r' || data[i - 1] == '\f')
                    return RetroKind::Rip;
            }
        }
    }
    if (data[0] == '[' || (len >= 4 && data[0] == ' ' && data[1] == '{'))
        return RetroKind::Cast;
    return RetroKind::Ans; /* ANS / NFO both go through the ANSI state machine */
}

/* Does this raw byte stream use DECSTBM scroll regions (ESC[...r) or RI
   reverse-index (ESC M)? Such streams are fixed-size scrolling terminal
   animations (bambi.vt, xmas.large) even when the file extension is not
   .vt, so they must play as animations and render on a fixed viewport. */
static int stream_uses_scrolling(const uint8_t* d, size_t n) {
    size_t i = 0;
    while (i + 1 < n) {
        if (d[i] == 0x1B) {
            if (d[i + 1] == 'M') return 1;                 /* RI */
            if (d[i + 1] == '[') {
                size_t j = i + 2;
                while (j < n && !(d[j] >= 0x40 && d[j] <= 0x7e)) j++;
                if (j < n && d[j] == 'r') return 1;        /* DECSTBM */
                i = (j < n) ? j : n;
                continue;
            }
            i += 2;
            continue;
        }
        i++;
    }
    return 0;
}

/* ------------------------------------------------------------------ */
/* SAUCE stripping                                                     */
/* ------------------------------------------------------------------ */
void retro_strip_sauce(const uint8_t* data, size_t len,
                       size_t* outLen, RetroSauce* sauce) {
    *outLen = len;
    if (!sauce) return;
    if (!data || len == 0) return;

    size_t start = (size_t)-1;
    if (len >= 128 && memcmp(data + len - 128, "SAUCE00", 7) == 0) {
        start = len - 128;
    } else {
        size_t scanFrom = (len > 128 + 64) ? len - (128 + 64) : 0;
        if (len >= 7) {
            for (size_t i = len - 7; ; i--) {
                if (memcmp(data + i, "SAUCE00", 7) == 0) { start = i; break; }
                if (i == scanFrom) break;
            }
        }
    }
    if (start == (size_t)-1) return;

    const uint8_t* r = data + start;
    sauce->present = true;
    sauce->dataType = r[94];
    sauce->fileType = r[95];
    unsigned w = (unsigned)r[96] | ((unsigned)r[97] << 8);
    unsigned h = (unsigned)r[98] | ((unsigned)r[99] << 8);
    if (w > 0 && w <= 4096) sauce->columns = (int)w;
    if (h > 0 && h <= 32768) sauce->rows = (int)h;
    uint8_t fl = r[105];
    sauce->iceColors = (fl & 0x01) == 1;
    sauce->ninePixel = ((fl >> 1) & 0x02) == 2;

    size_t dl = start;
    while (dl > 0 && data[dl - 1] == 0x1A) dl--;
    *outLen = dl;
}

/* ------------------------------------------------------------------ */
/* 6-bit -> 8-bit (XBin palette)                                       */
/* ------------------------------------------------------------------ */
static uint8_t conv6to8(uint8_t v) {
    return (uint8_t)((v << 2) | ((v & 0x30) >> 4));
}

/* ------------------------------------------------------------------ */
/* XBin parser                                                         */
/* ------------------------------------------------------------------ */
static int parse_xbin(RetroContext* c, const uint8_t* data, size_t len) {
    if (len < 11 || memcmp(data, "XBIN\x1a", 5) != 0) {
        set_error(c, "XBin: bad header");
        return 0;
    }
    uint32_t width = (uint32_t)((data[6] << 8) + data[5]);
    uint32_t height = (uint32_t)((data[8] << 8) + data[7]);
    uint32_t fontH = data[9] ? data[9] : 16;
    uint32_t flags = data[10];
    if (width < 1 || width > 4096 || height < 1 || height > 32768 ||
        fontH < 1 || fontH > 32) {
        set_error(c, "XBin: out-of-range dimensions");
        return 0;
    }
    size_t off = 11;
    c->cols = (int)width;
    c->rows = (int)height;
    c->fontW = 8;
    c->fontH = (int)fontH;
    c->iceColors = (flags & 0x08) != 0;

    /* palette */
    init_palette(c);
    if (flags & 0x01) {
        if (off + 48 > len) { set_error(c, "XBin: truncated palette"); return 0; }
        for (int i = 0; i < 16; i++) {
            c->palette[i].r = conv6to8(data[off + i * 3]);
            c->palette[i].g = conv6to8(data[off + i * 3 + 1]);
            c->palette[i].b = conv6to8(data[off + i * 3 + 2]);
        }
        off += 48;
    }

    /* font */
    bool font512 = (flags & 0x10) != 0;
    if (font512) { set_error(c, "XBin: 512-char font unsupported"); return 0; }
    if (flags & 0x02) {
        size_t fontsz = fontH * 256;
        if (off + fontsz > len) { set_error(c, "XBin: truncated font"); return 0; }
        c->font = data + off;
        c->fontLen = fontsz;
        off += fontsz;
    } else {
        c->font = retro_font_cp437_8x16;
        c->fontLen = 4096;
        c->fontH = 16;
    }

    c->grid.assign((size_t)width * height, RetroCell{32, 7, 0});

    /* data (RLE or raw) */
    if (flags & 0x04) {
        /* RLE compressed */
        int column = 0, row = 0;
        while (off + 1 < len && (uint32_t)row != height) {
            uint32_t ctype = data[off] & 0xC0;
            uint32_t counter = (data[off] & 0x3F) + 1;
            int32_t character = -1, attribute = -1;
            off++;
            while (counter--) {
                if (ctype == 0) {
                    if (off + 1 >= len) return 0;
                    character = data[off]; attribute = data[off + 1]; off += 2;
                } else if (ctype == 0x40) {
                    if (character == -1) { character = data[off]; off++; }
                    if (off >= len) return 0;
                    attribute = data[off]; off++;
                } else if (ctype == 0x80) {
                    if (attribute == -1) { attribute = data[off]; off++; }
                    if (off >= len) return 0;
                    character = data[off]; off++;
                } else {
                    if (character == -1) { character = data[off]; off++; }
                    if (attribute == -1) { attribute = data[off]; off++; }
                }
                int bg = (attribute & 0xF0) >> 4;
                int fg = attribute & 0x0F;
                if (row < (int)height && column < (int)width)
                    c->grid[(size_t)row * width + column] = RetroCell{(uint8_t)character, (uint8_t)fg, (uint8_t)bg};
                column++;
                if (column == (int)width) { column = 0; row++; }
            }
        }
    } else {
        size_t need = (size_t)width * height * 2;
        if (off + need > len) { set_error(c, "XBin: truncated data"); return 0; }
        for (size_t i = 0; i < (size_t)width * height; i++) {
            uint8_t ch = data[off + i * 2];
            uint8_t attr = data[off + i * 2 + 1];
            c->grid[i] = RetroCell{ch, (uint8_t)(attr & 0x0F), (uint8_t)((attr & 0xF0) >> 4)};
        }
    }
    c->kind = RetroKind::XBin;
    c->animated = false;
    return 1;
}

/* ------------------------------------------------------------------ */
/* RIPscrip parser -> RIPlib rendering backend (see retro_rip.cpp)     */
/* ------------------------------------------------------------------ */
/* The old hand-rolled RIP renderer only implemented 3 opcodes and
   downsampled the 640x350 vector space to an 80x25 cell grid, mangling
   real .rip art (polygons, filled polygons, circles, ovals, stroked
   text, fill patterns).  We now delegate to RIPlib, a complete
   spec-accurate RIPscrip engine, which renders into ctx->pixels as BGRA
   and sets pixelsReady so rasterize() skips the cell-grid path. */
static int parse_rip(RetroContext* c, const uint8_t* data, size_t len) {
    /* Delegate to the RIPlib backend (retro_rip.cpp): renders the full
       640x400 BGRA raster immediately at load time, and retains the tokenized
       RipPlayback stream so the viewer can replay at 115.2 kbps or seek. */
    retro_rip_destroy(c->rip);
    c->rip = nullptr;
    int w = 0, h = 0;
    c->rip = retro_rip_create(data, len, c->pixels, &w, &h);
    if (!c->rip) return 0;
    c->cols = w; c->rows = h;
    c->fontW = 1; c->fontH = 1;       /* pixel-addressed, not cell-based */
    c->cellWidth = 0; c->cellHeight = 0;
    c->baudRate = 115200;
    c->streamPos = retro_rip_get_stream_size(c->rip);
    c->streamByteFrac = 0.0;
    c->animated = true;
    c->kind = RetroKind::Rip;
    c->format = RETRO_FMT_RIP;
    c->pixelsReady = true;
    return 1;
}

/* ------------------------------------------------------------------ */
/* CAST (asciicast v2) parser                                          */
/* ------------------------------------------------------------------ */
static int parse_cast(RetroContext* c, const uint8_t* data, size_t len) {
    /* Minimal asciicast: read the JSON header line for cols/rows, then
       accumulate the "o" payloads into the stream with their timestamps. */
    (void)len;
    /* Treat the whole file as one payload stream; the header is skipped by
       finding the first newline and the stream feeds the ANSI emulator. */
    size_t nl = 0;
    while (nl < len && data[nl] != '\n') nl++;
    size_t body = nl + 1;
    c->stream.assign(data + body, data + len);
    c->streamPos = 0;
    c->cols = 80;
    c->rows = 25;
    c->fontW = 8; c->fontH = 16;
    c->grid.clear();
    c->term = RetroTerm();
    c->term.decDouble = c->decDouble ? 1 : 0;
    c->animated = true;
    c->streamDur = 0.0;
    c->kind = RetroKind::Cast;
    return 1;
}

/* ------------------------------------------------------------------ */
/* ANS / NFO parse (static full feed)                                  */
/* ------------------------------------------------------------------ */
static int parse_ans_static(RetroContext* c, const uint8_t* data, size_t len,
                            const RetroSauce* sauce, bool isNfo) {
    c->cols = sauce && sauce->columns > 0 ? sauce->columns : (isNfo ? 80 : 80);
    c->rows = sauce && sauce->rows > 0 ? sauce->rows : 0;
    c->fontW = 8; c->fontH = 16;
    c->iceColors = sauce ? sauce->iceColors : false;
    c->ninePixel = sauce ? sauce->ninePixel : false;
    init_palette(c);

    std::vector<RetroCell> grid;
    int gc = 0, gr = 0;
    RetroTerm term;
    if (isNfo) {
        /* iNFekt renders NFO as light-blue art on a white background. */
        term.defFg = 0;    /* black text */
        term.defBg = 15;   /* white */
    } else {
        term.defFg = 15;
        term.defBg = 0;
    }
    term.fg = term.defFg; term.bg = term.defBg;
    retro_ansi_feed(&term, grid, &gc, &gr, data, len);

    /* NFO: box-drawing / block characters are "art" (iNFekt's light-blue
       art colour), everything else is black text, and the canvas background
       is white. grid_grow default-fills never-written cells with bg=0, so
       force every cell's background to the white defBg here. */
    if (isNfo) {
        for (auto& cell : grid) {
            cell.bg = term.defBg;
            cell.fg = 0;   /* iNFekt renders NFO as pure black-on-white */
        }
    }

    /* Wrap each logical row at the canvas width (iNFekt behavior). */
    int wrapW = c->cols > 0 ? c->cols : (gc > 0 ? gc : 80);
    int logicalRows = gr > 0 ? gr : 1;
    std::vector<int> rowEnd(logicalRows, 0);
    for (int r = 0; r < logicalRows; r++) {
        int last = -1;
        for (int col = 0; col < gc; col++) {
            const RetroCell& cell = grid[(size_t)r * gc + col];
            if (!(cell.code == ' ' && cell.bg == term.defBg)) last = col;
        }
        rowEnd[r] = last + 1;
    }
    /* iNFekt trims trailing blank lines, so the canvas does not include a
       run of empty rows at the bottom. */
    int lastContent = logicalRows - 1;
    while (lastContent > 0 && rowEnd[lastContent] == 0) lastContent--;
    if (rowEnd[lastContent] == 0) lastContent = 0;
    int outRows = 0;
    for (int r = 0; r <= lastContent; r++) {
        int end = rowEnd[r];
        int n = end / wrapW + ((end % wrapW) ? 1 : 0);
        if (n < 1) n = 1;
        outRows += n;
    }
    if (outRows < 1) outRows = 1;
    c->cols = wrapW;
    c->rows = outRows;
    c->grid.assign((size_t)c->cols * c->rows, RetroCell{32, term.defFg, term.defBg});
    int outR = 0;
    for (int r = 0; r <= lastContent && outR < c->rows; r++) {
        int end = rowEnd[r];
        if (end > gc) end = gc;
        int pos = 0;
        do {
            for (int col = 0; col < c->cols; col++) {
                int src = pos + col;
                if (r < gr && src < end)
                    c->grid[(size_t)outR * c->cols + col] = grid[(size_t)r * gc + src];
            }
            outR++;
            pos += c->cols;
        } while (pos < end && outR < c->rows);
    }
    c->kind = isNfo ? RetroKind::Nfo : RetroKind::Ans;
    c->animated = false;
    return 1;
}

/* ------------------------------------------------------------------ */
/* ANSI animation setup                                                */
/* ------------------------------------------------------------------ */
static int parse_ans_anim(RetroContext* c, const uint8_t* data, size_t len,
                          const RetroSauce* sauce) {
    c->cols = sauce && sauce->columns > 0 ? sauce->columns : 80;
    c->rows = sauce && sauce->rows > 0 ? sauce->rows : 25;
    c->fontW = 8; c->fontH = 16;
    c->iceColors = sauce ? sauce->iceColors : false;
    c->ninePixel = sauce ? sauce->ninePixel : false;
    init_palette(c);
    c->stream.assign(data, data + len);
    c->streamPos = 0;
    c->term = RetroTerm();
    c->term.decDouble = c->decDouble ? 1 : 0;
    c->term.defFg = 15; c->term.defBg = 0;
    c->term.fg = c->term.defFg; c->term.bg = c->term.defBg;
    c->animated = true;
    c->kind = RetroKind::Ans;
    return 1;
}

/* Lock the animation canvas to its final (max) size so the viewport does not
   resize while the stream is being played back. A raw VT stream draws content
   incrementally (cursor moves + overwrites) and may grow the terminal past the
   initial 25x80; we dry-run the whole stream once to find the final size and
   keep it fixed from then on, and pre-size the grid so feeding never re-grows
   it (which is what made the canvas change during playback).

   Streams that use DECSTBM scroll regions / RI are instead a FIXED terminal
   viewport (default 80x24) that scrolls: the canvas is the screen, not the
   full extents the cursor ever touched. */
static void fix_anim_canvas(RetroContext* c) {
    if (c->stream.empty()) return;

    if (stream_uses_scrolling(c->stream.data(), c->stream.size())) {
        /* Standard VT100 viewport. theattyr renders these at the terminal's
           real size; 80x24 is the canonical VT art screen and matches the
           max row/col these files reference. */
        int fc = 80, fr = 24;
        c->fixedCols = fc; c->fixedRows = fr;
        c->cols = fc; c->rows = fr;
        c->term.fixed = 1;
        c->isFixedScreen = true;
        c->grid.assign((size_t)fc * fr, RetroCell{32, 15, 0, 0});
        return;
    }

    std::vector<RetroCell> g;
    int gc = 0, gr = 0;
    RetroTerm t;
    t.defFg = 15; t.defBg = 0;
    t.fg = 15; t.bg = 0;
    retro_ansi_feed(&t, g, &gc, &gr, c->stream.data(), c->stream.size());
    int fc = gc > 0 ? gc : 80;
    int fr = gr > 0 ? gr : 25;
    if (fc > 4096) fc = 4096;
    if (fr > 32768) fr = 32768;
    if (fc < 1) fc = 1;
    if (fr < 1) fr = 1;
    c->fixedCols = fc;
    c->fixedRows = fr;
    c->cols = fc;
    c->rows = fr;
    /* Pre-size the grid so feeding never triggers grid_grow (which would
       change cols/rows and hence the canvas size mid-playback). */
    c->grid.assign((size_t)fc * fr, RetroCell{32, 15, 0, 0});
}

/* ------------------------------------------------------------------ */
/* Rasterizer: grid -> BGRA                                            */
/* ------------------------------------------------------------------ */
static void rasterize(RetroContext* c) {
    /* RIPscrip (RIPlib backend) produces its final BGRA raster directly in
       retro_rip_render and sets pixelsReady.  It is pixel-addressed, not
       cell-based, so the cell-grid/font path below must not run.  Every
       other format leaves pixelsReady false and uses that path unchanged. */
    if (c->pixelsReady) return;
    if (c->cols <= 0 || c->rows <= 0) { c->pixels.clear(); return; }
    if (c->grid.size() < (size_t)c->cols * c->rows)
        c->grid.resize((size_t)c->cols * c->rows, RetroCell{32, 15, 0});
    /* Effective cell width: cellWidth override (>0) or fontW (8). The glyph
       (always 8 source dots wide) is stretched nearest-neighbour to fill this
       width, so widening the cell lengthens the drawn glyphs and the DEC
       scan-line dashes. cw=8 (default) reproduces the 8x16 1:2 VT100 cell
       exactly, pixel-for-pixel identical to the previous behaviour. */
    const int cw = (c->cellWidth > 0) ? c->cellWidth : c->fontW;
    /* Effective cell height: cellHeight override (>0) or fontH (16). The glyph
       (always fontH source rows) is resampled nearest-neighbour to fill this
       height, so a taller cell spreads the rows apart (bigger bullet-head line
       gap). ch=fontH (default) reproduces the 8x16 VT100 cell exactly. The
       font bitmap's row stride stays fontH regardless of ch. */
    const int ch = (c->cellHeight > 0) ? c->cellHeight : c->fontH;
    const int glyphH = c->fontH;   /* glyph source height = font stride */
    int w = c->cols * cw;
    int h = c->rows * ch;
    c->pixels.assign((size_t)w * h * 4, 0);

    for (int y = 0; y < h; y++) {
        uint8_t* row = &c->pixels[(size_t)y * w * 4];
        for (int x = 0; x < w; x++) {
            row[x * 4 + 0] = 0; row[x * 4 + 1] = 0;
            row[x * 4 + 2] = 0; row[x * 4 + 3] = 255;
        }
    }

    /* Per-cell colours with reverse video (SGR 7) applied. */
    auto cell_colors = [&](const RetroCell& cell, RetroRGB& fgc, RetroRGB& bgc) {
        fgc = (cell.fg >= 256) ? c->artFg : c->palette[cell.fg & 255];
        bgc = c->palette[cell.bg & 255];
        if (cell.attr & RETRO_ATTR_REVERSE) { RetroRGB t = fgc; fgc = bgc; bgc = t; }
    };

    /* Per-row DEC line attribute, read at render time (not write time) so a
       retroactively-applied ESC # 3/4/6 (written after the row's text) still
       takes effect. Only used when true DEC double rendering is enabled.
       NOTE: the attribute lives on the terminal (c->term.lineAttr), written
       by the ESC # handler during feed. */
    auto rowLine = [&](int ry) -> uint8_t {
        if (!c->decDouble || ry < 0 || ry >= (int)c->term.lineAttr.size()) return RETRO_LINE_NORMAL;
        return c->term.lineAttr[ry];
    };

    /* Pass 1: backgrounds. Kept separate from glyphs so a double-width /
       double-height glyph (which spans into the next column/row) is not
       erased by a neighbouring cell's background painted afterwards. On a
       double-width/height row each cell's background spans 2 columns. */
    for (int ry = 0; ry < c->rows; ry++) {
        uint8_t rl = rowLine(ry);
        int rx = (rl == RETRO_LINE_DH_TOP || rl == RETRO_LINE_DH_BOT || rl == RETRO_LINE_DW) ? 2 : 1;
        for (int cx = 0; cx < c->cols; cx++) {
            const RetroCell& cell = c->grid[(size_t)ry * c->cols + cx];
            RetroRGB fgc, bgc; cell_colors(cell, fgc, bgc);
            int px = cx * cw * rx, py = ry * ch;
            for (int yy = 0; yy < ch; yy++) {
                uint8_t* prow = &c->pixels[(size_t)(py + yy) * w * 4];
                for (int xx = 0; xx < cw * rx; xx++) {
                    int dx = px + xx;
                    if (dx < 0 || dx >= w) continue;
                    size_t idx = (size_t)dx * 4;
                    prow[idx + 0] = bgc.b; prow[idx + 1] = bgc.g;
                    prow[idx + 2] = bgc.r; prow[idx + 3] = 255;
                }
            }
        }
    }

    /* Pass 2: glyphs. By default rendered one character per grid cell, matching
       theattyr (tui_term draws each cell's char into one buffer cell). When
       true DEC double rendering is enabled, a double-width / double-height
       row's characters are drawn spread 2 cells apart (x = cx*2*fontW) and
       scaled 2x, so the row occupies twice the width; double-height rows split
       the glyph across the top/bottom row pair. */
    for (int ry = 0; ry < c->rows; ry++) {
        uint8_t rl = rowLine(ry);
        int rx = (rl == RETRO_LINE_DH_TOP || rl == RETRO_LINE_DH_BOT || rl == RETRO_LINE_DW) ? 2 : 1;
        for (int cx = 0; cx < c->cols; cx++) {
            const RetroCell& cell = c->grid[(size_t)ry * c->cols + cx];
            if (cell.code == ' ' || cell.code == 0) continue;
            RetroRGB fgc, bgc; cell_colors(cell, fgc, bgc);
            int px = cx * cw * rx, py = ry * ch;

            /* Codepoints >= 0x100 are direct Unicode (DEC scan lines
               U+23BA-23BD, U+2500 box); 0x00-0xFF index the CP437 font.
               NOTE: the DEC scan lines (0x23BA-0x23BD) are BELOW 0x2500, so
               the threshold must be 0x100, not 0x2500, or they fall into the
               font branch and index far past the 256-entry font (segfault). */
            if (cell.code >= 0x100) {
                /* DEC horizontal scan lines. Each char marks one of 9 vertical
                   positions (ninths) in the cell; scanLineThickness controls
                   how many px tall the drawn band is (1=hairline, 2=normal
                   default, 4=thick, 8=very thick). The band is centred on the
                   char's default 2px position (stored as cy2 = 2*centre so the
                   .5 offsets stay integer), so thickness 2 reproduces the
                   original positions exactly. Position is fixed by the char;
                   only the band height varies. */
                int ninth;
                switch (cell.code) {
                    case 0x23BA: ninth = 1; break;    /* scan line 1 */
                    case 0x23BB: ninth = 3; break;    /* scan line 3 */
                    case 0x2500: ninth = 5; break;    /* middle     */
                    case 0x23BC: ninth = 7; break;    /* scan line 7 */
                    case 0x23BD: ninth = 9; break;    /* scan line 9 */
                    default:     ninth = 5; break;
                }
                int T = c->scanLineThickness;
                if (T < 1) T = 1;
                if (T > ch) T = ch;
                /* Precise DEC VT100 ninth position: the VT100 character cell has
                   9 scan rows and line-drawing char n occupies the nth. So line
                   n is centred at (n-0.5)*ch/9 of the cell height. Computed from
                   ch (the effective cell height) so it stays correct for any cell
                   height and matches the glyph rows that share the same cell.
                   The band of thickness T is centred on that row. */
                int center = ((2 * ninth - 1) * ch + 9) / 18;   /* round-to-nearest (n-0.5)*ch/9 */
                int y0 = center - (T - 1) / 2;
                if (y0 < 0) y0 = 0;
                int y1 = y0 + T - 1;
                if (y1 > ch - 1) { y1 = ch - 1; y0 = y1 - T + 1; if (y0 < 0) y0 = 0; }
                /* Horizontal dash length. Two character classes, matching how a real
   terminal font renders them:
   * U+2500 (box-drawing light horizontal, the middle) is designed to CONNECT
     with its neighbours, so it is always drawn FULL cell width. This is the
     "2-3x longer" bar the user sees among the shorter scan-line dashes.
   * U+23BA-23BD (scan lines 1/3/7/9) are graphics texture chars: scanLineDash
     percent of the cell width. ~45 gives the dashed look a Linux terminal
     font gives them (measured ~44% duty cycle). Combining the full-width
     middle with shorter scan-line dashes at 9 different heights is what makes
     the VT100 diagonal/curve staircases look smooth.

   All three cosmetic effects below (dashed + flush-left + jitter) are
   GATED on the cell being part of a "staircase run": >= SL_STAIR_MIN
   consecutive scan-line chars in the same row spanning >= 2 distinct
   heights. This is exactly the bullet-head / curve shape. An ISOLATED scan-line
   char, a FLAT single-height run (the straight trail segments "-----"), or an
   ORDINARY horizontal rule never qualifies, so it is drawn SOLID, centred and
   un-jittered -- ordinary lines stay clean, only true staircases get the
   ragged CRT texture. */
                int cellW = cw * rx;
                /* Is this cell inside a multi-height staircase run?
                   All grid accesses are bounds-guarded (defensive: a mismatch
                   between c->cols/rows and grid.size() would otherwise read
                   out of range and could crash the host, e.g. TC preview). */
                bool staircase = false;
                {
                    const size_t gsz = c->grid.size();
                    const int ncols = c->cols > 0 ? c->cols : 1;
                    int runc = 1;
                    for (int cc = cx - 1; cc >= 0; --cc) {
                        size_t k = (size_t)ry * ncols + (size_t)cc;
                        if (k >= gsz) break;
                        if (c->grid[k].code >= 0x23BA && c->grid[k].code <= 0x23BD) runc++;
                        else break;
                    }
                    for (int cc = cx + 1; cc < c->cols; ++cc) {
                        size_t k = (size_t)ry * ncols + (size_t)cc;
                        if (k >= gsz) break;
                        if (c->grid[k].code >= 0x23BA && c->grid[k].code <= 0x23BD) runc++;
                        else break;
                    }
                    if (runc >= 3) {
                        /* count distinct heights among the SL chars in the run */
                        int mask = 0;
                        for (int cc = cx; cc < c->cols; ++cc) {
                            size_t k = (size_t)ry * ncols + (size_t)cc;
                            if (k >= gsz) break;
                            if (c->grid[k].code < 0x23BA || c->grid[k].code > 0x23BD) break;
                            switch (c->grid[k].code) {
                                case 0x23BA: mask |= 1; break;
                                case 0x23BB: mask |= 2; break;
                                case 0x23BC: mask |= 4; break;
                                case 0x23BD: mask |= 8; break;
                            }
                        }
                        for (int cc = cx - 1; cc >= 0; --cc) {
                            size_t k = (size_t)ry * ncols + (size_t)cc;
                            if (k >= gsz) break;
                            if (c->grid[k].code < 0x23BA || c->grid[k].code > 0x23BD) break;
                            switch (c->grid[k].code) {
                                case 0x23BA: mask |= 1; break;
                                case 0x23BB: mask |= 2; break;
                                case 0x23BC: mask |= 4; break;
                                case 0x23BD: mask |= 8; break;
                            }
                        }
                        int distinct = (mask & 1 ? 1 : 0) + (mask & 2 ? 1 : 0)
                                     + (mask & 4 ? 1 : 0) + (mask & 8 ? 1 : 0);
                        staircase = (distinct >= 2);
                    }
                }
                int dashPct;
                if (cell.code == 0x2500) {
                    dashPct = 100;            /* box-drawing middle: connect */
                } else {
                    dashPct = staircase ? c->scanLineDash : 100;  /* solid unless staircase */
                }
                if (dashPct < 5) dashPct = 5;
                if (dashPct > 100) dashPct = 100;
                int dashW = (cellW * dashPct) / 100;
                /* Horizontal alignment: flush-left only for staircase dashes
                   (ragged right edge, Linux look); everything else centred. */
                int x0;
                if (staircase && c->scanLineAlign == 1)
                    x0 = px;                      /* flush-left in the cell */
                else
                    x0 = px + (cellW - dashW) / 2;  /* centred */
                /* Per-character jitter, ONLY inside a staircase run and NEVER on
                   the connecting U+2500 bar. Varies this dash's length and
                   horizontal offset deterministically from its grid position
                   (stable across frames, differs char-to-char) for the ragged
                   uneven-dash CRT texture. */
                if (staircase && cell.code != 0x2500 && c->scanLineJitter > 0 && cellW > 2) {
                    int j = c->scanLineJitter;
                    if (j < 1) j = 1;
                    if (j > 100) j = 100;
                    /* cheap deterministic hash of (row, col) */
                    unsigned h = (unsigned)(py * 73856093) ^ (unsigned)(px * 19349663);
                    h ^= h >> 13; h *= 0x5bd1e995u; h ^= h >> 15;
                    int range = (cellW * 30 * j) / 100 / 100;  /* max px deviation */
                    if (range < 1) range = 1;
                    int off = (int)(h % (unsigned)(2 * range + 1)) - range;  /* -range..+range */
                    int dwj = (int)(((h >> 8) % (unsigned)(2 * range + 1)) - range); /* len var */
                    x0 += off;
                    dashW += dwj;
                    if (dashW < 1) dashW = 1;
                    if (dashW > cellW) dashW = cellW;
                    if (x0 < px - range) x0 = px - range;   /* keep roughly in cell */
                }
                for (int yy = y0; yy <= y1; yy++) {
                    uint8_t* prow = &c->pixels[(size_t)(py + yy) * w * 4];
                    for (int xx = 0; xx < dashW; xx++) {
                        int dx = x0 + xx;
                        if (dx < 0 || dx >= w) continue;
                        size_t idx = (size_t)dx * 4;
                        prow[idx + 0] = fgc.b; prow[idx + 1] = fgc.g;
                        prow[idx + 2] = fgc.r; prow[idx + 3] = 255;
                    }
                }
                continue;
            }

            /* CP437 glyph from the embedded bitmap font. By default one cell,
               unscaled. When true DEC double rendering is enabled, cells on
               double-width / double-height rows are scaled: 2x wide, and for
               double-height the glyph is split across the top/bottom row pair
               (top half in the DH_TOP cell, bottom half in the DH_BOT cell),
               each 2x tall. The cursor advanced 2 columns per char, so a wide
               glyph occupies 2*fontW px and the continuation column (code 0)
               is skipped below. */
            /* Horizontal scale = rx (2 on a double-width/height row). Vertical
               split only for double-height: DH_TOP draws the glyph's top half
               scaled 2x tall into this row, DH_BOT the bottom half. */
            /* Horizontal scale: stretch the 8 source dots to fill the cell
               width (cw * rx px). Nearest-neighbour: dest pixel dx samples
               source dot dx*8/destW. For cw=8, rx=1 destW=8 so srcx=dx
               (identical to the old unscaled path); rx=2 destW=16 gives
               srcx=dx/2 (each dot doubled), matching the old sx=2 path. For
               a widened cell (cellWidth>8) the glyph is genuinely stretched
               wider. */
            int ySrc0 = 0, ySrc1 = glyphH;
            int destW = cw * rx;
            bool isDH = false;
            if (rx == 2) {
                if (rl == RETRO_LINE_DH_TOP) { ySrc0 = 0; ySrc1 = glyphH / 2; isDH = true; }
                else if (rl == RETRO_LINE_DH_BOT) { ySrc0 = glyphH / 2; ySrc1 = glyphH; isDH = true; }
            }
            /* Vertical placement -- two models, chosen per row kind:
               * Double-height (DH) rows: the glyph's half is STRETCHED to fill
                 the whole cell (destH = ch), the DEC double-height effect.
               * Normal / double-width rows: the glyph renders at its NATURAL
                 fontH height (destH = glyphH), vertically CENTRED in the
                 cellHeight-tall cell. Any extra height becomes blank LEADING
                 above and below the glyph (vOff), i.e. real line spacing --
                 exactly how a terminal's taller line pitch separates rows
                 (e.g. drawing the bullet-head's two trail lines apart) without
                 distorting the glyphs. This is the fix for the old behaviour,
                 which STRETCHED the glyph to fill the taller cell so increasing
                 cellHeight just scaled everything uniformly and the inter-row
                 gap never changed. With cellHeight=fontH (default) vOff=0 and
                 destH=glyphH -> pixel-for-pixel identical to the old path.
               Dest row dy samples source row ySrc0 + dy*srcRows/destH,
               nearest-neighbour. */
            int srcRows = ySrc1 - ySrc0;
            int destH = isDH ? ch : glyphH;
            int vOff = isDH ? 0 : (ch - glyphH) / 2;
            for (int dy = 0; dy < destH; dy++) {
                int srcy = ySrc0 + (dy * srcRows) / destH;
                if (srcy >= ySrc1) srcy = ySrc1 - 1;
                uint8_t bits = c->font[srcy + cell.code * glyphH];
                if (!bits) continue;
                int y = py + vOff + dy;
                if (y < 0 || y >= h) continue;
                uint8_t* prow = &c->pixels[(size_t)y * w * 4];
                for (int dx = 0; dx < destW; dx++) {
                    int srcx = dx * 8 / destW;   /* 0..7 nearest source dot */
                    if (!(bits & (0x80 >> srcx))) continue;
                    int gx = px + dx;
                    if (gx < 0 || gx >= w) continue;
                    size_t idx = (size_t)gx * 4;
                    prow[idx + 0] = fgc.b; prow[idx + 1] = fgc.g;
                    prow[idx + 2] = fgc.r; prow[idx + 3] = 255;
                }
            }

            /* Underline (SGR 4): a line across the bottom of the cell. */
            if (cell.attr & RETRO_ATTR_UNDERLINE) {
                uint8_t* prow = &c->pixels[(size_t)(py + ch - 1) * w * 4];
                for (int xx = 0; xx < cw * rx; xx++) {
                    int dx = px + xx;
                    if (dx < 0 || dx >= w) continue;
                    size_t idx = (size_t)dx * 4;
                    prow[idx + 0] = fgc.b; prow[idx + 1] = fgc.g;
                    prow[idx + 2] = fgc.r; prow[idx + 3] = 255;
                }
            }
        }
    }
}

/* ------------------------------------------------------------------ */
/* Lifecycle                                                           */
/* ------------------------------------------------------------------ */
RetroContext* retro_create(void) {
    RetroContext* c = new RetroContext();
    init_palette(c);
    return c;
}

void retro_destroy(RetroContext* c) {
    if (c) retro_rip_destroy(c->rip);
    delete c;
}

int retro_load_memory(RetroContext* c, const uint8_t* data, size_t len,
                      RetroFormat hint) {
    if (!c || !data) return 0;
    c->error.clear();
    c->grid.clear();
    c->stream.clear();
    c->streamPos = 0;
    c->streamByteFrac = 0.0;
    retro_rip_destroy(c->rip);
    c->rip = nullptr;
    c->pixelsReady = false;
    c->format = RETRO_FMT_AUTO;
    c->animated = false;
    c->pixels.clear();
    c->dirty = true;

    RetroKind kind = RetroKind::Ans;
    switch (hint) {
        case RETRO_FMT_NFO: kind = RetroKind::Nfo; break;
        case RETRO_FMT_ANS: kind = RetroKind::Ans; break;
        case RETRO_FMT_XBIN: kind = RetroKind::XBin; break;
        case RETRO_FMT_RIP: kind = RetroKind::Rip; break;
        case RETRO_FMT_CAST: kind = RetroKind::Cast; break;
        case RETRO_FMT_VT: kind = RetroKind::Ans; break; /* VT => animated ANSI */
        case RETRO_FMT_DUR: kind = RetroKind::Ans; break; /* dur => frame anim */
        default: kind = retro_sniff(data, len);
    }

    /* Durdraw .dur: gzip-compressed JSON with explicit frames. */
    if (hint == RETRO_FMT_DUR ||
        (hint == RETRO_FMT_AUTO && len >= 2 && data[0] == 0x1F && data[1] == 0x8B)) {
        DurMovieData d;
        if (parse_dur(data, len, d)) {
            c->cols = d.cols;
            c->rows = d.rows;
            c->fontW = 8; c->fontH = 16;
            c->fps = d.fps;
            c->durFrames.clear();
            for (auto& f : d.frames) c->durFrames.push_back(std::move(f.cells));
            c->animated = !c->durFrames.empty() && c->durFrames.size() > 1;
            c->kind = RetroKind::Ans;
            c->format = RETRO_FMT_DUR;
            init_palette(c);
            if (!c->durFrames.empty()) {
                c->grid = c->durFrames[0];
                c->durFrame = 0;
            }
            rasterize(c);
            return 1;
        }
        return 0;
    }

    int ok;
    if (kind == RetroKind::XBin) {
        ok = parse_xbin(c, data, len);
        if (ok) c->format = RETRO_FMT_XBIN;
    } else if (kind == RetroKind::Rip) {
        ok = parse_rip(c, data, len);
    } else if (kind == RetroKind::Cast) {
        ok = parse_cast(c, data, len);
        if (ok) c->format = RETRO_FMT_CAST;
    } else {
        /* ANS / NFO: strip SAUCE, then decide static vs animation. */
        size_t dataLen = len;
        RetroSauce sauce;
        retro_strip_sauce(data, len, &dataLen, &sauce);

        bool isAnim = sauce.present && sauce.dataType == 1 && sauce.fileType == 2;
        if (kind == RetroKind::Nfo) isAnim = false;
        /* VT streams are timeline recordings: always play as animation. */
        if (hint == RETRO_FMT_VT) isAnim = true;
        /* Scroll-region / RI streams are fixed-screen terminal animations
           even without a .vt extension (e.g. xmas.large). */
        if (!isAnim && stream_uses_scrolling(data, dataLen)) isAnim = true;

        if (isAnim) { ok = parse_ans_anim(c, data, dataLen, &sauce); if (ok) fix_anim_canvas(c); }
        else ok = parse_ans_static(c, data, dataLen, &sauce, kind == RetroKind::Nfo);
        if (ok) {
            if (kind == RetroKind::Nfo) c->format = RETRO_FMT_NFO;
            else if (hint == RETRO_FMT_VT) c->format = RETRO_FMT_VT;
            else c->format = RETRO_FMT_ANS;
        }
    }
    if (!ok) return 0;

    rasterize(c);
    return 1;
}

static int retro_load_stream(RetroContext* c, FILE* f, RetroFormat hint) {
    if (fseek(f, 0, SEEK_END) != 0) { fclose(f); set_error(c, "cannot seek"); return 0; }
    long sz = ftell(f);
    if (sz < 0) { fclose(f); set_error(c, "cannot get size"); return 0; }
    rewind(f);
    size_t fsize = (size_t)sz;
    if (fsize > 64ull * 1024 * 1024) fsize = 64ull * 1024 * 1024;
    std::vector<uint8_t> buf(fsize);
    size_t got = fread(buf.data(), 1, fsize, f);
    fclose(f);
    buf.resize(got);
    return retro_load_memory(c, buf.data(), buf.size(), hint);
}

int retro_load_file(RetroContext* c, const wchar_t* path, RetroFormat hint) {
    if (!c || !path) return 0;
#ifdef _WIN32
    HANDLE h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL,
                           OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) { set_error(c, "cannot open file"); return 0; }
    LARGE_INTEGER li;
    if (!GetFileSizeEx(h, &li)) { CloseHandle(h); set_error(c, "cannot get size"); return 0; }
    size_t fsize = (size_t)li.QuadPart;
    if (fsize > 64ull * 1024 * 1024) fsize = 64ull * 1024 * 1024;
    std::vector<uint8_t> buf(fsize);
    if (fsize > 0) {
        DWORD read = 0;
        if (!ReadFile(h, buf.data(), (DWORD)fsize, &read, NULL)) {
            CloseHandle(h); set_error(c, "read failed"); return 0;
        }
        buf.resize(read);
    }
    CloseHandle(h);
    /* Infer .vt / .nfo from the wide path (case-insensitive). */
    if (hint == RETRO_FMT_AUTO) {
        size_t plen = wcslen(path);
        if (plen >= 3 && (path[plen - 3] == L'.') &&
            (path[plen - 2] == L'v' || path[plen - 2] == L'V') &&
            (path[plen - 1] == L't' || path[plen - 1] == L'T'))
            hint = RETRO_FMT_VT;
        else if (plen >= 4 && (path[plen - 4] == L'.') &&
                 (path[plen - 3] == L'n' || path[plen - 3] == L'N') &&
                 (path[plen - 2] == L'f' || path[plen - 2] == L'F') &&
                 (path[plen - 1] == L'o' || path[plen - 1] == L'O'))
            hint = RETRO_FMT_NFO;
        else if (plen >= 4 && (path[plen - 4] == L'.') &&
                 (path[plen - 3] == L'd' || path[plen - 3] == L'D') &&
                 (path[plen - 2] == L'u' || path[plen - 2] == L'U') &&
                 (path[plen - 1] == L'r' || path[plen - 1] == L'R'))
            hint = RETRO_FMT_DUR;
    }
    return retro_load_memory(c, buf.data(), buf.size(), hint);
#else
    /* POSIX: wchar_t is UTF-32. Convert to UTF-8 then fopen. */
    std::string u8;
    for (const wchar_t* p = path; *p; p++) {
        uint32_t cp = (uint32_t)*p;
        if (cp < 0x80) u8.push_back((char)cp);
        else if (cp < 0x800) {
            u8.push_back((char)(0xC0 | (cp >> 6)));
            u8.push_back((char)(0x80 | (cp & 0x3F)));
        } else if (cp < 0x10000) {
            u8.push_back((char)(0xE0 | (cp >> 12)));
            u8.push_back((char)(0x80 | ((cp >> 6) & 0x3F)));
            u8.push_back((char)(0x80 | (cp & 0x3F)));
        } else {
            u8.push_back((char)(0xF0 | (cp >> 18)));
            u8.push_back((char)(0x80 | ((cp >> 12) & 0x3F)));
            u8.push_back((char)(0x80 | ((cp >> 6) & 0x3F)));
            u8.push_back((char)(0x80 | (cp & 0x3F)));
        }
    }
    FILE* f = fopen(u8.c_str(), "rb");
    if (!f) { set_error(c, "cannot open file"); return 0; }
    return retro_load_stream(c, f, hint);
#endif
}

/* If the caller did not pick a format, infer one from the file extension so
   that .vt streams are treated as timeline animations (they have no SAUCE
   marker, so sniffing alone would mark them static). */
static RetroFormat hint_from_path(const char* path, RetroFormat hint) {
    if (hint != RETRO_FMT_AUTO) return hint;
    const char* dot = strrchr(path, '.');
    if (!dot) return hint;
    /* Case-insensitive compare, portable (no strcasecmp on MSVC). */
    char a1 = (char)tolower((unsigned char)dot[1]);
    char a2 = (char)tolower((unsigned char)dot[2]);
    char a3 = (char)tolower((unsigned char)dot[3]);
    if (a1 == 'v' && a2 == 't' && dot[3] == '\0')
        return RETRO_FMT_VT;
    if (a1 == 'n' && a2 == 'f' && a3 == 'o' && dot[4] == '\0')
        return RETRO_FMT_NFO;
    if (a1 == 'd' && a2 == 'u' && a3 == 'r' && dot[4] == '\0')
        return RETRO_FMT_DUR;
    return hint;
}

int retro_load_file_utf8(RetroContext* c, const char* path, RetroFormat hint) {
    if (!c || !path) return 0;
    hint = hint_from_path(path, hint);
#ifdef _WIN32
    int wlen = MultiByteToWideChar(CP_UTF8, 0, path, -1, NULL, 0);
    if (wlen <= 0) { set_error(c, "invalid path"); return 0; }
    std::vector<wchar_t> wbuf(wlen);
    MultiByteToWideChar(CP_UTF8, 0, path, -1, wbuf.data(), wlen);
    return retro_load_file(c, wbuf.data(), hint);
#else
    FILE* f = fopen(path, "rb");
    if (!f) { set_error(c, "cannot open file"); return 0; }
    return retro_load_stream(c, f, hint);
#endif
}

const char* retro_last_error(const RetroContext* c) {
    return c ? c->error.c_str() : "null context";
}

/* ------------------------------------------------------------------ */
/* Getters                                                             */
/* ------------------------------------------------------------------ */
int retro_get_cols(const RetroContext* c) { return c ? c->cols : 0; }
int retro_get_rows(const RetroContext* c) { return c ? c->rows : 0; }
RetroFormat retro_get_format(const RetroContext* c) { return c ? c->format : RETRO_FMT_AUTO; }
void retro_set_baud_rate(RetroContext* c, int bps) {
    if (!c) return;
    c->baudRate = clamp_int(bps, 300, 921600);
}
int retro_get_baud_rate(const RetroContext* c) { return c ? c->baudRate : 0; }
int retro_is_animated(const RetroContext* c) { return c && c->animated; }
int retro_is_ice_colors(const RetroContext* c) { return c && c->iceColors; }
int retro_get_font_width(const RetroContext* c) { return c ? c->fontW : 8; }

void retro_set_cell_width(RetroContext* c, int w) {
    if (!c) return;
    /* 0 = auto (use fontW); otherwise clamp to a sane cell width in px.
       Widening stretches glyphs + scan-line dashes to fill the cell. */
    if (w < 0) w = 0;
    if (w > 64) w = 64;
    c->cellWidth = w;
    /* Unlike scanLineThickness (which only changes the band height inside a
       fixed-size buffer), cellWidth changes the framebuffer WIDTH (cols*cw).
       Re-rasterize immediately so c->pixels always matches the width that
       retro_get_width() reports. Otherwise a caller that sets the width after
       load and then reads pixels (static-image path, which never re-ticks)
       would read a cols*newwidth buffer through a cols*oldwidth stride and run
       off the end. */
    rasterize(c);
}

int retro_get_cell_width(const RetroContext* c) {
    if (!c) return 8;
    return (c->cellWidth > 0) ? c->cellWidth : c->fontW;
}
void retro_set_cell_height(RetroContext* c, int h) {
    if (!c) return;
    /* 0 = auto (use fontH); otherwise clamp to a sane cell height in px.
       Raising stretches glyphs vertically to fill a taller cell (spreads rows
       apart). Like cellWidth, this changes the framebuffer HEIGHT (rows*ch),
       so re-rasterize immediately to keep pixels in sync with the height
       retro_get_height() reports (static-image path never re-ticks). */
    if (h < 0) h = 0;
    if (h > 128) h = 128;
    c->cellHeight = h;
    rasterize(c);
}
int retro_get_cell_height(const RetroContext* c) {
    if (!c) return 16;
    return (c->cellHeight > 0) ? c->cellHeight : c->fontH;
}
int retro_get_font_height(const RetroContext* c) { return c ? c->fontH : 16; }
int retro_get_width(const RetroContext* c) {
    if (!c) return 0;
    int cw = (c->cellWidth > 0) ? c->cellWidth : c->fontW;
    return c->cols * cw;
}
int retro_get_height(const RetroContext* c) {
    if (!c) return 0;
    int ch = (c->cellHeight > 0) ? c->cellHeight : c->fontH;
    return c->rows * ch;
}
const uint8_t* retro_get_pixels(const RetroContext* c) {
    return (c && !c->pixels.empty()) ? c->pixels.data() : NULL;
}

/* ------------------------------------------------------------------ */
/* Animation                                                           */
/* ------------------------------------------------------------------ */
int retro_tick(RetroContext* c, double delta_seconds) {
    if (!c || !c->animated) return 0;

    /* RIPscrip: incremental playback at virtual serial baud rate (8N1 = bps/10 B/s). */
    if (c->rip) {
        size_t total = retro_rip_get_stream_size(c->rip);
        size_t cur = retro_rip_get_stream_pos(c->rip);
        if (total == 0 || cur >= total) return 2;
        double bytesPerSec = (double)c->baudRate / 10.0;
        c->streamByteFrac += bytesPerSec * delta_seconds;
        size_t chunk = (size_t)c->streamByteFrac;
        if (chunk == 0) return 0;
        c->streamByteFrac -= (double)chunk;
        size_t target = cur + chunk;
        if (target > total) target = total;
        int changed = retro_rip_advance_to_byte(c->rip, target, c->pixels);
        c->streamPos = retro_rip_get_stream_pos(c->rip);
        if (changed) c->dirty = true;
        if (c->streamPos >= total) return 2;
        return changed ? 1 : 0;
    }

    /* Durdraw: frame-based refresh at the movie's framerate. */
    if (!c->durFrames.empty()) {
        c->streamT += delta_seconds;
        int n = (int)c->durFrames.size();
        int f = (int)(c->streamT * c->fps);
        if (f >= n) {
            f = n - 1;
            if (f < 0) f = 0;
            if (f != c->durFrame) {
                c->grid = c->durFrames[f];
                c->durFrame = f;
                rasterize(c);
                c->dirty = true;
            }
            c->streamPos = (size_t)f;
            return 2; /* reached the end */
        }
        if (f != c->durFrame) {
            c->grid = c->durFrames[f];
            c->durFrame = f;
            c->streamPos = (size_t)f;
            rasterize(c);
            c->dirty = true;
            return 1;
        }
        return 0;
    }
    if (c->stream.empty()) return 0;

    /* Feed a chunk of the stream at the virtual baud rate. */
    double bytesPerSec = (double)c->baudRate / 10.0;
    double bytesNow = bytesPerSec * delta_seconds;
    size_t chunk = (size_t)bytesNow;
    if (chunk < 1) chunk = 1;

    size_t start = c->streamPos;
    size_t end = start + chunk;
    if (end > c->stream.size()) end = c->stream.size();

    if (start < end) {
        retro_ansi_feed(&c->term, c->grid, &c->cols, &c->rows,
                        c->stream.data() + start, end - start);
        c->streamPos = end;
        rasterize(c);
        c->dirty = true;
    }
    /* 2 = reached the end of the stream (playback finished). */
    if (c->streamPos >= c->stream.size()) return 2;
    return c->dirty ? 1 : 0;
}

/* Build seek snapshots for a fixed-screen (scroll-region) VT animation.
   We replay the whole stream once on a scratch context-sized grid, pausing
   every SNAPSHOT_INTERVAL bytes to record the exact terminal state + grid.
   A later seek to byte T restores the nearest snapshot at <= T and only
   re-feeds (T - snap.pos) bytes, which is deterministic and byte-for-byte
   equivalent to replaying from 0, but O(interval) instead of O(T). */
static void build_vt_snapshots(RetroContext* c) {
    if (!c || c->vtSnapshotsBuilt) return;
    c->vtSnapshotsBuilt = true;            /* set first so concurrent seeks don't rebuild */
    if (!c->isFixedScreen || c->stream.empty()) return;
    const size_t SNAPSHOT_INTERVAL = 512;
    c->vtSnapshots.clear();
    c->cols = c->fixedCols > 0 ? c->fixedCols : 80;
    c->rows = c->fixedRows > 0 ? c->fixedRows : 24;
    c->grid.assign((size_t)c->cols * c->rows, RetroCell{32, 15, 0, 0});
    c->term = RetroTerm();
    c->term.decDouble = c->decDouble ? 1 : 0;
    c->term.defFg = 15; c->term.defBg = 0;
    c->term.fg = c->term.defFg; c->term.bg = c->term.defBg;
    c->term.fixed = 1;
    size_t pos = 0;
    const size_t n = c->stream.size();
    /* Pass &c->cols / &c->rows (NOT locals) so retro_ansi_feed's fixed-screen
       clipping uses the real viewport (80x24). Passing zero-initialized
       locals made put_cell clip every write (y >= *rows==0), producing blank
       snapshots even though live playback (which passes &c->cols/&c->rows)
       rendered fine. */
    while (pos < n) {
        size_t next = pos + SNAPSHOT_INTERVAL;
        if (next > n) next = n;
        retro_ansi_feed(&c->term, c->grid, &c->cols, &c->rows,
                        c->stream.data() + pos, next - pos);
        pos = next;
        RetroVtSnapshot s;
        s.pos = pos;
        s.cx = c->term.cx; s.cy = c->term.cy;
        s.cols = c->cols; s.rows = c->rows;
        s.term = c->term;                  /* full terminal incl. scroll region, charset, lineAttr, pending */
        s.grid = c->grid;
        c->vtSnapshots.push_back(std::move(s));
    }
}

void retro_seek_percent(RetroContext* c, double percent) {
    if (!c || !c->animated) return;
    if (percent < 0) percent = 0;
    if (percent > 1) percent = 1;
    /* RIPscrip: seek to byte boundary, snapping cleanly to command boundaries. */
    if (c->rip) {
        size_t total = retro_rip_get_stream_size(c->rip);
        size_t target = (size_t)(percent * (double)total + 0.5);
        if (target > total) target = total;
        c->streamByteFrac = 0.0;
        retro_rip_seek_byte(c->rip, target, c->pixels);
        c->streamPos = retro_rip_get_stream_pos(c->rip);
        c->dirty = true;
        return;
    }
    /* Durdraw: frame-based seek. */
    if (!c->durFrames.empty()) {
        int n = (int)c->durFrames.size();
        int f = (int)(percent * n);
        if (f >= n) f = n - 1;
        if (f < 0) f = 0;
        c->grid = c->durFrames[f];
        c->durFrame = f;
        c->streamPos = (size_t)f;
        c->streamT = (double)f / c->fps;
        rasterize(c);
        c->dirty = true;
        return;
    }
    size_t target = (size_t)(percent * c->stream.size());
    const uint8_t* sep = NULL;
    /* For the very start, feed at least through the first frame separator
       (0x1A) so the first frame is visible rather than a blank screen. For a
       raw VT stream (no separators) show the first drawn content (like
       theattyr's line-by-line playback) instead of a blank first frame. */
    if (target == 0) {
        sep = (const uint8_t*)memchr(c->stream.data(), 0x1A, c->stream.size());
        if (sep) target = (size_t)(sep - c->stream.data()) + 1;
        else target = (size_t)(c->stream.size() < 1024 ? c->stream.size() : 1024);
    }
    /* Fixed-screen (scroll-region) VT animation: restore the nearest snapshot
       at <= target, then re-feed only the tail bytes. This reproduces the
       exact accumulated screen (scroll region + charset + line attrs + grid)
       instead of replaying from byte 0, which is slow and rendered these
       streams blank. */
    if (c->isFixedScreen) {
        build_vt_snapshots(c);
        if (!c->vtSnapshots.empty()) {
            size_t lo = 0, hi = c->vtSnapshots.size();
            while (lo < hi) {
                size_t mid = (lo + hi) / 2;
                if (c->vtSnapshots[mid].pos <= target) lo = mid + 1;
                else hi = mid;
            }
            size_t idx = (lo > 0) ? lo - 1 : 0;
            const RetroVtSnapshot& s = c->vtSnapshots[idx];
            c->term = s.term;
            c->cols = s.cols; c->rows = s.rows;
            c->grid = s.grid;
            c->term.cx = s.cx; c->term.cy = s.cy;
            if (s.pos < target) {
                int gc = s.cx, gr = s.cy;
                retro_ansi_feed(&c->term, c->grid, &gc, &gr,
                                c->stream.data() + s.pos, target - s.pos);
            }
            c->streamPos = target;
            rasterize(c);
            c->dirty = true;
            return;
        }
        /* No snapshots (empty stream) - fall through to the growable path. */
    }
    c->streamPos = 0;
    c->term = RetroTerm();
    c->term.decDouble = c->decDouble ? 1 : 0;
    c->term.defFg = 15; c->term.defBg = 0;
    c->term.fg = c->term.defFg; c->term.bg = c->term.defBg;
    if (c->isFixedScreen) c->term.fixed = 1;
    /* Keep the locked canvas size (from fix_anim_canvas) so the canvas does
       not change during playback; pre-size the grid so feeding is safe. */
    c->grid.clear();
    if (c->fixedCols > 0 && c->fixedRows > 0) {
        c->cols = c->fixedCols;
        c->rows = c->fixedRows;
        c->grid.assign((size_t)c->cols * c->rows, RetroCell{32, 15, 0, 0});
    }
    int gc = 0, gr = 0;
    retro_ansi_feed(&c->term, c->grid, &gc, &gr,
                    c->stream.data(), target);
    c->cols = c->cols > 0 ? c->cols : (gc > 0 ? gc : 80);
    if (c->fixedRows <= 0) c->rows = gr > 0 ? gr : c->rows;
    if (c->grid.size() < (size_t)c->cols * c->rows)
        c->grid.resize((size_t)c->cols * c->rows, RetroCell{32, 15, 0});
    /* For a raw VT stream we pre-fed a small chunk so the first frame is
       visible, but the playhead stays at 0 so playback starts from the very
       beginning (matching theattyr). For framed streams the playhead is at
       the end of the first frame. */
    c->streamPos = sep ? target : 0;
    rasterize(c);
    c->dirty = true;
}

double retro_get_percent(const RetroContext* c) {
    if (!c || !c->animated) return 0.0;
    if (c->rip) {
        size_t total = retro_rip_get_stream_size(c->rip);
        if (total == 0) return 1.0;
        return (double)retro_rip_get_stream_pos(c->rip) / (double)total;
    }
    if (!c->durFrames.empty())
        return (double)c->durFrame / (double)c->durFrames.size();
    if (c->stream.empty()) return 0.0;
    return (double)c->streamPos / (double)c->stream.size();
}

int retro_get_frame_count(const RetroContext* c) {
    if (!c || !c->animated) return 0;
    if (c->rip) return retro_rip_get_frame_count(c->rip);
    if (!c->durFrames.empty()) return (int)c->durFrames.size();
    if (c->stream.empty()) return 0;
    int n = 0;
    for (uint8_t b : c->stream)
        if (b == 0x1A) n++;
    return n;
}

void retro_seek_frame(RetroContext* c, int frame) {
    if (!c || !c->animated) return;
    if (c->rip) {
        c->streamByteFrac = 0.0;
        retro_rip_seek_frame(c->rip, frame, c->pixels);
        c->streamPos = retro_rip_get_stream_pos(c->rip);
        c->dirty = true;
        return;
    }
    /* Durdraw: direct frame lookup. */
    if (!c->durFrames.empty()) {
        int n = (int)c->durFrames.size();
        if (frame < 0) frame = 0;
        if (frame >= n) frame = n - 1;
        c->grid = c->durFrames[frame];
        c->durFrame = frame;
        c->streamPos = (size_t)frame;
        rasterize(c);
        c->dirty = true;
        return;
    }
    if (c->stream.empty()) return;
    if (frame < 0) frame = 0;
    int count = retro_get_frame_count(c);
    if (frame >= count && count > 0) frame = count - 1;

    /* Find the end of the requested frame (after its 0x1A separator). */
    size_t target = 0;
    int seen = 0;
    for (size_t i = 0; i < c->stream.size(); i++) {
        if (c->stream[i] == 0x1A) {
            if (seen == frame) { target = i + 1; break; }
            seen++;
        }
    }
    if (target == 0) {
        /* No 0x1A frame separators (a raw VT100 stream). The stream may end
           with a clear-screen (ESC[2J) that wipes the picture, so seek to the
           last drawn content before a trailing clear, else to the end. */
        size_t lastClear = 0;
        for (size_t i = 3; i + 3 < c->stream.size(); i++) {
            if (c->stream[i] == 0x1B && c->stream[i + 1] == '[' &&
                c->stream[i + 2] == '2' && c->stream[i + 3] == 'J')
                lastClear = i;
        }
        if (lastClear > 0 && lastClear < c->stream.size())
            target = lastClear;
        else
            target = c->stream.size();
    }

    c->streamPos = 0;
    c->term = RetroTerm();
    c->term.decDouble = c->decDouble ? 1 : 0;
    c->term.defFg = 15; c->term.defBg = 0;
    c->term.fg = c->term.defFg; c->term.bg = c->term.defBg;
    if (c->isFixedScreen) c->term.fixed = 1;
    c->grid.clear();
    if (c->fixedCols > 0 && c->fixedRows > 0) {
        c->cols = c->fixedCols;
        c->rows = c->fixedRows;
        c->grid.assign((size_t)c->cols * c->rows, RetroCell{32, 15, 0, 0});
    }
    int gc = 0, gr = 0;
    retro_ansi_feed(&c->term, c->grid, &gc, &gr,
                    c->stream.data(), target);
    c->cols = c->cols > 0 ? c->cols : (gc > 0 ? gc : 80);
    /* Grow to the actual fed height for VT streams (no SAUCE rows), but keep
       the locked canvas size when fix_anim_canvas was applied. */
    if (c->fixedRows <= 0 && gr > c->rows) c->rows = gr;
    if (c->rows < 1) c->rows = 1;
    if (c->grid.size() < (size_t)c->cols * c->rows)
        c->grid.resize((size_t)c->cols * c->rows, RetroCell{32, 15, 0});
    c->streamPos = target;
    rasterize(c);
    c->dirty = true;
}

/* ------------------------------------------------------------------ */
/* Text export                                                         */
/* ------------------------------------------------------------------ */
static void append_char(std::string& out, const char* utf8) {
    out += utf8;
}

size_t retro_export_text(const RetroContext* c, char* out, size_t outcap,
                         int skip_rows, int max_rows) {
    if (!c || !out || outcap == 0) return 0;
    std::string buf;
    int start = skip_rows < 0 ? 0 : skip_rows;
    int end = max_rows > 0 ? start + max_rows : c->rows;
    if (end > c->rows) end = c->rows;

    static const char* unicode[256] = {
        "\x00","\x01","\x02","\x03","\x04","\x05","\x06","\x07","\x08","\x09","\x0A","\x0B","\x0C","\x0D","\x0E","\x0F",
        "\x10","\x11","\x12","\x13","\x14","\x15","\x16","\x17","\x18","\x19","\x1A","\x1B","\x1C","\x1D","\x1E","\x1F",
        " ","!","\"","#","$","%","&","'","(",")","*","+",",","-",".","/",
        "0","1","2","3","4","5","6","7","8","9",":",";","<","=",">","?",
        "@","A","B","C","D","E","F","G","H","I","J","K","L","M","N","O",
        "P","Q","R","S","T","U","V","W","X","Y","Z","[","\\","]","^","_",
        "`","a","b","c","d","e","f","g","h","i","j","k","l","m","n","o",
        "p","q","r","s","t","u","v","w","x","y","z","{","|","}","~","\x7F",
        "\xE2\x82\xAC","\x81","\xE2\x80\x9A","\xC6\x92","\xE2\x80\x9E","\xE2\x80\xA6","\xE2\x80\xA0","\xE2\x80\xA1","\xCB\x86","\xE2\x80\xB0","\xC5\xA0","\xE2\x80\xB9","\xC5\x92","\x8D","\xC5\xBD","\x8F",
        "\x90","\xE2\x80\x98","\xE2\x80\x99","\xE2\x80\x9C","\xE2\x80\x9D","\xE2\x80\xA2","\xE2\x80\x93","\xE2\x80\x94","\xCB\x9C","\xE2\x84\xA2","\xC5\xA1","\xE2\x80\xBA","\xC5\x93","\x9D","\xC5\xBE","\x9F",
        "\xC2\xA0","\xA1","\xA2","\xA3","\xA4","\xA5","\xA6","\xA7","\xA8","\xA9","\xAA","\xAB","\xAC","\xAD","\xAE","\xAF",
        "\xB0","\xB1","\xB2","\xB3","\xB4","\xB5","\xB6","\xB7","\xB8","\xB9","\xBA","\xBB","\xBC","\xBD","\xBE","\xBF",
        "\xC0","\xC1","\xC2","\xC3","\xC4","\xC5","\xC6","\xC7","\xC8","\xC9","\xCA","\xCB","\xCC","\xCD","\xCE","\xCF",
        "\xD0","\xD1","\xD2","\xD3","\xD4","\xD5","\xD6","\xD7","\xD8","\xD9","\xDA","\xDB","\xDC","\xDD","\xDE","\xDF",
        "\xE0","\xE1","\xE2","\xE3","\xE4","\xE5","\xE6","\xE7","\xE8","\xE9","\xEA","\xEB","\xEC","\xED","\xEE","\xEF",
        "\xF0","\xF1","\xF2","\xF3","\xF4","\xF5","\xF6","\xF7","\xF8","\xF9","\xFA","\xFB","\xFC","\xFD","\xFE","\xFF"
    };

    for (int r = start; r < end; r++) {
        for (int col = 0; col < c->cols; col++) {
            size_t gi = (size_t)r * c->cols + col;
            if (gi >= c->grid.size()) break;
            const RetroCell& cell = c->grid[gi];
            /* Codepoints >= 0x100 are direct Unicode (DEC scan lines
               U+23BA-23BD are BELOW U+2500, so the threshold is 0x100). */
            if (cell.code >= 0x100) {
                /* Unicode box/half-block glyph: emit its UTF-8 encoding so
                   DEC scan-line heights (the bullet's varying line heights)
                   survive text export. */
                char u[4];
                u[0] = (char)(0xE0 | (cell.code >> 12));
                u[1] = (char)(0x80 | ((cell.code >> 6) & 0x3F));
                u[2] = (char)(0x80 | (cell.code & 0x3F));
                u[3] = '\0';
                append_char(buf, u);
            } else {
                append_char(buf, unicode[cell.code]);
            }
        }
        if (r + 1 < end) buf += '\n';
    }
    if (buf.size() >= outcap) buf.resize(outcap - 1);
    memcpy(out, buf.c_str(), buf.size());
    out[buf.size()] = '\0';
    return buf.size();
}

int retro_get_cell(const RetroContext* c, int col, int row,
                   uint8_t* code, uint8_t* fg, uint8_t* bg) {
    if (!c || col < 0 || row < 0 || col >= c->cols || row >= c->rows) return 0;
    const RetroCell& cell = c->grid[(size_t)row * c->cols + col];
    if (code) *code = cell.code;
    if (fg) *fg = (uint8_t)(cell.fg & 255);
    if (bg) *bg = (uint8_t)(cell.bg & 255);
    return 1;
}

void retro_set_dec_double(RetroContext* c, int enable) {
    if (!c) return;
    bool want = (enable != 0);
    if (c->decDouble != want) {
        c->decDouble = want;
        c->dirty = true;
    }
}

int retro_get_dec_double(const RetroContext* c) {
    return (c && c->decDouble) ? 1 : 0;
}

void retro_set_scan_line_scale(RetroContext* c, int scale) {
    if (!c) return;
    /* scale is the scan-line band height in px: 1=hairline, 2=normal (default),
       4=thick, 8=very thick. Clamp to a sane range. */
    if (scale < 1) scale = 1;
    if (scale > 8) scale = 8;
    if (c->scanLineThickness != scale) {
        c->scanLineThickness = scale;
        c->dirty = true;
    }
}

int retro_get_scan_line_scale(const RetroContext* c) {
    return c ? c->scanLineThickness : 2;
}

void retro_set_scan_line_dash(RetroContext* c, int pct) {
    if (!c) return;
    /* pct = scan-line dash length as a percent of the cell width, centred.
       100 = full width (solid line, default); ~45 = dashed (Linux-terminal
       look). Purely cosmetic: only changes the drawn dash width, not the grid,
       so mark dirty (no buffer resize). */
    if (pct < 5) pct = 5;
    if (pct > 100) pct = 100;
    if (c->scanLineDash != pct) {
        c->scanLineDash = pct;
        c->dirty = true;
    }
}

int retro_get_scan_line_dash(const RetroContext* c) {
    return c ? c->scanLineDash : 100;
}

void retro_set_scan_line_align(RetroContext* c, int mode) {
    /* 0 = centred dash (default), 1 = flush-left (Linux terminal look).
       Purely cosmetic: only moves the dash inside its cell, no resize. */
    if (mode != 0) mode = 1;
    if (!c || c->scanLineAlign == mode) return;
    c->scanLineAlign = mode;
    c->dirty = true;
}

int retro_get_scan_line_align(const RetroContext* c) {
    return c ? c->scanLineAlign : 0;
}

void retro_set_scan_line_jitter(RetroContext* ctx, int pct) {
    /* pct = per-character scan-line dash jitter (0=off, 1-100). Purely
       cosmetic: only varies each dash's length/offset, no buffer resize. */
    if (pct < 0) pct = 0;
    if (pct > 100) pct = 100;
    if (!ctx || ctx->scanLineJitter == pct) return;
    ctx->scanLineJitter = pct;
    ctx->dirty = true;
}

int retro_get_scan_line_jitter(const RetroContext* c) {
    return c ? c->scanLineJitter : 0;
}
