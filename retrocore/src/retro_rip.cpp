/* ------------------------------------------------------------------ */
/* RIPscrip rendering backend (self-contained engine).                  */
/*                                                                      */
/* This is RetroArtCore's OWN RIPscrip Level-0 renderer.  It is NOT a   */
/* link against RIPlib -- it is a from-scratch implementation that      */
/* follows the RIPscrip v1.54 protocol and reuses the algorithms that   */
/* the reference engines (RIPlib's drawing.c, RIPtermJS's BGI.js) have  */
/* proven correct: Bresenham lines with dash patterns, midpoint         */
/* circle/ellipse, Cohen-Sutherland clipping, scanline polygon fill,    */
/* span flood fill with border, de Casteljau cubic Bezier, 11 built-in  */
/* 8x8 fill patterns, COPY/XOR/OR/AND/NOT write modes, and the 16-entry */
/* EGA palette.                                                          */
/*                                                                      */
/* WHY NATIVE 640x350: RIPscrip's coordinate space is 640x350 (EGA      */
/* hi-res).  RIPtermJS renders into a 640x350 buffer and stretches to   */
/* 4:3 only on display; it does NOT scale individual point coords.      */
/* Matching that exactly keeps flood-fill borders and Bezier outlines   */
/* in the same pixel space the reference uses, so closed regions fill   */
/* correctly.  We stretch 350 -> 400 once, on output.                   */
/*                                                                      */
/* ISOLATION (critical): the existing cell-grid rasterizer (NFO/DIZ/    */
/* ANS/XB/VT/DUR) is untouched.  RIP is pixel-addressed, so parse_rip   */
/* renders the final 640x400 BGRA raster here and sets ctx->pixelsReady.*/
/* rasterize() sees that flag and returns immediately.  RIP is static   */
/* (animated=false), so the animation tick/seek machinery is not        */
/* engaged.  No other format sets pixelsReady, so the paths cannot      */
/* interfere.                                                           */
/* ------------------------------------------------------------------ */

#include "retro_core.h"
#include "retro_internal.h"
#include "retro_font.h"
#include "retro_rip_fonts.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cmath>
#include <vector>

namespace {

constexpr int kNatW = 640;          /* native RIPscrip coordinate width  */
constexpr int kNatH = 350;          /* native RIPscrip coordinate height */
constexpr int kOutW = 640;          /* output width (EGA 4:3)            */
constexpr int kOutH = 400;          /* output height (EGA 4:3)           */

inline void rgb565To888(uint16_t v, uint8_t out[3]) {
    out[0] = (uint8_t)((v >> 8) & 0xF8);   /* R */
    out[1] = (uint8_t)((v >> 3) & 0xFC);   /* G */
    out[2] = (uint8_t)((v << 3) & 0xF8);   /* B */
}

inline uint16_t rgb888To565(uint8_t r, uint8_t g, uint8_t b) {
    return (uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
}

/* ------------------------------------------------------------------ */
/* EGA default 16-color palette (RGB565), matching RIPlib / BGI.        */
/* ------------------------------------------------------------------ */
constexpr uint16_t kEgaPalette[16] = {
    0x0000, /* 0  black        */
    0x0015, /* 1  blue         */
    0x0540, /* 2  green        */
    0x0555, /* 3  cyan         */
    0xA800, /* 4  red          */
    0xA815, /* 5  magenta      */
    0xAAA0, /* 6  brown        */
    0xAD55, /* 7  light gray   */
    0x52AA, /* 8  dark gray    */
    0x52BF, /* 9  light blue   */
    0x57EA, /* 10 light green  */
    0x57FF, /* 11 light cyan   */
    0xFAAA, /* 12 light red    */
    0xFABF, /* 13 light magenta*/
    0xFFEA, /* 14 yellow       */
    0xFFFF, /* 15 white        */
};

/* EGA-64 palette: the 64 RGB values (as #rgb -> 8-bit) addressable by the
   Q (set all 16) and a (set one) palette-remap commands.  Each entry is a
   4-bit-per-channel #rgb triple that hex2rgb doubles to 8-bit.  Stored as
   RGB565 for the framebuffer path. */
constexpr uint8_t kEga64[64][3] = {
    {0x00,0x00,0x00},{0x00,0x00,0xAA},{0x00,0xAA,0x00},{0x00,0xAA,0xAA},
    {0xAA,0x00,0x00},{0xAA,0x00,0xAA},{0xAA,0xAA,0x00},{0xAA,0xAA,0xAA},
    {0x00,0x00,0x55},{0x00,0x00,0xFF},{0x00,0xAA,0x55},{0x00,0xAA,0xFF},
    {0xAA,0x00,0x55},{0xAA,0x00,0xFF},{0xAA,0xAA,0x55},{0xAA,0xAA,0xFF},
    {0x00,0x55,0x00},{0x00,0x55,0xAA},{0x00,0xFF,0x00},{0x00,0xFF,0xAA},
    {0xAA,0x55,0x00},{0xAA,0x55,0xAA},{0xAA,0xFF,0x00},{0xAA,0xFF,0xAA},
    {0x00,0x55,0x55},{0x00,0x55,0xFF},{0x00,0xFF,0x55},{0x00,0xFF,0xFF},
    {0xAA,0x55,0x55},{0xAA,0x55,0xFF},{0xAA,0xFF,0x55},{0xAA,0xFF,0xFF},
    {0x55,0x00,0x00},{0x55,0x00,0xAA},{0x55,0xAA,0x00},{0x55,0xAA,0xAA},
    {0xFF,0x00,0x00},{0xFF,0x00,0xAA},{0xFF,0xAA,0x00},{0xFF,0xAA,0xAA},
    {0x55,0x00,0x55},{0x55,0x00,0xFF},{0x55,0xAA,0x55},{0x55,0xAA,0xFF},
    {0xFF,0x00,0x55},{0xFF,0x00,0xFF},{0xFF,0xAA,0x55},{0xFF,0xAA,0xFF},
    {0x55,0x55,0x00},{0x55,0x55,0xAA},{0x55,0xFF,0x00},{0x55,0xFF,0xAA},
    {0xFF,0x55,0x00},{0xFF,0x55,0xAA},{0xFF,0xFF,0x00},{0xFF,0xFF,0xAA},
    {0x55,0x55,0x55},{0x55,0x55,0xFF},{0x55,0xFF,0x55},{0x55,0xFF,0xFF},
    {0xFF,0x55,0x55},{0xFF,0x55,0xFF},{0xFF,0xFF,0x55},{0xFF,0xFF,0xFF},
};

/* 11 built-in 8x8 fill patterns (1bpp, bit7 = leftmost pixel).         */
/* BGI fill patterns, indexed DIRECTLY by RIP_FILL_STYLE style number (0-12),
   matching RIPtermJS BGI.fill_patterns (setfillstyle indexes fill_patterns[style]).
   Bit (7-(x&7)) of row (y&7) set => foreground (fill.color); clear => bgcolor. */
constexpr uint8_t kFillPatterns[13][8] = {
    {0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00}, /* 0  EMPTY_FILL      */
    {0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF}, /* 1  SOLID_FILL      */
    {0xFF,0xFF,0x00,0x00,0xFF,0xFF,0x00,0x00}, /* 2  LINE_FILL       */
    {0x01,0x02,0x04,0x08,0x10,0x20,0x40,0x80}, /* 3  LTSLASH_FILL    */
    {0xE0,0xC1,0x83,0x07,0x0E,0x1C,0x38,0x70}, /* 4  SLASH_FILL      */
    {0xF0,0x78,0x3C,0x1E,0x0F,0x87,0xC3,0xE1}, /* 5  BKSLASH_FILL    */
    {0xA5,0xD2,0x69,0xB4,0x5A,0x2D,0x96,0x4B}, /* 6  LTBKSLASH_FILL  */
    {0xFF,0x88,0x88,0x88,0xFF,0x88,0x88,0x88}, /* 7  HATCH_FILL      */
    {0x81,0x42,0x24,0x18,0x18,0x24,0x42,0x81}, /* 8  XHATCH_FILL     */
    {0xCC,0x33,0xCC,0x33,0xCC,0x33,0xCC,0x33}, /* 9  INTERLEAVE_FILL */
    {0x80,0x00,0x08,0x00,0x80,0x00,0x08,0x00}, /* 10 WIDE_DOT_FILL   */
    {0x88,0x00,0x22,0x00,0x88,0x00,0x22,0x00}, /* 11 CLOSE_DOT_FILL  */
    {0xAA,0x55,0xAA,0x55,0xAA,0x55,0xAA,0x55}, /* 12 USER_FILL       */
};

/* Write modes. */
enum WriteMode { WM_COPY = 0, WM_XOR = 1, WM_OR = 2, WM_AND = 3, WM_NOT = 4 };

/* ------------------------------------------------------------------ */
/* Engine state.                                                        */
/* ------------------------------------------------------------------ */
struct RipEngine {
    uint8_t  fb[kNatW * kNatH];   /* indexed framebuffer (palette index 0-15) */
    uint16_t pal[16];             /* runtime palette (RGB565), remappable via Q/a */
    int      clipX0, clipY0, clipX1, clipY1;
    uint8_t  color;               /* draw/foreground color 0-15 */
    uint8_t  fillColor;           /* fill color 0-15 */
    uint8_t  bgColor;             /* background color 0-15 (pattern-OFF pixels) */
    uint8_t  fillPattern;         /* 0-12, indexed directly into kFillPatterns (12 = user) */
    uint8_t  userPattern[8];
    uint16_t linePattern;         /* 16-bit dash pattern */
    uint8_t  lineThick;           /* 1 or 3 */
    WriteMode writeMode;
    int      posX, posY;          /* current position (cp) */
    int      fontW, fontH;        /* text cell size */
    int      textFont;            /* 0 = default 8x8 bitmap; 1..10 = vector .CHR */
    int      textDir;             /* 0 = HORIZ_DIR, 1 = VERT_DIR */
    int      textScale;           /* charsize multiplier (>=1) */

    void reset() {
        memset(fb, 0, sizeof(fb));
        memcpy(pal, kEgaPalette, sizeof(pal));
        clipX0 = 0; clipY0 = 0; clipX1 = kNatW - 1; clipY1 = kNatH - 1;
        color = 15; fillColor = 15; fillPattern = 1; bgColor = 0;
        memset(userPattern, 0xFF, sizeof(userPattern));
        linePattern = 0xFFFF; lineThick = 1; writeMode = WM_COPY;
        posX = 0; posY = 0; fontW = 8; fontH = 8;
        textFont = 0; textDir = 0; textScale = 1;
    }
};

/* ------------------------------------------------------------------ */
/* Low-level pixel ops.                                                 */
/* ------------------------------------------------------------------ */
inline uint8_t applyWriteMode(uint8_t dst, uint8_t src, WriteMode wm) {
    switch (wm) {
    case WM_OR:  return (uint8_t)(dst | src);
    case WM_AND: return (uint8_t)(dst & src);
    case WM_XOR: return (uint8_t)(dst ^ src);
    case WM_NOT: return (uint8_t)(~dst);
    default:     return src;
    }
}

inline bool inClip(const RipEngine& e, int x, int y) {
    return x >= e.clipX0 && x <= e.clipX1 && y >= e.clipY0 && y <= e.clipY1;
}

inline void putPixel(RipEngine& e, int x, int y) {
    if (!inClip(e, x, y)) return;
    uint8_t* p = &e.fb[y * kNatW + x];
    *p = applyWriteMode(*p, e.color, e.writeMode);
}

/* Fill a horizontal span honoring fill pattern + write mode. */
void fillSpan(RipEngine& e, int x, int y, int len) {
    if (len <= 0 || y < e.clipY0 || y > e.clipY1) return;
    int x0 = x, x1 = x + len - 1;
    if (x0 < e.clipX0) x0 = e.clipX0;
    if (x1 > e.clipX1) x1 = e.clipX1;
    if (x0 > x1) return;
    uint8_t* row = &e.fb[y * kNatW];
    /* Match RIPtermJS ff_putpixel: pattern-ON => fill.color, OFF => bgcolor.
       Pattern is indexed directly by style (0-12); style 1 (SOLID) is all-ON. */
    const uint8_t* pat = (e.fillPattern <= 12)
        ? (e.fillPattern == 12 ? e.userPattern : kFillPatterns[e.fillPattern])
        : kFillPatterns[1];
    uint8_t patRow = pat[y & 7];
    for (int px = x0; px <= x1; px++) {
        uint8_t c = (patRow & (0x80 >> (px & 7))) ? e.fillColor : e.bgColor;
        row[px] = applyWriteMode(row[px], c, e.writeMode);
    }
}

/* ------------------------------------------------------------------ */
/* Lines (Cohen-Sutherland clip + Bresenham with dash).                 */
/* ------------------------------------------------------------------ */
enum { OC_LEFT = 1, OC_RIGHT = 2, OC_TOP = 4, OC_BOTTOM = 8 };
inline int outcode(const RipEngine& e, int x, int y) {
    int c = 0;
    if (x < e.clipX0) c |= OC_LEFT; else if (x > e.clipX1) c |= OC_RIGHT;
    if (y < e.clipY0) c |= OC_TOP;  else if (y > e.clipY1) c |= OC_BOTTOM;
    return c;
}
bool clipLine(const RipEngine& e, int& x0, int& y0, int& x1, int& y1) {
    int oc0 = outcode(e, x0, y0), oc1 = outcode(e, x1, y1);
    for (;;) {
        if ((oc0 | oc1) == 0) return true;
        if ((oc0 & oc1) != 0) return false;
        int ocOut = oc0 ? oc0 : oc1;
        int dx = x1 - x0, dy = y1 - y0;
        int x, y;
        if (ocOut & OC_TOP)        { x = x0 + (int)((int64_t)dx * (e.clipY0 - y0) / dy); y = e.clipY0; }
        else if (ocOut & OC_BOTTOM){ x = x0 + (int)((int64_t)dx * (e.clipY1 - y0) / dy); y = e.clipY1; }
        else if (ocOut & OC_RIGHT) { y = y0 + (int)((int64_t)dy * (e.clipX1 - x0) / dx); x = e.clipX1; }
        else                       { y = y0 + (int)((int64_t)dy * (e.clipX0 - x0) / dx); x = e.clipX0; }
        if (ocOut == oc0) { x0 = x; y0 = y; oc0 = outcode(e, x0, y0); }
        else              { x1 = x; y1 = y; oc1 = outcode(e, x1, y1); }
    }
}

/* Core Bresenham line (single-pixel spine), matching RIPtermJS line_bresenham.
   We do NOT Cohen-Sutherland clip the segment: clipping can drop connecting
   pixels at the viewport edge and open a closed shape, letting flood fill leak.
   RIPtermJS draws the full line and relies on per-pixel bounds checks.
   phase offsets the 16-bit dash pattern so parallel thick-line passes stay
   phase-aligned to the parent line. */
static void bresLine(RipEngine& e, int x0, int y0, int x1, int y1, int phase) {
    int dx = abs(x1 - x0), dy = abs(y1 - y0);
    int xi1, xi2, yi1, yi2, den, num, numadd, numpixels;
    if (x1 >= x0) { xi1 = xi2 = 1; } else { xi1 = xi2 = -1; }
    if (y1 >= y0) { yi1 = yi2 = 1; } else { yi1 = yi2 = -1; }
    if (dx >= dy) {
        xi1 = yi2 = 0;
        den = dx; num = dx >> 1; numadd = dy; numpixels = dx;
    } else {
        xi2 = yi1 = 0;
        den = dy; num = dy >> 1; numadd = dx; numpixels = dy;
    }
    int x = x0, y = y0;
    for (int c = 0; c <= numpixels; c++) {
        if ((e.linePattern >> ((c + phase) % 16)) & 1) {
            putPixel(e, x, y);
        }
        num += numadd;
        if (num >= den) { num -= den; x += xi1; y += yi1; }
        x += xi2; y += yi2;
    }
}

/* BGI octant (1-8) of a direction vector, matching RIPtermJS octant().
   Screen coords: +y is down, so a line to the lower-right has dy=y2-y1>0. */
static inline int bgiOctant(int x, int y) {
    return (x >= 0) ? ( (y > 0) ? (( x >= y) ? 1 : 2) : (( x >= -y) ? 8 : 7) )
                    : ( (y >= 0) ? ((-x > y) ? 4 : 3) : ((-x >= -y) ? 5 : 6) );
}

void drawLine(RipEngine& e, int x0, int y0, int x1, int y1) {
    /* Match RIPtermJS _line(): a thin line is one Bresenham spine; a thick
       (width-3) line is the spine plus two parallel passes offset +/-1 along
       the axis perpendicular to the line's octant (NOT a plus-shaped stamp).
       The cross-stamp previously leaked extra pixels that broke outlines. */
    if (e.lineThick >= 3) {
        int oct = bgiOctant(x1 - x0, y1 - y0);
        if (oct == 1 || oct == 4 || oct == 5 || oct == 8) {
            bresLine(e, x0, y0, x1, y1, 0);
            bresLine(e, x0, y0 - 1, x1, y1 - 1, 0);
            bresLine(e, x0, y0 + 1, x1, y1 + 1, 0);
        } else {
            bresLine(e, x0, y0, x1, y1, 0);
            bresLine(e, x0 - 1, y0, x1 - 1, y1, 0);
            bresLine(e, x0 + 1, y0, x1 + 1, y1, 0);
        }
        return;
    }
    bresLine(e, x0, y0, x1, y1, 0);
}

void drawPolyline(RipEngine& e, const int* pts, int n) {
    for (int i = 0; i + 1 < n; i++)
        drawLine(e, pts[i*2], pts[i*2+1], pts[(i+1)*2], pts[(i+1)*2+1]);
}

/* ------------------------------------------------------------------ */
/* Rectangles / bars.                                                   */
/* ------------------------------------------------------------------ */
void drawRect(RipEngine& e, int x, int y, int w, int h, bool fill) {
    if (w <= 0 || h <= 0) return;
    if (fill) { for (int r = 0; r < h; r++) fillSpan(e, x, y + r, w); }
    else {
        drawLine(e, x, y, x + w - 1, y);
        drawLine(e, x, y + h - 1, x + w - 1, y + h - 1);
        drawLine(e, x, y, x, y + h - 1);
        drawLine(e, x + w - 1, y, x + w - 1, y + h - 1);
    }
}

/* ------------------------------------------------------------------ */
/* Midpoint circle / ellipse.                                           */
/* ------------------------------------------------------------------ */
void drawCircle(RipEngine& e, int cx, int cy, int r, bool fill) {
    if (r <= 0) return;
    int x = r, y = 0, d = 1 - r;
    while (x >= y) {
        if (fill) {
            fillSpan(e, cx - x, cy + y, 2 * x + 1);
            fillSpan(e, cx - x, cy - y, 2 * x + 1);
            fillSpan(e, cx - y, cy + x, 2 * y + 1);
            fillSpan(e, cx - y, cy - x, 2 * y + 1);
        } else {
            putPixel(e, cx + x, cy + y); putPixel(e, cx - x, cy + y);
            putPixel(e, cx + x, cy - y); putPixel(e, cx - x, cy - y);
            putPixel(e, cx + y, cy + x); putPixel(e, cx - y, cy + x);
            putPixel(e, cx + y, cy - x); putPixel(e, cx - y, cy - x);
        }
        y++;
        if (d < 0) d += 2 * y + 1;
        else { x--; d += 2 * (y - x) + 1; }
    }
}

void drawEllipse(RipEngine& e, int cx, int cy, int rx, int ry, bool fill) {
    if (rx <= 0 || ry <= 0) return;
    /* Region 1 */
    int x = rx, y = 0;
    int64_t rx2 = (int64_t)rx * rx, ry2 = (int64_t)ry * ry;
    int64_t dx = 0, dy = 2 * rx2 * ry;
    int64_t d = ry2 - rx2 * ry + rx2 / 4;
    while (dx < dy) {
        if (fill) {
            fillSpan(e, cx - x, cy + y, 2 * x + 1);
            fillSpan(e, cx - x, cy - y, 2 * x + 1);
        } else {
            putPixel(e, cx + x, cy + y); putPixel(e, cx - x, cy + y);
            putPixel(e, cx + x, cy - y); putPixel(e, cx - x, cy - y);
        }
        y++; dx += 2 * ry2;
        if (d < 0) d += ry2 + dx;
        else { x--; dy -= 2 * rx2; d += ry2 + dx - dy; }
    }
    /* Region 2 */
    int64_t d2 = ry2 * (x * x + x) + rx2 * (y * y - 2 * y + 1) - rx2 * ry2;
    while (x >= 0) {
        if (!fill) {
            putPixel(e, cx + x, cy + y); putPixel(e, cx - x, cy + y);
            putPixel(e, cx + x, cy - y); putPixel(e, cx - x, cy - y);
        } else {
            fillSpan(e, cx - x, cy + y, 2 * x + 1);
            fillSpan(e, cx - x, cy - y, 2 * x + 1);
        }
        x--; dy -= 2 * rx2;
        if (d2 > 0) d2 += rx2 - dy;
        else { y++; dx += 2 * ry2; d2 += rx2 - dy + dx; }
    }
}

/* ------------------------------------------------------------------ */
/* Scanline polygon fill + outline (handles convex and concave).        */
/* ------------------------------------------------------------------ */
void drawPolygon(RipEngine& e, const int* pts, int n, bool fill) {
    if (n < 3) return;
    if (!fill) {
        drawPolyline(e, pts, n);
        drawLine(e, pts[(n-1)*2], pts[(n-1)*2+1], pts[0], pts[1]);
        return;
    }
    int yMin = pts[1], yMax = pts[1];
    for (int i = 1; i < n; i++) {
        int y = pts[i*2+1];
        if (y < yMin) yMin = y;
        if (y > yMax) yMax = y;
    }
    if (yMin < e.clipY0) yMin = e.clipY0;
    if (yMax > e.clipY1) yMax = e.clipY1;
    if (yMin > yMax) return;
    /* Faithful port of RIPtermJS _fillpoly: store FLOAT x-nodes, then fill
       ceil(left)..floor(right).  Edge-crossing test uses half-open
       (ty<=y && other>y) so a vertex on the scanline is counted once.  The
       ceil/floor (vs my old floor/floor) is the off-by-one that was letting
       fills overwrite the outline and leak. */
    std::vector<double> xnode(n);
    for (int y = yMin; y <= yMax; y++) {
        int num = 0;
        int j = n - 1;
        for (int i = 0; i < n; i++) {
            double tx1 = pts[j*2],   ty1 = pts[j*2+1];
            double tx2 = pts[i*2],   ty2 = pts[i*2+1];
            if ((ty2 <= y && ty1 > y) || (ty1 <= y && ty2 > y)) {
                double xval = (ty1 == ty2)
                    ? tx2
                    : (y - ty2) / (ty1 - ty2) * (tx1 - tx2) + tx2;
                xnode[num++] = xval;
            }
            j = i;
        }
        for (int a = 1; a < num; a++) {   /* insertion sort */
            double key = xnode[a]; int b = a - 1;
            while (b >= 0 && xnode[b] > key) { xnode[b+1] = xnode[b]; b--; }
            xnode[b+1] = key;
        }
        for (int k = 0; k + 1 < num; k += 2) {
            int xl = (int)ceil(xnode[k]);
            int xr = (int)floor(xnode[k+1]);
            if (xl < e.clipX0) xl = e.clipX0;
            if (xr > e.clipX1) xr = e.clipX1;
            if (xl <= xr) fillSpan(e, xl, y, xr - xl + 1);
        }
    }
}

/* ------------------------------------------------------------------ */
/* Span flood fill (border color) with pattern second-pass.             */
/* ------------------------------------------------------------------ */
/* Span flood fill, matching RIPtermJS _floodfill exactly.
   Fills the connected region of `fillIdx` starting at (x,y), stopping ONLY
   at `borderIdx` pixels (never at fill-colored pixels -- RIPtermJS only
   tests the border).  A visited-mark (fillpixels) prevents reprocessing.
   A second pass applies the fill pattern over the marked region. */
void floodFill(RipEngine& e, int x, int y, uint8_t borderIdx, uint8_t fillIdx) {
    if (!inClip(e, x, y)) return;
    if (e.fb[y * kNatW + x] == borderIdx) return;   /* RIPtermJS: only border check */
    if (fillIdx == borderIdx) return;               /* degenerate: filling w/ border color */
    /* 8-connected span flood fill.  We deliberately use 8-connectivity (not
       4 like the naive BGI port) so that a single-pixel diagonal gap in an
       outline cannot let the fill leak into the surrounding background.
       A visited-mark prevents reprocessing; pattern applied in a 2nd pass. */
    std::vector<uint8_t> mark(kNatW * kNatH, 0);    /* visited mask */
    std::vector<std::pair<int,int>> stack;
    stack.push_back({x, y});
    int dirtyY0 = y, dirtyY1 = y;
    while (!stack.empty()) {
        auto [sx, sy] = stack.back(); stack.pop_back();
        if (sx < e.clipX0 || sx > e.clipX1 || sy < e.clipY0 || sy > e.clipY1) continue;
        if (e.fb[sy * kNatW + sx] == borderIdx) continue;
        if (mark[sy * kNatW + sx]) continue;
        if (sy < dirtyY0) dirtyY0 = sy;
        if (sy > dirtyY1) dirtyY1 = sy;
        /* scan to leftmost/rightmost non-border pixel on this row */
        int x1 = sx;
        while (x1 > e.clipX0 && e.fb[sy*kNatW + x1 - 1] != borderIdx) x1--;
        int x2 = sx + 1;
        while (x2 <= e.clipX1 && e.fb[sy*kNatW + x2] != borderIdx) x2++;
        x2--;   /* x2 is now the rightmost non-border pixel */
        bool spanUp = false, spanDown = false;
        for (int px = x1; px <= x2; px++) {
            e.fb[sy * kNatW + px] = fillIdx;
            mark[sy * kNatW + px] = 1;
            /* RIPtermJS edge guard: don't flood up/down along viewport edges
               (prevents a fill from leaking around the outside of a shape that
               touches the screen border). */
            if (px <= 0 || px >= kNatW - 1) continue;
            /* Match RIPtermJS _floodfill exactly: scan the up/down row, seeding
               a new span when the pixel is non-border & unvisited, and resetting
               the "started" flag when a border pixel is hit. */
            if (sy > 0) {
                if (!spanUp && (e.fb[(sy-1)*kNatW + px] != borderIdx) && !mark[(sy-1)*kNatW + px]) {
                    stack.push_back({px, sy-1}); spanUp = true;
                } else if (spanUp && (e.fb[(sy-1)*kNatW + px] == borderIdx)) {
                    spanUp = false;
                }
            }
            if (sy < kNatH - 1) {
                if (!spanDown && (e.fb[(sy+1)*kNatW + px] != borderIdx) && !mark[(sy+1)*kNatW + px]) {
                    stack.push_back({px, sy+1}); spanDown = true;
                } else if (spanDown && (e.fb[(sy+1)*kNatW + px] == borderIdx)) {
                    spanDown = false;
                }
            }
        }
    }
    /* Second pass: apply the fill pattern over the marked region.
   Matches RIPtermJS ff_putpixel: pattern-ON => fill.color (already painted in
   pass 1), pattern-OFF => bgcolor.  SOLID_FILL (style 1) is all-ON, so no-op. */
    if (e.fillPattern != 1) {
        const uint8_t* pat = (e.fillPattern <= 12)
            ? (e.fillPattern == 12 ? e.userPattern : kFillPatterns[e.fillPattern])
            : kFillPatterns[1];
        if (pat) {
            for (int py = dirtyY0; py <= dirtyY1; py++) {
                uint8_t patRow = pat[py & 7];
                for (int px = e.clipX0; px <= e.clipX1; px++) {
                    if (mark[py * kNatW + px]) {
                        if (!(patRow & (0x80 >> (px & 7))))
                            e.fb[py * kNatW + px] = e.bgColor;
                        mark[py * kNatW + px] = 0;
                    }
                }
            }
        }
    }
}

/* ------------------------------------------------------------------ */
/* Cubic Bezier -> polyline.  Matches RIPtermJS _drawbezier exactly:     */
/*   - adaptive segment count = perimeter/10 clamped to [5,500] when the */
/*     RIP-supplied count is < 1 (RSKETCH.EXE algorithm),                */
/*   - Bernstein polynomial evaluated with floor() (no rounding),        */
/*   - endpoint excluded from the loop (t<1), then closed to P3.         */
/* ------------------------------------------------------------------ */
void drawBezier(RipEngine& e, int x0, int y0, int x1, int y1,
                int x2, int y2, int x3, int y3, int cnt) {
    int segments = cnt;
    if (segments < 1) {
        double d01 = sqrt((double)((x1-x0)*(x1-x0) + (y1-y0)*(y1-y0)));
        double d12 = sqrt((double)((x2-x1)*(x2-x1) + (y2-y1)*(y2-y1)));
        double d23 = sqrt((double)((x3-x2)*(x3-x2) + (y3-y2)*(y3-y2)));
        segments = (int)((d01 + d12 + d23) / 10.0);
        if (segments < 5) segments = 5;
        if (segments > 500) segments = 500;
    }
    double step = 1.0 / (double)segments;
    int xp = x0, yp = y0;
    for (double t = step; t < 1.0; t += step) {
        double t1 = 1.0 - t;
        int xn = (int)floor(t1*t1*t1*x0 + 3.0*t*t1*t1*x1 + 3.0*t*t*t1*x2 + t*t*t*x3);
        int yn = (int)floor(t1*t1*t1*y0 + 3.0*t*t1*t1*y1 + 3.0*t*t*t1*y2 + t*t*t*y3);
        drawLine(e, xp, yp, xn, yn);
        xp = xn; yp = yn;
    }
    drawLine(e, xp, yp, x3, y3);   /* close to endpoint (RIPtermJS line includes both ends) */
}

/* ------------------------------------------------------------------ */
/* Text (8x8, from the top half of retrocore's embedded CP437 8x16).   */
/* ------------------------------------------------------------------ */
void drawChar(RipEngine& e, int x, int y, uint8_t ch) {
    const uint8_t* glyph = retro_font_cp437_8x16 + (size_t)ch * 16;
    for (int row = 0; row < 8; row++) {
        uint8_t bits = glyph[row];
        for (int col = 0; col < 8; col++) {
            if (bits & (0x80 >> col)) putPixel(e, x + col, y + row);
        }
    }
}

/* ---- RIPscrip text: bitmap (font 0) + vector .CHR (fonts 1-10) ----
   Matches RIPtermJS: default font 0 = 8x8 bitmap scaled by textScale
   (each glyph pixel -> scale x scale block).  Fonts 1-10 are Borland
   vector fonts rendered as move/draw strokes from the baseline. */
static void drawBitmapCharScaled(RipEngine& e, int x0, int y0, uint8_t ch) {
    int scale = e.textScale < 1 ? 1 : e.textScale;
    const uint8_t* glyph = kRipBitmap8x8 + (size_t)ch * 8;
    for (int row = 0; row < 8; row++) {
        uint8_t bits = glyph[row];
        for (int col = 0; col < 8; col++) {
            if (bits & (0x80 >> col)) {
                for (int sy = 0; sy < scale; sy++)
                    for (int sx = 0; sx < scale; sx++)
                        putPixel(e, x0 + col * scale + sx, y0 + row * scale + sy);
            }
        }
    }
}

/* Find a vector font descriptor by BGI font id (1..10).
   kRipVectorFonts is emitted in ascending font-id order (TRIP=1 .. BOLD=10). */
static const RipChrFont* findVectorFont(int id) {
    if (id < 1 || id > 10) return nullptr;
    size_t n = sizeof(kRipVectorFonts) / sizeof(kRipVectorFonts[0]);
    if ((size_t)(id - 1) >= n) return nullptr;
    return &kRipVectorFonts[id - 1];
}

/* BGI font scale table: charsize (1-10) indexes into this for the actual
   stroke multiplier, matching RIPtermJS BGI.fontScales. */
static const double kFontScales[11] = { 1.0, 0.6, 2.0/3.0, 0.75, 1.0, 4.0/3.0, 5.0/3.0, 2.0, 2.5, 3.0, 4.0 };

static int drawVectorChar(RipEngine& e, int x0, int y0, uint8_t ch,
                          const RipChrFont& f) {
    int scale = e.textScale < 1 ? 1 : e.textScale;
    double actualScale = (scale < 11) ? kFontScales[scale] : 1.0;
    if (ch < f.firstchar || ch >= (uint8_t)(f.firstchar + f.numchars))
        return 0;
    int ci = ch - f.firstchar;
    const uint8_t* def = f.defdata + f.offsets[ci];
    int cx = x0, cy = y0;
    const uint8_t* p = def;
    for (;;) {
        uint8_t xb = p[0], yb = p[1];
        if ((xb & 0x80) == 0 && (yb & 0x80) == 0) break;  /* end of char */
        int dx = (xb & 0x40) ? -((~xb) & 0x3F) : (xb & 0x3F);
        int dy = (yb & 0x40) ? -((~yb) & 0x3F) : (yb & 0x3F);
        dx = (int)(dx * actualScale);
        dy = (int)(dy * actualScale);
        int nx, ny;
        if (e.textDir == 0) { nx = x0 + dx; ny = y0 - dy; }
        else { nx = x0 - dy; ny = y0 - dx; }
        bool isMove = (xb & 0x80) && !(yb & 0x80);
        bool isDraw = (xb & 0x80) && (yb & 0x80);
        if (isMove) { cx = nx; cy = ny; }
        else if (isDraw) { drawLine(e, cx, cy, nx, ny); cx = nx; cy = ny; }
        p += 2;
    }
    /* advance = per-char width (font units) * actualScale */
    return (int)(f.widths ? f.widths[ci] * actualScale : 0);
}

void drawRipText(RipEngine& e, int x, int y, const std::string& s) {
    /* Render text at (x,y) honoring the current font/scale/direction.
       No automatic word-wrap: RIPtermJS renders '@' text directly (the
       wrapping seen in some RIPs comes from explicit \r or a 'w' text
       window, not from the text primitive itself). */
    int scale = e.textScale < 1 ? 1 : e.textScale;
    bool vector = (e.textFont != 0) && findVectorFont(e.textFont) != nullptr;
    int cx = x;
    int lineY = y;
    for (char c : s) {
        if (c == '\r' || c == '\n') { lineY += 8 * scale; cx = x; continue; }
        if (vector) {
            const RipChrFont* f = findVectorFont(e.textFont);
            cx += drawVectorChar(e, cx, lineY, (uint8_t)c, *f);
        } else {
            drawBitmapCharScaled(e, cx, lineY, (uint8_t)c);
            if (e.textDir == 0) cx += 8 * scale;
        }
    }
    e.posX = cx; e.posY = lineY;
}

void drawText(RipEngine& e, int x, int y, const std::string& s) {
    /* Legacy 8x16 bitmap text (kept for non-RIP / fallback). */
    int cx = x;
    for (char ch : s) { drawChar(e, cx, y, (uint8_t)ch); cx += e.fontW; }
    e.posX = cx; e.posY = y;
}

/* ------------------------------------------------------------------ */
/* Base-36 mega2 decoder + parser.                                      */
/* ------------------------------------------------------------------ */
inline int mega2(const char* s) {
    int v = 0;
    for (int i = 0; i < 2; i++) {
        char c = s[i];
        int d;
        if (c >= '0' && c <= '9') d = c - '0';
        else if (c >= 'A' && c <= 'Z') d = c - 'A' + 10;
        else if (c >= 'a' && c <= 'z') d = c - 'a' + 10;
        else d = 0;
        v = v * 36 + d;
    }
    return v;
}

/* Circle-family radius aspect correction (BGI 372/480). */
inline int aspectR(int r) { return (int)((int64_t)r * 372 / 480); }

/* Execute one Level-0 command token (after the leading '!').           */
void execCommand(RipEngine& e, const char* tok, size_t len) {
    if (len == 0) return;
    size_t i = 0;
    /* optional leading level digit(s): '1'..'9' prefix = Level N.  Level-0
       commands have no digit prefix.  We implement Level 0 fully plus the
       palette-remap commands (Q, a) that appear at Level 1 as '1Q'/'1a';
       all other higher-level commands (buttons, icons, mouse) are skipped. */
    char cmd = tok[0];
    const char* p = tok + 1;
    size_t rem = len - 1;
    if (tok[0] >= '1' && tok[0] <= '9') {   /* Level-N prefix */
        if (len < 2) return;
        cmd = tok[1];
        p = tok + 2;
        rem = len - 2;
        if (cmd != 'Q' && cmd != 'a') return;   /* skip non-palette Level-N */
    }
    auto need = [&](size_t n) { return rem >= n; };

    switch (cmd) {
    case '*': /* reset windows -> clear to bg (0), full viewport */
        e.reset();
        break;
    case 'c': if (need(2)) e.color = (uint8_t)(mega2(p) & 15); break;
    case 'Q': { /* set entire palette (16 EGA-64 entries) */
        if (need(32)) {
            for (int i = 0; i < 16; i++) {
                int idx = mega2(p + i*2) & 63;
                uint8_t r = kEga64[idx][0], g = kEga64[idx][1], b = kEga64[idx][2];
                e.pal[i] = rgb888To565(r, g, b);
            }
        }
        break;
    }
    case 'a': { /* set one palette entry: colorNum, ega64 index */
        if (need(4)) {
            int cn = mega2(p) & 15;
            int idx = mega2(p+2) & 63;
            uint8_t r = kEga64[idx][0], g = kEga64[idx][1], b = kEga64[idx][2];
            e.pal[cn] = rgb888To565(r, g, b);
        }
        break;
    }
    case 'S': /* fill style: pattern, color */
        if (need(4)) { e.fillPattern = (uint8_t)mega2(p); e.fillColor = (uint8_t)(mega2(p+2) & 15); }
        break;
    case 's': /* custom 8x8 pattern + color */
        if (need(18)) {
            for (int r = 0; r < 8; r++) e.userPattern[r] = (uint8_t)mega2(p + r*2);
            e.fillPattern = 12;
            e.fillColor = (uint8_t)(mega2(p+16) & 15);
        }
        break;
    case 'W': if (need(2)) e.writeMode = (WriteMode)(mega2(p) & 7); break;
    case '=': /* line style: style, userpat(4), thick */
        if (need(8)) {
            int style = mega2(p);
            uint16_t upat = (uint16_t)mega2(p+2);
            /* mega2 gives up to 1295; user pat is 16-bit -> decode 4 digits */
            upat = 0;
            for (int k = 0; k < 4; k++) {
                char c = p[2+k]; int d = (c>='0'&&c<='9')?c-'0':((c>='A'&&c<='Z')?c-'A'+10:0);
                upat = upat * 36 + d;
            }
            int thick = mega2(p+6);
            static const uint16_t kStyles[5] = {0xFFFF, 0xCCCC, 0xFF18, 0xFF00, 0};
            e.linePattern = (style >= 0 && style <= 4) ? (style==4 ? upat : kStyles[style]) : 0xFFFF;
            e.lineThick = (thick >= 3) ? 3 : 1;
        }
        break;
    case 'v': /* viewport */
        if (need(8)) {
            int x0=mega2(p), y0=mega2(p+2), x1=mega2(p+4), y1=mega2(p+6);
            e.clipX0=x0; e.clipY0=y0; e.clipX1=x1; e.clipY1=y1;
            if (e.clipX1>=kNatW) e.clipX1=kNatW-1;
            if (e.clipY1>=kNatH) e.clipY1=kNatH-1;
        }
        break;
    case 'm': if (need(4)) { e.posX=mega2(p); e.posY=mega2(p+2); } break;
    case 'X': /* pixel */
        if (need(4)) putPixel(e, mega2(p), mega2(p+2));
        break;
    case 'L': /* line */
        if (need(8)) drawLine(e, mega2(p), mega2(p+2), mega2(p+4), mega2(p+6));
        break;
    case 'R': /* rectangle outline */
        if (need(8)) {
            int x0=mega2(p), y0=mega2(p+2), x1=mega2(p+4), y1=mega2(p+6);
            drawRect(e, x0, y0, x1-x0+1, y1-y0+1, false);
        }
        break;
    case 'B': /* filled bar */
        if (need(8)) {
            int x0=mega2(p), y0=mega2(p+2), x1=mega2(p+4), y1=mega2(p+6);
            /* bar uses fill color/pattern */
            uint8_t saveColor = e.color; e.color = e.fillColor;
            drawRect(e, x0, y0, x1-x0+1, y1-y0+1, true);
            e.color = saveColor;
        }
        break;
    case 'C': /* circle */
        if (need(6)) drawCircle(e, mega2(p), mega2(p+2), aspectR(mega2(p+4)), false);
        break;
    case 'o': /* filled oval */
        if (need(8)) drawEllipse(e, mega2(p), mega2(p+2), mega2(p+4), mega2(p+6), true);
        break;
    case 'O': case 'V': /* oval arc (outline) - treat as full ellipse outline for now */
        if (need(12)) drawEllipse(e, mega2(p), mega2(p+2), mega2(p+8), mega2(p+10), false);
        break;
    case 'A': /* circular arc -> full circle outline approximation */
        if (need(10)) drawCircle(e, mega2(p), mega2(p+2), aspectR(mega2(p+8)), false);
        break;
    case 'I': /* pie slice -> filled circle approximation */
        if (need(10)) drawCircle(e, mega2(p), mega2(p+2), aspectR(mega2(p+8)), true);
        break;
    case 'i': /* oval pie -> filled ellipse */
        if (need(12)) drawEllipse(e, mega2(p), mega2(p+2), mega2(p+8), mega2(p+10), true);
        break;
    case 'Z': { /* bezier: 8 coords + cnt, each 2 base-36 digits */
        /* RIPtermJS parseRIPargs(args,'222222222'): nine fixed 2-digit values.
           There is NO width prefix -- the leading digit is part of coord 1. */
        if (need(18)) {
            int cnt = mega2(p+16);
            drawBezier(e, mega2(p),mega2(p+2), mega2(p+4),mega2(p+6),
                       mega2(p+8),mega2(p+10), mega2(p+12),mega2(p+14), cnt);
        }
        break;
    }
    case 'P': { /* polygon outline */
        if (need(2)) {
            int n = mega2(p);
            if (n >= 2 && need((size_t)(2 + n*4))) {
                std::vector<int> pts(n*2);
                for (int k = 0; k < n; k++) {
                    pts[k*2]   = mega2(p + 2 + k*4);
                    pts[k*2+1] = mega2(p + 4 + k*4);
                }
                drawPolygon(e, pts.data(), n, false);
            }
        }
        break;
    }
    case 'p': { /* filled polygon */
        if (need(2)) {
            int n = mega2(p);
            if (n >= 2 && need((size_t)(2 + n*4))) {
                std::vector<int> pts(n*2);
                for (int k = 0; k < n; k++) {
                    pts[k*2]   = mega2(p + 2 + k*4);
                    pts[k*2+1] = mega2(p + 4 + k*4);
                }
                drawPolygon(e, pts.data(), n, true);
                /* then outline in draw color */
                drawPolygon(e, pts.data(), n, false);
            }
        }
        break;
    }
    case 'l': { /* polyline (v1.54) */
        if (need(2)) {
            int n = mega2(p);
            if (n >= 2 && need((size_t)(2 + n*4))) {
                std::vector<int> pts(n*2);
                for (int k = 0; k < n; k++) {
                    pts[k*2]   = mega2(p + 2 + k*4);
                    pts[k*2+1] = mega2(p + 4 + k*4);
                }
                drawPolyline(e, pts.data(), n);
            }
        }
        break;
    }
    case 'F': { /* flood fill: x, y, border */
        if (need(6)) {
            int x = mega2(p), y = mega2(p+2);
            uint8_t border = (uint8_t)(mega2(p+4) & 15);
            floodFill(e, x, y, border, e.fillColor);
        }
        break;
    }
    case '@': { /* text at x,y */
        if (need(4)) {
            int x = mega2(p), y = mega2(p+2);
            std::string s(p+4, rem-4);
            drawRipText(e, x, y, s);
        }
        break;
    }
    case 'T': { /* text at cp */
        std::string s(p, rem);
        drawRipText(e, e.posX, e.posY, s);
        break;
    }
    case 'Y': { /* font style: font,dir,size,res (each 2 base-36 digits) */
        if (need(8)) {
            e.textFont = mega2(p);
            e.textDir  = mega2(p+2);
            e.textScale = mega2(p+4);
            if (e.textScale < 1) e.textScale = 1;
        }
        break;
    }
    default:
        break; /* unknown / unhandled Level-0 -> ignore */
    }
}

/* Process one full RIPscrip text buffer. */
void runRip(RipEngine& e, const uint8_t* data, size_t len) {
    e.reset();
    size_t i = 0;
    while (i < len) {
        if (data[i] != '!') { i++; continue; }
        size_t start = i + 1;
        size_t j = start;
        while (j < len && data[j] != '\r' && data[j] != '\n' && data[j] != '\0') j++;
        if (start < len && data[start] == '|') {
            size_t p = start + 1;
            std::string tok;
            while (p <= j) {
                char c = (p < j) ? (char)data[p] : '|';
                if (c == '|') {
                    if (!tok.empty()) execCommand(e, tok.data(), tok.size());
                    tok.clear();
                } else tok.push_back(c);
                p++;
            }
        }
        i = (j < len && data[j] == '\r') ? j + 1 : j;
        if (i < len && data[i] == '\n') i++;
    }
}

} /* namespace */

/* Render a whole .rip byte stream (data/len) into a 640x400 BGRA raster.
   On success returns 1, sets *outW/*outH and fills outPixels
   (width*height*4 bytes, BGRA, top-down). */
int retro_rip_render(const uint8_t* data, size_t len,
                     std::vector<uint8_t>& outPixels, int* outW, int* outH) {
    if (!data || len == 0) return 0;

    RipEngine eng;
    runRip(eng, data, len);

    /* Stretch native 640x350 -> 640x400 (nearest, EGA 4:3) and map to BGRA. */
    outPixels.assign((size_t)kOutW * kOutH * 4, 0);
    for (int y = 0; y < kOutH; y++) {
        int sy = (int)((int64_t)y * kNatH / kOutH);   /* 350-space source row */
        if (sy >= kNatH) sy = kNatH - 1;
        const uint8_t* srcRow = &eng.fb[sy * kNatW];
        uint8_t* dstRow = &outPixels[(size_t)y * kOutW * 4];
        for (int x = 0; x < kOutW; x++) {
            uint8_t rgb[3];
            int idx = srcRow[x] & 15;
            rgb565To888(eng.pal[idx], rgb);
            uint8_t* px = &dstRow[(size_t)x * 4];
            px[0] = rgb[2];   /* B */
            px[1] = rgb[1];   /* G */
            px[2] = rgb[0];   /* R */
            px[3] = 255;      /* A */
        }
    }
    *outW = kOutW;
    *outH = kOutH;
    return 1;
}
