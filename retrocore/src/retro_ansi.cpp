/*
 * retro_ansi.cpp - ANSI X3.64 terminal state machine.
 *
 * Shared by NFO (plain text), ANS (static + ANSImation) and CAST payloads.
 * Interpret the byte stream on a 2D character grid with a moving cursor,
 * exactly like a terminal (mirrors nfohex-tc's TERM emulator and iNFekt).
 *
 * The grid grows dynamically; wrapping is applied by the caller against the
 * canvas width (SAUCE width or auto).
 */
#include "retro_internal.h"
#include <cstring>
#include <cstdlib>

/* ------------------------------------------------------------------ */
/* Palette helpers                                                     */
/* ------------------------------------------------------------------ */

static int ansi_to_vga(uint8_t v) {
    /* ANSI SGR 0..7 order: black,red,green,yellow,blue,magenta,cyan,white
       VGA palette order:   0=black,1=blue,2=green,3=cyan,4=red,5=magenta,
       6=brown,7=lightgray.  We keep the grid's fg/bg in VGA palette index. */
    static const int map[8] = {0, 4, 2, 6, 1, 5, 3, 7};
    return map[v & 7];
}

/* ------------------------------------------------------------------ */
/* Grid write                                                          */
/* ------------------------------------------------------------------ */

static void grid_fill(RetroCell* c, uint8_t fg, uint8_t bg) {
    c->code = ' ';
    c->fg = fg;
    c->bg = bg;
    c->attr = 0;
}

static int grid_grow(std::vector<RetroCell>& grid, int* cols, int* rows,
                     int minCols, int minRows) {
    if (minCols <= *cols && minRows <= *rows) return 1;
    int nc = *cols < 1 ? 1 : *cols;
    int nr = *rows < 1 ? 1 : *rows;
    while (nc < minCols) nc *= 2;
    while (nr < minRows) nr *= 2;
    if (nc > 4096) nc = 4096;
    if (nr > 32768) nr = 32768;
    if (nc < *cols) nc = *cols;
    if (nr < *rows) nr = *rows;

    std::vector<RetroCell> ng((size_t)nr * nc);
    for (int r = 0; r < *rows; r++)
        for (int c = 0; c < *cols; c++)
            ng[(size_t)r * nc + c] = grid[(size_t)r * *cols + c];
    /* Default-fill the newly added cells with the default attrs (7/0). */
    for (size_t i = 0; i < ng.size(); i++) {
        if (ng[i].fg == 0 && ng[i].bg == 0 && ng[i].code == 0)
            grid_fill(&ng[i], 7, 0);
    }
    grid.swap(ng);
    *cols = nc;
    *rows = nr;
    return 1;
}

/* DEC special graphics (VT100 alt charset) -> glyph. Values >= 0x2500 are
   Unicode box/half-block characters (rendered directly); the DEC horizontal
   scan lines (o p q r s) map to the half-block heights U+23BA-23BD so the
   bullet's varying line heights survive rasterization. */
static uint32_t dec_graphics(uint8_t c) {
    switch (c) {
        case 0x60: return 0x04; /* diamond */
        case 0x61: return 0xB1; /* checkerboard */
        case 0x62: return 0x09;
        case 0x63: return 0x0C;
        case 0x64: return 0x0D;
        case 0x65: return 0x0A;
        case 0x66: return 0xF8; /* degree */
        case 0x67: return 0xF1; /* plus/minus */
        case 0x68: return 0x0A;
        case 0x69: return 0x0B;
        case 0x6A: return 0xD9; /* lower-right */
        case 0x6B: return 0xBF; /* lower-left */
        case 0x6C: return 0xDA; /* upper-left */
        case 0x6D: return 0xC0; /* upper-right */
        case 0x6E: return 0xC5; /* cross */
        case 0x6F: return 0x23BA; /* horizontal scan line 1 -> top half-block */
        case 0x70: return 0x23BB; /* horizontal scan line 3 -> upper half-block */
        case 0x71: return 0x2500; /* horizontal line -> center */
        case 0x72: return 0x23BC; /* horizontal scan line 7 -> lower half-block */
        case 0x73: return 0x23BD; /* horizontal scan line 9 -> bottom half-block */
        case 0x74: return 0xC3; /* tee down */
        case 0x75: return 0xB4; /* tee up */
        case 0x76: return 0xC1; /* tee right */
        case 0x77: return 0xC2; /* tee left */
        case 0x78: return 0xB3; /* vertical line */
        case 0x79: return 0xF3; /* <= (CP437 0xF3, was wrongly 0xEC infinity) */
        case 0x7A: return 0xF2; /* >= (CP437 0xF2, was wrongly 0xED phi) */
        case 0x7B: return 0xE3; /* pi */
        case 0x7C: return 0xD8; /* != (closest CP437 crossed-equals / tie, was wrongly 0xE2 Gamma) */
        case 0x7D: return 0x9C; /* pound */
        case 0x7E: return 0xFA; /* middle dot */
        default: return c;
    }
}

static void put_cell(RetroTerm* t, std::vector<RetroCell>& grid,
                     int* cols, int* rows, int x, int y, uint32_t code) {
    uint8_t activeCharset = t->gl ? t->g1 : t->g0;
    if (activeCharset == 1 && code < 0x80) code = dec_graphics((uint8_t)code);
    if (x < 0 || y < 0) return;
    if (t->fixed) {
        /* Fixed VT screen: the canvas is a terminal viewport that scrolls;
           never grow it. Writes outside the viewport are clipped. */
        if (y >= *rows || x >= *cols) return;
    } else if (y >= *rows || x >= *cols) {
        if (x >= 4096 || y >= 32768) return;
        grid_grow(grid, cols, rows, x + 1, y + 1);
    }
    RetroCell* c = &grid[(size_t)y * *cols + x];
    c->code = code;
    c->fg = t->fg;
    c->bg = t->bg;
    c->attr = t->attr;
    /* DEC line attribute for this row (double-width / double-height). */
    c->line = (y < (int)t->lineAttr.size()) ? t->lineAttr[y] : (uint8_t)RETRO_LINE_NORMAL;
}

/* ------------------------------------------------------------------ */
/* SGR                                                                */
/* ------------------------------------------------------------------ */

static void apply_sgr(RetroTerm* t, const int* p, int np) {
    for (int k = 0; k < np; k++) {
        int v = p[k];
        if (v == 0) {
            t->fg = t->defFg; t->bg = t->defBg; t->bold = 0; t->attr = 0;
        } else if (v == 1) {
            t->bold = 1;
            if (t->fg >= 8) t->fg = t->fg;  /* already bright */
            else t->fg = (uint8_t)(t->fg | 8);
        } else if (v == 22) {
            t->bold = 0;
            t->fg = (uint8_t)(t->fg & 7);
        } else if (v == 4) {
            t->attr = (uint8_t)(t->attr | RETRO_ATTR_UNDERLINE);
        } else if (v == 24) {
            t->attr = (uint8_t)(t->attr & ~RETRO_ATTR_UNDERLINE);
        } else if (v == 5) {
            t->attr = (uint8_t)(t->attr | RETRO_ATTR_BLINK);
        } else if (v == 25) {
            t->attr = (uint8_t)(t->attr & ~RETRO_ATTR_BLINK);
        } else if (v == 7) {
            t->attr = (uint8_t)(t->attr | RETRO_ATTR_REVERSE);
        } else if (v == 27) {
            t->attr = (uint8_t)(t->attr & ~RETRO_ATTR_REVERSE);
        } else if (v >= 30 && v <= 37) {
            int idx = ansi_to_vga((uint8_t)(v - 30));
            t->fg = (uint8_t)(idx | (t->bold ? 8 : 0));
        } else if (v >= 40 && v <= 47) {
            t->bg = (uint8_t)ansi_to_vga((uint8_t)(v - 40));
        } else if (v >= 90 && v <= 97) {
            int idx = ansi_to_vga((uint8_t)(v - 90));
            t->fg = (uint8_t)(idx | 8);
        } else if (v >= 100 && v <= 107) {
            t->bg = (uint8_t)(ansi_to_vga((uint8_t)(v - 100)) | 8);
        } else if (v == 38 && k + 2 < np && p[k + 1] == 5) {
            int n = p[k + 2];
            if (n >= 0 && n < 8) t->fg = (uint8_t)ansi_to_vga((uint8_t)n);
            else if (n >= 8 && n < 16) t->fg = (uint8_t)(ansi_to_vga((uint8_t)(n - 8)) | 8);
            else if (n >= 16 && n <= 255) t->fg = (uint8_t)n;
            k += 2;
        } else if (v == 48 && k + 2 < np && p[k + 1] == 5) {
            int n = p[k + 2];
            if (n >= 0 && n < 8) t->bg = (uint8_t)ansi_to_vga((uint8_t)n);
            else if (n >= 8 && n < 16) t->bg = (uint8_t)(ansi_to_vga((uint8_t)(n - 8)) | 8);
            else if (n >= 16 && n <= 255) t->bg = (uint8_t)n;
            k += 2;
        } else if (v == 39) {
            t->fg = t->defFg;
        } else if (v == 49) {
            t->bg = t->defBg;
        }
    }
}

/* ------------------------------------------------------------------ */
/* Erase                                                               */
/* ------------------------------------------------------------------ */

static void erase_range(RetroTerm* t, std::vector<RetroCell>& grid,
                        int cols, int rows, int r0, int c0, int r1, int c1) {
    if (grid.empty() || cols <= 0) return;
    for (int r = r0; r <= r1 && r < rows; r++)
        for (int c = (r == r0 ? c0 : 0); c < cols && (r < r1 || c <= c1); c++)
            grid_fill(&grid[(size_t)r * cols + c], t->defFg, t->defBg);
}

/* ------------------------------------------------------------------ */
/* Scrolling (within the DECSTBM scroll region)                        */
/* ------------------------------------------------------------------ */

/* Scroll the region [top..bot] up by one row: row top is lost, a blank row
   appears at bot. Used when the cursor linefeeds past the region bottom. */
static void scroll_region_up(RetroTerm* t, std::vector<RetroCell>& grid,
                             int cols, int top, int bot) {
    if (cols <= 0 || top < 0 || bot < top) return;
    for (int r = top; r < bot; r++)
        for (int c = 0; c < cols; c++)
            grid[(size_t)r * cols + c] = grid[(size_t)(r + 1) * cols + c];
    for (int c = 0; c < cols; c++)
        grid_fill(&grid[(size_t)bot * cols + c], t->defFg, t->defBg);
}

/* Scroll the region [top..bot] down by one row: a blank row appears at top,
   row bot is lost. Used by RI (ESC M) at the region top. */
static void scroll_region_down(RetroTerm* t, std::vector<RetroCell>& grid,
                               int cols, int top, int bot) {
    if (cols <= 0 || top < 0 || bot < top) return;
    for (int r = bot; r > top; r--)
        for (int c = 0; c < cols; c++)
            grid[(size_t)r * cols + c] = grid[(size_t)(r - 1) * cols + c];
    for (int c = 0; c < cols; c++)
        grid_fill(&grid[(size_t)top * cols + c], t->defFg, t->defBg);
}

/* Linefeed within the scroll region. At the region bottom it scrolls the
   region up instead of moving the cursor (classic VT100 behaviour). */
static void term_linefeed(RetroTerm* t, std::vector<RetroCell>& grid,
                          int cols, int rows) {
    /* Growable canvas (NFO/ANS static): linefeed ALWAYS advances the cursor,
       growing the canvas downward — this is how multi-row NFO/DIZ/ANS build
       up their full height. Clamping to the scroll region here (instead of
       advancing) pinned the cursor at the bottom so the canvas never grew
       past ~1 row, collapsing NFO/DIZ from e.g. 171 rows to 1. */
    if (!t->fixed) {
        t->cy++;
        return;
    }
    /* Fixed VT screen: only scroll the scroll region when the cursor is ON its
       bottom margin (cy == bot). When cy is outside/below the scroll region
       (e.g. drawing row 14 champagne bubbles while DECSTBM is 1..10 in
       xmas.vt), LF simply moves cy down within the screen without scrolling
       the scroll region. */
    int bot = t->scrollBot < rows ? t->scrollBot : rows - 1;
    if (t->cy == bot) {
        scroll_region_up(t, grid, cols, t->scrollTop, bot);
    } else if (t->cy + 1 < rows) {
        t->cy++;
    }
}

/* Reverse linefeed (RI, ESC M): move up, scrolling the region down ONLY when
   cursor is on the region's top margin (cy == top). */
static void term_reverse_lf(RetroTerm* t, std::vector<RetroCell>& grid,
                            int cols, int rows) {
    int top = t->scrollTop < 0 ? 0 : t->scrollTop;
    if (t->cy == top) {
        if (t->fixed) scroll_region_down(t, grid, cols, top,
                                         t->scrollBot < rows ? t->scrollBot : rows - 1);
    } else if (t->cy > 0) {
        t->cy--;
    }
}

/* ------------------------------------------------------------------ */
/* Feed                                                                */
/* ------------------------------------------------------------------ */

int retro_ansi_feed(RetroTerm* t, std::vector<RetroCell>& grid,
                    int* gridCols, int* gridRows,
                    const uint8_t* data, size_t len) {
    if (!t || !data) return 0;

    /* Carry any partial ESC/CSI sequence from the previous feed across, so a
       command split at a feed boundary (e.g. ESC[2;24 + H across two ticks of
       a streamed .vt) is not misparsed as literal text. */
    std::vector<uint8_t> buf;
    if (!t->pending.empty()) { buf = std::move(t->pending); }
    buf.insert(buf.end(), data, data + len);
    const uint8_t* p = buf.data();
    size_t n = buf.size();

    int hasCR = 0;
    for (size_t k = 0; k < n; k++) if (p[k] == 0x0D) { hasCR = 1; break; }

    size_t i = 0;
    while (i < n) {
        uint8_t b = p[i];

        /* CSI: ESC [ [private prefix] [params] [intermediates] final */
        if (b == 0x1B && i + 1 < n && p[i + 1] == '[') {
            int params[16];
            int np = 0, pv = 0, any = 0;
            int priv = 0;
            size_t j = i + 2;
            /* Private parameter prefix (?, >, =, <) precedes digits in ECMA-48
               (e.g. ESC[?4h, ESC[?5l, ESC[?6h, ESC[?25l). Parsing it before
               digits prevents leaking trailing 'l'/'h' onto the screen. */
            while (j < n && (p[j] == '?' || p[j] == '>' || p[j] == '=' || p[j] == '<')) {
                if (p[j] == '?') priv = 1;
                j++;
            }
            while (j < n && p[j] >= '0' && p[j] <= '9') {
                pv = pv * 10 + (p[j] - '0'); any = 1; j++;
            }
            while (j < n && p[j] == ';') {
                if (np < 16) params[np++] = pv;
                pv = 0; any = 0; j++;
                while (j < n && p[j] >= '0' && p[j] <= '9') {
                    pv = pv * 10 + (p[j] - '0'); any = 1; j++;
                }
            }
            /* Skip optional intermediate bytes (0x20..0x2F) before final byte. */
            while (j < n && p[j] >= 0x20 && p[j] <= 0x2F) j++;
            if (j >= n) { t->pending.assign(p + i, p + n); break; }
            uint8_t fin = p[j];

#define TPARAM(k, dflt) ((k) < np ? params[k] : ((k) == np ? (any ? pv : (dflt)) : (dflt)))

            if (fin == 'm') {
                int all[17]; int na = 0;
                for (int k = 0; k < np && na < 16; k++) all[na++] = params[k];
                if (na < 16) all[na++] = any ? pv : 0;
                if (np == 0 && !any) all[0] = 0;
                apply_sgr(t, all, na);
            }
            else if (fin == 'A') { int n = TPARAM(0,1); if (n < 1) n = 1; t->cy -= n; if (t->cy < 0) t->cy = 0; }
            else if (fin == 'B') { int n = TPARAM(0,1); if (n < 1) n = 1; t->cy += n; }
            else if (fin == 'C') { int n = TPARAM(0,1); if (n < 1) n = 1; t->cx += n; }
            else if (fin == 'D') { int n = TPARAM(0,1); if (n < 1) n = 1; t->cx -= n; if (t->cx < 0) t->cx = 0; }
            else if (fin == 'E') { int n = TPARAM(0,1); if (n < 1) n = 1; t->cy += n; t->cx = 0; }
            else if (fin == 'F') { int n = TPARAM(0,1); if (n < 1) n = 1; t->cy -= n; if (t->cy < 0) t->cy = 0; t->cx = 0; }
            else if (fin == 'G') { int n = TPARAM(0,1); if (n < 1) n = 1; t->cx = n - 1; if (t->cx < 0) t->cx = 0; }
            else if (fin == 'H' || fin == 'f') {
                int r = TPARAM(0,1); int c = TPARAM(1,1);
                if (r < 1) r = 1; if (c < 1) c = 1;
                /* Origin mode (DECOM): row is relative to the scroll-region top. */
                t->cy = (t->originMode ? t->scrollTop : 0) + (r - 1);
                t->cx = c - 1;
                if (t->cy < 0) t->cy = 0; if (t->cx < 0) t->cx = 0;
            }
            else if (fin == 'r' && !priv) {
                /* DECSTBM: set scroll region (1-based, inclusive). */
                int top = TPARAM(0,1); int bot = TPARAM(1, *gridRows);
                if (top < 1) top = 1;
                if (bot < 1) bot = *gridRows;
                if (bot > *gridRows) bot = *gridRows;
                if (top < bot) {
                    t->scrollTop = top - 1;
                    t->scrollBot = bot - 1;
                    /* Cursor homes (to origin if DECOM active). */
                    t->cy = t->originMode ? t->scrollTop : 0;
                    t->cx = 0;
                }
            }
            else if (fin == 'h' && priv) {
                int m = TPARAM(0,0);
                if (m == 6) { t->originMode = 1; t->cy = t->scrollTop; t->cx = 0; }
            }
            else if (fin == 'l' && priv) {
                int m = TPARAM(0,0);
                if (m == 6) { t->originMode = 0; t->cy = 0; t->cx = 0; }
            }
            else if (fin == 's') { t->saveCx = t->cx; t->saveCy = t->cy; }
            else if (fin == 'u') { t->cx = t->saveCx; t->cy = t->saveCy; }
            else if (fin == 'J') {
                int mode = TPARAM(0,0);
                if (mode == 2) erase_range(t, grid, *gridCols, *gridRows, 0, 0, *gridRows - 1, *gridCols - 1);
                else if (mode == 0) erase_range(t, grid, *gridCols, *gridRows, t->cy, t->cx, *gridRows - 1, *gridCols - 1);
                else if (mode == 1) erase_range(t, grid, *gridCols, *gridRows, 0, 0, t->cy, t->cx);
            }
            else if (fin == 'K') {
                int mode = TPARAM(0,0);
                if (t->cy >= 0 && t->cy < *gridRows) {
                    if (mode == 2) erase_range(t, grid, *gridCols, *gridRows, t->cy, 0, t->cy, *gridCols - 1);
                    else if (mode == 0) erase_range(t, grid, *gridCols, *gridRows, t->cy, t->cx, t->cy, *gridCols - 1);
                    else if (mode == 1) erase_range(t, grid, *gridCols, *gridRows, t->cy, 0, t->cy, t->cx);
                }
            }
#undef TPARAM
            i = j + 1;
            continue;
        }

        /* Charset designators: ESC ( X designates G0, ESC ) X designates G1
           ('0' = DEC special graphics, 'B'/'A'/... = ASCII). Active slot is
           selected by SI (0x0F -> G0) and SO (0x0E -> G1). */
        if (b == 0x1B) {
            size_t start = i;
            i++;
            if (i < n) {
                uint8_t nx = p[i];
                if (nx == '(' || nx == ')' || nx == '*' || nx == '+') {
                    i++;
                    if (i < n) {
                        uint8_t cs = (p[i] == '0') ? 1 : 0;
                        if (nx == '(') t->g0 = cs;
                        else if (nx == ')') t->g1 = cs;
                        i++;   /* consume the charset byte (B/0/A/...) */
                    } else {
                        t->pending.assign(p + start, p + n); /* ESC(x at end: carry */
                        break;
                    }
                } else {
                    /* Two-byte ESC sequences that act immediately. */
                    if (nx == 'M') {
                        /* RI - reverse index. */
                        term_reverse_lf(t, grid, *gridCols, *gridRows);
                    } else if (nx == 'D') {
                        /* IND - index (linefeed, scrolls at region bottom). */
                        term_linefeed(t, grid, *gridCols, *gridRows);
                    } else if (nx == 'E') {
                        /* NEL - next line (CR + LF). */
                        t->cx = 0;
                        term_linefeed(t, grid, *gridCols, *gridRows);
                    } else if (nx == '7') {
                        /* DECSC - save cursor. */
                        t->saveCx = t->cx; t->saveCy = t->cy;
                    } else if (nx == '8') {
                        /* DECRC - restore cursor. */
                        t->cx = t->saveCx; t->cy = t->saveCy;
                    } else if (nx == '#') {
                        /* DEC line attributes: ESC # <n> (3-byte sequence).
                           3=top half double-height, 4=bottom half double-height,
                           5=single-width, 6=double-width. These are a property
                           of the current ROW; consume the <n> byte so it is not
                           leaked as literal text. */
                        if (i + 1 < n) {
                            uint8_t attr = p[i + 1];
                            uint8_t mode = RETRO_LINE_NORMAL;
                            if (attr == '3') mode = RETRO_LINE_DH_TOP;
                            else if (attr == '4') mode = RETRO_LINE_DH_BOT;
                            else if (attr == '6') mode = RETRO_LINE_DW;
                            if ((int)t->lineAttr.size() <= t->cy)
                                t->lineAttr.resize(t->cy + 1, RETRO_LINE_NORMAL);
                            if (t->cy >= 0)
                                t->lineAttr[t->cy] = mode;
                            i++; /* consume the attribute byte */
                        } else {
                            t->pending.assign(p + start, p + n);
                            break;
                        }
                    }
                    i++; /* consume the sequence byte */
                }
            } else {
                t->pending.assign(p + start, p + n); /* lone ESC at end: carry */
                break;
            }
            continue;
        }

        if (b == 0x0D) { t->cx = 0; i++; continue; }
        if (b == 0x0A || b == 0x0B || b == 0x0C) { term_linefeed(t, grid, *gridCols, *gridRows); if (!hasCR) t->cx = 0; i++; continue; }
        if (b == 0x0E) { t->gl = 1; i++; continue; } /* SO: activate G1 */
        if (b == 0x0F) { t->gl = 0; i++; continue; } /* SI: activate G0 */
        if (b == 0x08) { if (t->cx > 0) t->cx--; i++; continue; }
        if (b == 0x09) { t->cx = (t->cx / 8 + 1) * 8; i++; continue; }
        if (b < 0x20) { i++; continue; }

        if (t->utf8Mode && b >= 0x80) {
            size_t seqLen = 0;
            uint32_t cp = 0;
            if ((b & 0xE0) == 0xC0)      seqLen = 2;
            else if ((b & 0xF0) == 0xE0) seqLen = 3;
            else if ((b & 0xF8) == 0xF0) seqLen = 4;
            if (seqLen >= 2) {
                if (i + seqLen > n) {
                    t->pending.assign(p + i, p + n);
                    break;
                }
                if (seqLen == 2) {
                    cp = ((uint32_t)(b & 0x1F) << 6) | (p[i + 1] & 0x3F);
                } else if (seqLen == 3) {
                    cp = ((uint32_t)(b & 0x0F) << 12) |
                         ((uint32_t)(p[i + 1] & 0x3F) << 6) |
                         (p[i + 2] & 0x3F);
                } else {
                    cp = ((uint32_t)(b & 0x07) << 18) |
                         ((uint32_t)(p[i + 1] & 0x3F) << 12) |
                         ((uint32_t)(p[i + 2] & 0x3F) << 6) |
                         (p[i + 3] & 0x3F);
                }
                uint32_t code = retro_unicode_to_cell_code(cp);
                put_cell(t, grid, gridCols, gridRows, t->cx, t->cy, code);
                t->cx++;
                i += seqLen;
                continue;
            }
        }

        put_cell(t, grid, gridCols, gridRows, t->cx, t->cy, b);
        /* Always advance 1 cell, matching theattyr/vt100 (which advances by
           Unicode width and ignores the DEC double-width line attribute).
           True DEC double rendering is done entirely at rasterize time, by
           drawing a double-width/height row's characters spread out 2 cells
           apart and scaled 2x -- so no cursor advance change is needed here
           and retroactively-applied line attributes (ESC # written after the
           text) still render correctly. */
        t->cx++;
        i++;
    }
    return 1;
}
