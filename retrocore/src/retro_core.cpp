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
#include "retro_json.h"

#include <cstring>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>
#include <map>

/* ------------------------------------------------------------------
   Golden VT100 DEC scan-line defaults (compile-time overridable).
   retrocore\golden_defaults.bat passes these as /D macros (overridable
   via RETRO_SCAN_* env vars); the #ifndef guards below are the fallback
   when compiling without the build script. See
   docs/VT100 扫描线平滑原理（pv 子弹轨迹）.md for rationale.
   ------------------------------------------------------------------ */
#ifndef RETRO_GOLDEN_SCAN_THICKNESS
#  define RETRO_GOLDEN_SCAN_THICKNESS 1
#endif
#ifndef RETRO_GOLDEN_SCAN_DASH
#  define RETRO_GOLDEN_SCAN_DASH 45
#endif
#ifndef RETRO_GOLDEN_SCAN_ALIGN
#  define RETRO_GOLDEN_SCAN_ALIGN 1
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
    bool decDouble = false;
    /* DEC horizontal scan-line (U+23BA-23BD / U+2500) band height in pixels.
       1 = crisp terminal hairline at 8x16 (default), 2 = bold, 4 = thick. */
    int scanLineThickness = RETRO_GOLDEN_SCAN_THICKNESS;
    /* DEC U+23BA-23BD dash width as a percentage of cell width. Default 45
       matches Windows Terminal (~5px/11px); U+2500 is always 100% full width. */
    int scanLineDash = RETRO_GOLDEN_SCAN_DASH;
    /* Horizontal alignment of U+23BA-23BD dashes inside the cell.
       1 = flush-left (Windows Terminal, default), 0 = centred. */
    int scanLineAlign = RETRO_GOLDEN_SCAN_ALIGN;
    /* Effective character-cell width/height OVERRIDES (0 = auto: use the
       format's native fontW/fontH set by each loader, 8x16 for CP437). */
    int cellWidth = 0;
    int cellHeight = 0;
    int fontW = 8, fontH = 16;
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
    uint8_t animDefFg = 15;        /* default fg for animated ANSI (7 for VT, 15 for ANS) */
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
    std::vector<double> durFrameStart; /* cumulative start time (sec) of each frame */
    double durTotalTime = 0.0;         /* total movie duration honoring per-frame delay */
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
    /* asciicast v2 NDJSON header: starts with '{"version":' (optional whitespace). */
    {
        size_t i = 0;
        while (i < len && (data[i] == ' ' || data[i] == '\t' || data[i] == '\r' || data[i] == '\n')) i++;
        if (i < len && data[i] == '{') {
            size_t scan = (len - i < 256) ? (len - i) : 256;
            std::string hdr((const char*)(data + i), scan);
            if (hdr.find("\"version\"") != std::string::npos)
                return RetroKind::Cast;
        }
    }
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
    /* Parse asciicast v2 NDJSON:
       Line 1: JSON header object {"version": 2, "width": 80, "height": 24, ...}
       Lines 2+: JSON event arrays [time, "o", "<ANSI/terminal output>"] */
    int cols = 80, rows = 24;
    double maxT = 0.0;
    c->stream.clear();
    c->vtSnapshots.clear();
    c->vtSnapshotsBuilt = false;

    size_t pos = 0;
    bool firstLine = true;
    while (pos < len) {
        size_t end = pos;
        while (end < len && data[end] != '\n') end++;
        size_t lineLen = end - pos;
        if (lineLen > 0 && data[pos + lineLen - 1] == '\r') lineLen--;
        std::string line((const char*)(data + pos), lineLen);
        pos = (end < len) ? (end + 1) : len;

        /* Skip blank lines. */
        size_t ns = line.find_first_not_of(" \t");
        if (ns == std::string::npos) continue;

        Json j;
        if (!json_parse(line, j)) {
            firstLine = false;
            continue;
        }
        if (firstLine && j.isObj()) {
            firstLine = false;
            if (const Json* w = j.get("width")) {
                int wv = (int)w->asNum(80);
                if (wv >= 1 && wv <= 4096) cols = wv;
            }
            if (const Json* h = j.get("height")) {
                int hv = (int)h->asNum(24);
                if (hv >= 1 && hv <= 512) rows = hv;
            }
            continue;
        }
        firstLine = false;
        if (j.isArr() && j.size() >= 3 &&
            j.arr[1].type == Json::JStr && j.arr[1].asStr() == "o" &&
            j.arr[2].type == Json::JStr) {
            double t = j.arr[0].asNum(0.0);
            if (t > maxT) maxT = t;
            const std::string& payload = j.arr[2].asStr();
            c->stream.insert(c->stream.end(), payload.begin(), payload.end());
        }
    }

    init_palette(c);
    c->animDefFg = 7;
    c->palette[7] = {0xCC, 0xCC, 0xCC};
    c->cols = cols;
    c->rows = rows;
    c->fixedCols = cols;
    c->fixedRows = rows;
    c->isFixedScreen = true;
    c->fontW = 8; c->fontH = 16;
    c->streamPos = 0;
    c->streamByteFrac = 0.0;
    c->streamDur = maxT;
    c->grid.assign((size_t)cols * rows, RetroCell{32, c->animDefFg, 0, 0});
    c->term = RetroTerm();
    c->term.decDouble = c->decDouble ? 1 : 0;
    c->term.defFg = c->animDefFg; c->term.defBg = 0;
    c->term.fg = c->term.defFg; c->term.bg = c->term.defBg;
    c->term.fixed = 1;
    c->term.utf8Mode = 1;
    c->animated = true;
    c->kind = RetroKind::Cast;
    c->format = RETRO_FMT_CAST;
    return 1;
}

/* Return true only if data is strictly valid UTF-8 and contains either a
   UTF-8 BOM (EF BB BF) or at least one 3- or 4-byte UTF-8 sequence (e.g.
   Unicode block/box/geometric/mosaic glyphs >= U+0800). Requiring >= 3-byte
   sequences prevents accidental 2-byte CP437 pairs (such as 0xC4 0xB3) from
   ever being misclassified as UTF-8. */
static bool is_strict_multibyte_utf8(const uint8_t* data, size_t len) {
    bool hasBom = (len >= 3 && data[0] == 0xEF && data[1] == 0xBB && data[2] == 0xBF);
    bool has3or4 = false;
    size_t i = hasBom ? 3 : 0;
    while (i < len) {
        uint8_t b = data[i];
        if (b < 0x80) { i++; continue; }
        size_t need = 0;
        uint32_t cp = 0;
        if ((b & 0xE0) == 0xC0)      { need = 2; cp = b & 0x1F; }
        else if ((b & 0xF0) == 0xE0) { need = 3; cp = b & 0x0F; }
        else if ((b & 0xF8) == 0xF0) { need = 4; cp = b & 0x07; }
        else return false;
        if (i + need > len) return false;
        for (size_t k = 1; k < need; k++) {
            if ((data[i + k] & 0xC0) != 0x80) return false;
            cp = (cp << 6) | (data[i + k] & 0x3F);
        }
        /* Reject overlong encodings & surrogates. */
        if ((need == 2 && cp < 0x80) ||
            (need == 3 && (cp < 0x800 || (cp >= 0xD800 && cp <= 0xDFFF))) ||
            (need == 4 && (cp < 0x10000 || cp > 0x10FFFF)))
            return false;
        if (need >= 3) has3or4 = true;
        i += need;
    }
    return hasBom || has3or4;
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
    const uint8_t* feedData = data;
    size_t feedLen = len;
    if (!isNfo && is_strict_multibyte_utf8(data, len)) {
        term.utf8Mode = 1;
        if (feedLen >= 3 && feedData[0] == 0xEF && feedData[1] == 0xBB && feedData[2] == 0xBF) {
            feedData += 3;
            feedLen -= 3;
        }
    }
    retro_ansi_feed(&term, grid, &gc, &gr, feedData, feedLen);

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
                          const RetroSauce* sauce, bool isVt) {
    c->cols = sauce && sauce->columns > 0 ? sauce->columns : 80;
    c->rows = sauce && sauce->rows > 0 ? sauce->rows : 25;
    c->fontW = 8; c->fontH = 16;
    c->iceColors = sauce ? sauce->iceColors : false;
    c->ninePixel = sauce ? sauce->ninePixel : false;
    init_palette(c);
    /* For VT100 streams, use normal gray (index 7, tuned to Windows Terminal
       #CCCCCC) as default fg so ESC[1m bold (index 15, #FFFFFF) preserves the
       foreground/background brightness contrast of the original terminal. */
    c->animDefFg = isVt ? 7 : 15;
    if (isVt) {
        c->palette[7] = {0xCC, 0xCC, 0xCC};
    }
    c->stream.assign(data, data + len);
    c->streamPos = 0;
    c->streamByteFrac = 0.0;
    c->term = RetroTerm();
    c->term.decDouble = c->decDouble ? 1 : 0;
    c->term.defFg = c->animDefFg; c->term.defBg = 0;
    c->term.fg = c->term.defFg; c->term.bg = c->term.defBg;
    c->animated = true;
    c->kind = RetroKind::Ans;
    if (isVt) c->format = RETRO_FMT_VT;
    return 1;
}

/* Lock the animation canvas to its final (max) size so the viewport does not
   resize while the stream is being played back.

   - Streams that use DECSTBM scroll regions / RI are fixed 80x24 scrolling
     terminal viewports (bambi.vt, xmas.vt, xmas.large).
   - Non-scrolling VT streams (dont-worry.vt, july.4.vt, firework.vt) are
     dry-run to find their tight non-blank bounding box instead of keeping
     grid_grow's power-of-2 size (128x32 -> 80x25, eliminating 48 empty cols
     of black padding). If a VT stream overflows >40 visible rows (e.g.
     firework.vt relying on terminal scroll), lock to a fixed 80x24 scrolling
     viewport. */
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
        c->grid.assign((size_t)fc * fr, RetroCell{32, c->animDefFg, 0, 0});
        return;
    }

    std::vector<RetroCell> g;
    int gc = 0, gr = 0;
    RetroTerm t;
    t.defFg = c->animDefFg; t.defBg = 0;
    t.fg = t.defFg; t.bg = 0;
    retro_ansi_feed(&t, g, &gc, &gr, c->stream.data(), c->stream.size());

    int fc = gc > 0 ? gc : 80;
    int fr = gr > 0 ? gr : 25;
    if (c->format == RETRO_FMT_VT) {
        int maxCol = -1, maxRow = -1;
        for (int r = 0; r < gr; r++) {
            for (int x = 0; x < gc; x++) {
                const RetroCell& cell = g[(size_t)r * gc + x];
                if (cell.code != ' ' && cell.code != 0) {
                    if (x > maxCol) maxCol = x;
                    if (r > maxRow) maxRow = r;
                }
            }
        }
        /* Streams that scroll far past a screen via repeated LF (firework.vt)
           grow the dry-run grid past 40 rows even if a later ESC[2J clears
           them; treat those as standard 80x24 scrolling VT terminals. */
        if (gr >= 40 || maxRow >= 40) {
            fc = 80; fr = 24;
            c->fixedCols = fc; c->fixedRows = fr;
            c->cols = fc; c->rows = fr;
            c->term.fixed = 1;
            c->isFixedScreen = true;
            c->grid.assign((size_t)fc * fr, RetroCell{32, c->animDefFg, 0, 0});
            return;
        }
        fc = (maxCol >= 0 && maxCol + 1 > 80) ? (maxCol + 1) : 80;
        fr = (maxRow >= 0 && maxRow + 1 > 24) ? (maxRow + 1) : 24;
    }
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
    c->grid.assign((size_t)fc * fr, RetroCell{32, c->animDefFg, 0, 0});
}

/* Procedural pixel-exact renderer for Unicode block/geometric/legacy mosaic
   glyphs (cell.code >= 0x100, excluding DEC scan lines U+23BA-23BD / U+2500
   which have their own dedicated handler). Returns true if drawn. */
static bool draw_unicode_block_glyph(uint8_t* pixels, int w, int h,
                                     int px, int py, int cellW, int ch,
                                     uint32_t code, RetroRGB fgc) {
    auto plot = [&](int lx, int ly) {
        int gx = px + lx, gy = py + ly;
        if (gx < 0 || gx >= w || gy < 0 || gy >= h) return;
        size_t idx = ((size_t)gy * w + gx) * 4;
        pixels[idx + 0] = fgc.b;
        pixels[idx + 1] = fgc.g;
        pixels[idx + 2] = fgc.r;
        pixels[idx + 3] = 255;
    };
    auto fill_rect = [&](int x0, int y0, int x1, int y1) {
        if (x0 < 0) x0 = 0;
        if (y0 < 0) y0 = 0;
        if (x1 > cellW) x1 = cellW;
        if (y1 > ch) y1 = ch;
        for (int ly = y0; ly < y1; ly++)
            for (int lx = x0; lx < x1; lx++)
                plot(lx, ly);
    };

    /* 1. Unicode Block Elements (U+2580..U+259F) */
    if (code == 0x2580) { /* ▀ upper half */
        fill_rect(0, 0, cellW, ch / 2);
        return true;
    }
    if (code >= 0x2581 && code <= 0x2588) { /* ▁..█ lower 1/8..8/8 */
        int n = (int)(code - 0x2580);
        int bh = (n * ch + 4) / 8;
        if (bh < 1) bh = 1;
        if (n == 8) bh = ch;
        fill_rect(0, ch - bh, cellW, ch);
        return true;
    }
    if (code >= 0x2589 && code <= 0x258F) { /* ▉..▏ left 7/8..1/8 */
        int n = 8 - (int)(code - 0x2588);
        int bw = (n * cellW + 4) / 8;
        if (bw < 1) bw = 1;
        fill_rect(0, 0, bw, ch);
        return true;
    }
    if (code == 0x2590) { /* ▐ right half */
        fill_rect(cellW / 2, 0, cellW, ch);
        return true;
    }
    if (code == 0x2594) { /* ▔ upper 1/8 */
        int bh = (ch + 4) / 8; if (bh < 1) bh = 1;
        fill_rect(0, 0, cellW, bh);
        return true;
    }
    if (code == 0x2595) { /* ▕ right 1/8 */
        int bw = (cellW + 4) / 8; if (bw < 1) bw = 1;
        fill_rect(cellW - bw, 0, cellW, ch);
        return true;
    }
    if (code >= 0x2596 && code <= 0x259F) { /* 2x2 quadrants: bit0=UL,1=UR,2=LL,3=LR */
        static const uint8_t qmask[10] = {
            0x4, 0x8, 0x1, 0xD, 0x9, 0x7, 0xB, 0x2, 0x6, 0xE
        };
        uint8_t m = qmask[code - 0x2596];
        int mx = cellW / 2, my = ch / 2;
        if (m & 0x1) fill_rect(0,  0,  mx,    my);
        if (m & 0x2) fill_rect(mx, 0,  cellW, my);
        if (m & 0x4) fill_rect(0,  my, mx,    ch);
        if (m & 0x8) fill_rect(mx, my, cellW, ch);
        return true;
    }

    /* 2. Box diagonals (U+2571..U+2573) */
    if (code == 0x2571 || code == 0x2572 || code == 0x2573) {
        for (int ly = 0; ly < ch; ly++) {
            int x_slash = (cellW - 1) - (ly * (cellW - 1) + (ch - 1) / 2) / (ch > 1 ? ch - 1 : 1);
            int x_back  = (ly * (cellW - 1) + (ch - 1) / 2) / (ch > 1 ? ch - 1 : 1);
            if (code == 0x2571 || code == 0x2573) plot(x_slash, ly);
            if (code == 0x2572 || code == 0x2573) plot(x_back, ly);
        }
        return true;
    }

    /* 3. Geometric right triangles (U+25E2..U+25E5: ◢ ◣ ◤ ◥) */
    if (code >= 0x25E2 && code <= 0x25E5) {
        for (int ly = 0; ly < ch; ly++) {
            double v = (ly + 0.5) / (double)ch;
            for (int lx = 0; lx < cellW; lx++) {
                double u = (lx + 0.5) / (double)cellW;
                bool inside = false;
                if (code == 0x25E2) inside = (u + v >= 1.0);      /* ◢ lower right */
                else if (code == 0x25E3) inside = (u <= v);       /* ◣ lower left */
                else if (code == 0x25E4) inside = (u + v <= 1.0); /* ◤ upper left */
                else if (code == 0x25E5) inside = (u >= v);       /* ◥ upper right */
                if (inside) plot(lx, ly);
            }
        }
        return true;
    }

    /* 4. Starbursts (U+2733 ✳, U+2734 ✴) */
    if (code == 0x2733 || code == 0x2734) {
        int cx = cellW / 2, cy = ch / 2;
        int rx = cellW / 2 - 1; if (rx < 1) rx = 1;
        int ry = ch / 3; if (ry < 2) ry = 2;
        for (int d = -rx; d <= rx; d++) plot(cx + d, cy);
        for (int d = -ry; d <= ry; d++) plot(cx, cy + d);
        int dr = (rx < ry ? rx : ry);
        for (int d = -dr; d <= dr; d++) {
            plot(cx + d, cy + d);
            plot(cx + d, cy - d);
        }
        return true;
    }

    /* 5. Unicode 13.0 Symbols for Legacy Computing: Block Sextants (U+1FB00..U+1FB3B) */
    if (code >= 0x1FB00 && code <= 0x1FB3B) {
        int m = (int)(code - 0x1FB00) + 1;
        if (m >= 21) m++;
        if (m >= 42) m++;
        int xs[3] = { 0, cellW / 2, cellW };
        int ys[4] = { 0, ch / 3, (ch * 2) / 3, ch };
        for (int row = 0; row < 3; row++) {
            for (int col = 0; col < 2; col++) {
                if (m & (1 << (row * 2 + col)))
                    fill_rect(xs[col], ys[row], xs[col + 1], ys[row + 1]);
            }
        }
        return true;
    }

    /* 6. Smooth Mosaic Diagonal Wedges (U+1FB3C..U+1FB6F, Unicode 13.0).
       U+1FB3C..U+1FB51 (22 glyphs) fill the LOWER side of 22 canonical cut
       lines (always directed left-to-right, x0 < x1); U+1FB52..U+1FB67 fill
       the exact UPPER complement of the same 22 cut lines. */
    if (code >= 0x1FB3C && code <= 0x1FB67) {
        static const double kCut[22][4] = {
            {0.0, 2.0/3.0, 0.5, 1.0},     /* 0: 3C/52 LML -> LC */
            {0.0, 2.0/3.0, 1.0, 1.0},     /* 1: 3D/53 LML -> LR */
            {0.0, 1.0/3.0, 0.5, 1.0},     /* 2: 3E/54 UML -> LC */
            {0.0, 1.0/3.0, 1.0, 1.0},     /* 3: 3F/55 UML -> LR */
            {0.0, 0.0,     0.5, 1.0},     /* 4: 40/56 UL  -> LC */
            {0.0, 1.0/3.0, 0.5, 0.0},     /* 5: 41/57 UML -> UC */
            {0.0, 1.0/3.0, 1.0, 0.0},     /* 6: 42/58 UML -> UR */
            {0.0, 2.0/3.0, 0.5, 0.0},     /* 7: 43/59 LML -> UC */
            {0.0, 2.0/3.0, 1.0, 0.0},     /* 8: 44/5A LML -> UR */
            {0.0, 1.0,     0.5, 0.0},     /* 9: 45/5B LL  -> UC */
            {0.0, 2.0/3.0, 1.0, 1.0/3.0}, /* 10: 46/5C LML -> UMR */
            {0.5, 1.0,     1.0, 2.0/3.0}, /* 11: 47/5D LC  -> LMR */
            {0.0, 1.0,     1.0, 2.0/3.0}, /* 12: 48/5E LL  -> LMR */
            {0.5, 1.0,     1.0, 1.0/3.0}, /* 13: 49/5F LC  -> UMR */
            {0.0, 1.0,     1.0, 1.0/3.0}, /* 14: 4A/60 LL  -> UMR */
            {0.5, 1.0,     1.0, 0.0},     /* 15: 4B/61 LC  -> UR */
            {0.5, 0.0,     1.0, 1.0/3.0}, /* 16: 4C/62 UC  -> UMR */
            {0.0, 0.0,     1.0, 1.0/3.0}, /* 17: 4D/63 UL  -> UMR */
            {0.5, 0.0,     1.0, 2.0/3.0}, /* 18: 4E/64 UC  -> LMR */
            {0.0, 0.0,     1.0, 2.0/3.0}, /* 19: 4F/65 UL  -> LMR */
            {0.5, 0.0,     1.0, 1.0},     /* 20: 50/66 UC  -> LR */
            {0.0, 1.0/3.0, 1.0, 2.0/3.0}, /* 21: 51/67 UML -> LMR */
        };
        bool upper = (code >= 0x1FB52);
        int idx = upper ? (int)(code - 0x1FB52) : (int)(code - 0x1FB3C);
        double x0 = kCut[idx][0], y0 = kCut[idx][1];
        double x1 = kCut[idx][2], y1 = kCut[idx][3];
        for (int ly = 0; ly < ch; ly++) {
            double v = (ly + 0.5) / (double)ch;
            for (int lx = 0; lx < cellW; lx++) {
                double u = (lx + 0.5) / (double)cellW;
                /* Since x1 > x0, cross >= 0 is strictly BELOW the cut line. */
                double cross = (x1 - x0) * (v - y0) - (y1 - y0) * (u - x0);
                if (upper ? (cross <= 0.0) : (cross >= 0.0)) plot(lx, ly);
            }
        }
        return true;
    }
    if (code >= 0x1FB68 && code <= 0x1FB6F) {
        /* 1FB68..6B: upper/right/lower/left triangular quarters;
           1FB6C..6F: left/upper/right/lower triangular wedges. */
        int k = (int)(code - 0x1FB68);
        bool invert = (k < 4);
        int dir = k & 3;
        for (int ly = 0; ly < ch; ly++) {
            double v = (ly + 0.5) / (double)ch;
            for (int lx = 0; lx < cellW; lx++) {
                double u = (lx + 0.5) / (double)cellW;
                bool tri = false;
                if (dir == 0)      tri = (u <= v && u + v <= 1.0);       /* left */
                else if (dir == 1) tri = (u >= v && u + v <= 1.0);       /* upper */
                else if (dir == 2) tri = (u >= v && u + v >= 1.0);       /* right */
                else               tri = (u <= v && u + v >= 1.0);       /* lower */
                if (invert ? !tri : tri) plot(lx, ly);
            }
        }
        return true;
    }

    /* 7. Legacy Computing 1/8th lines & blocks (U+1FB70..U+1FB8B) */
    if (code >= 0x1FB70 && code <= 0x1FB75) { /* vertical 1/8 stripe 2..7 */
        int k = (int)(code - 0x1FB70) + 1;
        int x0 = (k * cellW) / 8;
        int x1 = ((k + 1) * cellW) / 8;
        if (x1 <= x0) x1 = x0 + 1;
        fill_rect(x0, 0, x1, ch);
        return true;
    }
    if (code >= 0x1FB76 && code <= 0x1FB7B) { /* horizontal 1/8 stripe 2..7 */
        int k = (int)(code - 0x1FB76) + 1;
        int y0 = (k * ch) / 8;
        int y1 = ((k + 1) * ch) / 8;
        if (y1 <= y0) y1 = y0 + 1;
        fill_rect(0, y0, cellW, y1);
        return true;
    }
    if (code >= 0x1FB7C && code <= 0x1FB81) { /* 1/8 edge combinations */
        int bw = (cellW + 4) / 8; if (bw < 1) bw = 1;
        int bh = (ch + 4) / 8;    if (bh < 1) bh = 1;
        if (code == 0x1FB7C || code == 0x1FB7D || code == 0x1FB80) fill_rect(0, 0, bw, ch);
        if (code == 0x1FB7E || code == 0x1FB7F || code == 0x1FB81) fill_rect(cellW - bw, 0, cellW, ch);
        if (code == 0x1FB7D || code == 0x1FB7E || code == 0x1FB80) fill_rect(0, 0, cellW, bh);
        if (code == 0x1FB7C || code == 0x1FB7F || code == 0x1FB81) fill_rect(0, ch - bh, cellW, ch);
        return true;
    }
    if (code >= 0x1FB82 && code <= 0x1FB86) { /* upper 2/8..7/8 blocks */
        static const int nums[5] = {2, 3, 5, 6, 7};
        int bh = (nums[code - 0x1FB82] * ch + 4) / 8;
        if (bh < 1) bh = 1;
        fill_rect(0, 0, cellW, bh);
        return true;
    }
    if (code >= 0x1FB87 && code <= 0x1FB8B) { /* right 2/8..7/8 blocks */
        static const int nums[5] = {2, 3, 5, 6, 7};
        int bw = (nums[code - 0x1FB87] * cellW + 4) / 8;
        if (bw < 1) bw = 1;
        fill_rect(cellW - bw, 0, cellW, ch);
        return true;
    }
    if (code == 0x1FB9A) { /* upper-and-lower triangular half block */
        for (int ly = 0; ly < ch; ly++) {
            double v = (ly + 0.5) / (double)ch;
            for (int lx = 0; lx < cellW; lx++) {
                double u = (lx + 0.5) / (double)cellW;
                bool top = (u >= v && u + v <= 1.0);
                bool bot = (u <= v && u + v >= 1.0);
                if (top || bot) plot(lx, ly);
            }
        }
        return true;
    }
    return false;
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
            RetroRGB fgc, bgc; cell_colors(cell, fgc, bgc);
            int px = cx * cw * rx, py = ry * ch;

            /* Underline (SGR 4): draw across the bottom of the cell for ALL
               cells, including spaces (e.g. champagne glass base in xmas.vt)
               and DEC scan-line characters (e.g. underlined eyes). */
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
            if (cell.code == ' ' || cell.code == 0) continue;

            /* Codepoints >= 0x100 are direct Unicode (DEC scan lines
               U+23BA-23BD, U+2500 box); 0x00-0xFF index the CP437 font.
               NOTE: the DEC scan lines (0x23BA-0x23BD) are BELOW 0x2500, so
               the threshold must be 0x100, not 0x2500, or they fall into the
               font branch and index far past the 256-entry font (segfault). */
            if (cell.code >= 0x100) {
                int cellW = cw * rx;
                if (cell.code != 0x23BA && cell.code != 0x23BB &&
                    cell.code != 0x23BC && cell.code != 0x23BD &&
                    cell.code != 0x2500) {
                    draw_unicode_block_glyph(c->pixels.data(), w, h, px, py,
                                             cellW, ch, cell.code, fgc);
                    continue;
                }
                /* DEC horizontal scan lines (ESC ( 0 bytes o/p/q/r/s ->
                   U+23BA, U+23BB, U+2500, U+23BC, U+23BD).
                   Real terminal fonts place the 5 scan levels inside the
                   glyph body band (~22%..74% of cell height, matching the
                   measured Windows Terminal positions 23/40/44/54/71%) rather
                   than flush against cell edges 0%/100%. This preserves the
                   open bullet-nose gap and sleek ~1.8:1 arch-to-shaft ratio. */
                int pctY;
                switch (cell.code) {
                    case 0x23BA: pctY = 22; break;    /* o: scan line 1 (top) */
                    case 0x23BB: pctY = 37; break;    /* p: scan line 3 (upper) */
                    case 0x2500: pctY = 47; break;    /* q: scan line 5 (middle) */
                    case 0x23BC: pctY = 58; break;    /* r: scan line 7 (lower) */
                    case 0x23BD: pctY = 74; break;    /* s: scan line 9 (bottom) */
                    default:     pctY = 47; break;
                }
                int T = c->scanLineThickness;
                if (T < 1) T = 1;
                if (T > ch) T = ch;
                int center = (pctY * (ch - 1) + 50) / 100;
                int y0 = center - (T - 1) / 2;
                if (y0 < 0) y0 = 0;
                int y1 = y0 + T - 1;
                if (y1 > ch - 1) { y1 = ch - 1; y0 = y1 - T + 1; if (y0 < 0) y0 = 0; }
                /* Two distinct character classes matching real terminals:
                   - U+2500 (box-drawing horizontal 'q'): ALWAYS 100% cell
                     width so it bridges smoothly across neighbours.
                   - U+23BA-23BD (scan lines o/p/r/s): ALWAYS short dashes
                     (scanLineDash%, default 45% = ~5px/11px in Windows
                     Terminal) on BOTH curves and straight rails. ASCII '-'
                     and '=' take the CP437 glyph branch above and are never
                     affected. */
                int dashPct = (cell.code == 0x2500) ? 100 : c->scanLineDash;
                if (dashPct < 5) dashPct = 5;
                if (dashPct > 100) dashPct = 100;
                int dashW = (cellW * dashPct) / 100;
                if (dashW < 1) dashW = 1;
                int x0;
                if (cell.code != 0x2500 && c->scanLineAlign == 1)
                    x0 = px;                        /* flush-left (Windows Terminal) */
                else
                    x0 = px + (cellW - dashW) / 2;  /* centred */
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

    /* Durdraw .dur: gzip-compressed OR plain uncompressed JSON with "DurMovie". */
    bool looksLikeDur = (hint == RETRO_FMT_DUR) ||
                        (hint == RETRO_FMT_AUTO && len >= 2 && data[0] == 0x1F && data[1] == 0x8B);
    if (!looksLikeDur && hint == RETRO_FMT_AUTO && len >= 16) {
        size_t i = 0;
        while (i < len && (data[i] == ' ' || data[i] == '\t' || data[i] == '\r' || data[i] == '\n')) i++;
        if (i < len && data[i] == '{') {
            size_t scan = (len - i < 128) ? (len - i) : 128;
            std::string hdr((const char*)(data + i), scan);
            if (hdr.find("\"DurMovie\"") != std::string::npos) looksLikeDur = true;
        }
    }
    if (looksLikeDur) {
        DurMovieData d;
        if (parse_dur(data, len, d)) {
            c->cols = d.cols;
            c->rows = d.rows;
            c->fontW = 8; c->fontH = 16;
            c->fps = d.fps;
            c->durFrames.clear();
            c->durFrameStart.clear();
            double accT = 0.0;
            double defaultDur = (d.fps > 0.0) ? (1.0 / d.fps) : (1.0 / 6.0);
            for (auto& f : d.frames) {
                c->durFrameStart.push_back(accT);
                accT += (f.delay > 0.0) ? f.delay : defaultDur;
                c->durFrames.push_back(std::move(f.cells));
            }
            c->durTotalTime = accT;
            c->streamT = 0.0;
            c->streamDur = accT;
            c->animated = !c->durFrames.empty() && c->durFrames.size() > 1;
            c->kind = RetroKind::Ans;
            c->format = RETRO_FMT_DUR;
            init_palette(c);
            if (!c->durFrames.empty()) {
                c->grid = c->durFrames[0];
                c->durFrame = 0;
                c->streamPos = 0;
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

        if (isAnim) {
            bool isVtStream = (hint == RETRO_FMT_VT) || stream_uses_scrolling(data, dataLen);
            ok = parse_ans_anim(c, data, dataLen, &sauce, isVtStream);
            if (ok) fix_anim_canvas(c);
        }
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
        else if (plen >= 5 && (path[plen - 5] == L'.') &&
                 (path[plen - 4] == L'c' || path[plen - 4] == L'C') &&
                 (path[plen - 3] == L'a' || path[plen - 3] == L'A') &&
                 (path[plen - 2] == L's' || path[plen - 2] == L'S') &&
                 (path[plen - 1] == L't' || path[plen - 1] == L'T'))
            hint = RETRO_FMT_CAST;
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
    if (a1 == 'c' && a2 == 'a' && a3 == 's' &&
        (char)tolower((unsigned char)dot[4]) == 't' && dot[5] == '\0')
        return RETRO_FMT_CAST;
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

    /* Durdraw: frame-based refresh honoring per-frame delay & movie framerate. */
    if (!c->durFrames.empty()) {
        c->streamT += delta_seconds;
        int n = (int)c->durFrames.size();
        if (c->durTotalTime <= 0.0 || c->streamT >= c->durTotalTime) {
            int f = n - 1;
            if (f < 0) f = 0;
            c->streamT = c->durTotalTime;
            if (f != c->durFrame) {
                c->grid = c->durFrames[f];
                c->durFrame = f;
                rasterize(c);
                c->dirty = true;
            }
            c->streamPos = (size_t)f;
            return 2; /* reached the end */
        }
        int f = 0;
        for (int i = n - 1; i >= 0; i--) {
            if (c->streamT >= c->durFrameStart[i]) { f = i; break; }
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

    /* Feed a chunk of the stream at the virtual baud rate (8N1 = bps/10 B/s)
       using fractional accumulation so low speeds and short ticks stay exact. */
    double bytesPerSec = (double)c->baudRate / 10.0;
    c->streamByteFrac += bytesPerSec * delta_seconds;
    size_t chunk = (size_t)c->streamByteFrac;
    if (chunk == 0) return 0;
    c->streamByteFrac -= (double)chunk;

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
    c->grid.assign((size_t)c->cols * c->rows, RetroCell{32, c->animDefFg, 0, 0});
    c->term = RetroTerm();
    c->term.decDouble = c->decDouble ? 1 : 0;
    c->term.defFg = c->animDefFg; c->term.defBg = 0;
    c->term.fg = c->term.defFg; c->term.bg = c->term.defBg;
    c->term.fixed = 1;
    c->term.utf8Mode = 1;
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
    /* Durdraw: time-proportional frame seek (honors per-frame variable delay). */
    if (!c->durFrames.empty()) {
        int n = (int)c->durFrames.size();
        int f = 0;
        double targetT = percent * c->durTotalTime;
        if (percent >= 1.0 - 1e-9) {
            f = n - 1;
            targetT = c->durTotalTime;
        } else if (percent <= 0.0) {
            f = 0;
            targetT = 0.0;
        } else {
            for (int i = n - 1; i >= 0; i--) {
                if (targetT >= c->durFrameStart[i]) { f = i; break; }
            }
        }
        if (f >= n) f = n - 1;
        if (f < 0) f = 0;
        c->grid = c->durFrames[f];
        c->durFrame = f;
        c->streamPos = (size_t)f;
        c->streamT = targetT;
        rasterize(c);
        c->dirty = true;
        return;
    }
    size_t target = (size_t)(percent * c->stream.size());
    bool isStartPreview = (target == 0);
    const uint8_t* sep = NULL;
    c->streamByteFrac = 0.0;
    /* For the very start, feed at least through the first frame separator
       (0x1A) so the first frame is visible rather than a blank screen. For a
       raw VT stream (no separators) show the first drawn content (like
       theattyr's line-by-line playback) instead of a blank first frame. */
    if (isStartPreview) {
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
                retro_ansi_feed(&c->term, c->grid, &c->cols, &c->rows,
                                c->stream.data() + s.pos, target - s.pos);
            }
            c->streamPos = (isStartPreview && !sep) ? 0 : target;
            rasterize(c);
            c->dirty = true;
            return;
        }
        /* No snapshots (empty stream) - fall through to the growable path. */
    }
    c->streamPos = 0;
    c->term = RetroTerm();
    c->term.decDouble = c->decDouble ? 1 : 0;
    c->term.defFg = c->animDefFg; c->term.defBg = 0;
    c->term.fg = c->term.defFg; c->term.bg = c->term.defBg;
    if (c->isFixedScreen) c->term.fixed = 1;
    /* Keep the locked canvas size (from fix_anim_canvas) so the canvas does
       not change during playback; pre-size the grid so feeding is safe. */
    c->grid.clear();
    if (c->fixedCols > 0 && c->fixedRows > 0) {
        c->cols = c->fixedCols;
        c->rows = c->fixedRows;
        c->grid.assign((size_t)c->cols * c->rows, RetroCell{32, c->animDefFg, 0, 0});
    }
    int gc = c->cols, gr = c->rows;
    retro_ansi_feed(&c->term, c->grid, &gc, &gr,
                    c->stream.data(), target);
    c->cols = c->cols > 0 ? c->cols : (gc > 0 ? gc : 80);
    if (c->fixedRows <= 0) c->rows = gr > 0 ? gr : c->rows;
    if (c->grid.size() < (size_t)c->cols * c->rows)
        c->grid.resize((size_t)c->cols * c->rows, RetroCell{32, c->animDefFg, 0});
    /* For a raw VT stream at percent==0 we pre-fed a small chunk so the first
       frame is visible while keeping the playhead at 0 (matching theattyr).
       For any mid-stream seek (percent > 0) or framed stream, keep streamPos
       at target so seeking actually stays at and resumes from the sought spot. */
    c->streamPos = (isStartPreview && !sep) ? 0 : target;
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
    if (!c->durFrames.empty()) {
        if (c->durTotalTime <= 0.0) return 1.0;
        double p = c->streamT / c->durTotalTime;
        if (p < 0.0) p = 0.0;
        if (p > 1.0) p = 1.0;
        return p;
    }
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
        c->streamT = (frame < (int)c->durFrameStart.size()) ? c->durFrameStart[frame] : 0.0;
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
    c->streamByteFrac = 0.0;
    c->term = RetroTerm();
    c->term.decDouble = c->decDouble ? 1 : 0;
    c->term.defFg = c->animDefFg; c->term.defBg = 0;
    c->term.fg = c->term.defFg; c->term.bg = c->term.defBg;
    if (c->isFixedScreen) c->term.fixed = 1;
    c->grid.clear();
    if (c->fixedCols > 0 && c->fixedRows > 0) {
        c->cols = c->fixedCols;
        c->rows = c->fixedRows;
        c->grid.assign((size_t)c->cols * c->rows, RetroCell{32, c->animDefFg, 0, 0});
    }
    int gc = c->cols, gr = c->rows;
    retro_ansi_feed(&c->term, c->grid, &gc, &gr,
                    c->stream.data(), target);
    c->cols = c->cols > 0 ? c->cols : (gc > 0 ? gc : 80);
    /* Grow to the actual fed height for VT streams (no SAUCE rows), but keep
       the locked canvas size when fix_anim_canvas was applied. */
    if (c->fixedRows <= 0 && gr > c->rows) c->rows = gr;
    if (c->rows < 1) c->rows = 1;
    if (c->grid.size() < (size_t)c->cols * c->rows)
        c->grid.resize((size_t)c->cols * c->rows, RetroCell{32, c->animDefFg, 0});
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
                /* Direct Unicode glyph: emit 2-, 3-, or 4-byte UTF-8. */
                char u[5];
                if (cell.code < 0x800) {
                    u[0] = (char)(0xC0 | (cell.code >> 6));
                    u[1] = (char)(0x80 | (cell.code & 0x3F));
                    u[2] = '\0';
                } else if (cell.code < 0x10000) {
                    u[0] = (char)(0xE0 | (cell.code >> 12));
                    u[1] = (char)(0x80 | ((cell.code >> 6) & 0x3F));
                    u[2] = (char)(0x80 | (cell.code & 0x3F));
                    u[3] = '\0';
                } else if (cell.code <= 0x10FFFF) {
                    u[0] = (char)(0xF0 | (cell.code >> 18));
                    u[1] = (char)(0x80 | ((cell.code >> 12) & 0x3F));
                    u[2] = (char)(0x80 | ((cell.code >> 6) & 0x3F));
                    u[3] = (char)(0x80 | (cell.code & 0x3F));
                    u[4] = '\0';
                } else {
                    u[0] = ' '; u[1] = '\0';
                }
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
    return c ? c->scanLineThickness : RETRO_GOLDEN_SCAN_THICKNESS;
}

void retro_set_scan_line_dash(RetroContext* c, int pct) {
    if (!c) return;
    /* pct = scan-line dash width as a percent of cell width for U+23BA-23BD
       (default 45 = Windows Terminal look; 100 = solid). Purely cosmetic. */
    if (pct < 5) pct = 5;
    if (pct > 100) pct = 100;
    if (c->scanLineDash != pct) {
        c->scanLineDash = pct;
        c->dirty = true;
    }
}

int retro_get_scan_line_dash(const RetroContext* c) {
    return c ? c->scanLineDash : RETRO_GOLDEN_SCAN_DASH;
}

void retro_set_scan_line_align(RetroContext* c, int mode) {
    /* 1 = flush-left (Windows Terminal, default), 0 = centred. Cosmetic. */
    if (mode != 0) mode = 1;
    if (!c || c->scanLineAlign == mode) return;
    c->scanLineAlign = mode;
    c->dirty = true;
}

int retro_get_scan_line_align(const RetroContext* c) {
    return c ? c->scanLineAlign : RETRO_GOLDEN_SCAN_ALIGN;
}
