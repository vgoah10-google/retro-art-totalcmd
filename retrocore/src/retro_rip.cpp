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
#include <algorithm>
#include <map>
#include <string>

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
/* Offscreen bitmap (clipboard / icon).  Matches RIPtermJS getimage():    */
/* a {width,height,data} of palette indices (0-15), row-major.            */
/* ------------------------------------------------------------------ */
struct RipImage {
    int width = 0, height = 0;
    std::vector<uint8_t> data;   /* palette indices */
    bool valid() const { return width > 0 && height > 0 && !data.empty(); }
};

/* RIP_BUTTON_STYLE ('1B') — 14 fields, format '22242222222222'.          */
struct RipButtonStyle {
    int wid=0, hgt=0, orient=0;
    int flags=0;                 /* 16-bit */
    int bevsize=0;
    int dfore=0, dback=0, bright=0, dark=0, surface=0;
    int grp_no=0, flags2=0, uline_col=0, corner_col=0;
    bool set = false;            /* a 1B has been seen */
};

/* One drawn/selectable button ('1U').  Interaction is simplified: we only
   need enough state to hit-test a click / hotkey and optionally re-draw it
   selected (invert).  Rendering fidelity lives in drawButton(). */
struct RipButton {
    int ax1=0, ay1=0, ax2=0, ay2=0;   /* absolute (viewport-offset) bounds */
    int hotkey=0;
    int flags=0;                      /* instance flags (8-bit) */
    bool isButton=true;               /* false => plain mouse region ('1M') */
    bool invertFlag=false;            /* '1M': invert on click */
    std::string cmdText;              /* host command (simplified hook) */
    std::string label;                /* label_text (for re-draw) */
    RipButtonStyle style;             /* deep copy of style at create time */
    RipImage image;                   /* icon/clipboard image, if any */
    bool hasImage=false;
    /* text style used when created, for faithful re-draw */
    int tFont=0, tDir=0, tScale=1;
};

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

    /* Interaction / clipboard state (internal, simplified protocol). */
    RipImage       clipboard;        /* RIP_GET_IMAGE / PUT_IMAGE target */
    RipButtonStyle buttonStyle;      /* current RIP_BUTTON_STYLE */
    std::vector<RipButton> buttons;  /* drawn buttons + mouse regions */
    std::map<std::string, RipImage> icons;  /* loaded .ICN cache (filename -> image) */

    void reset() {
        memset(fb, 0, sizeof(fb));
        memcpy(pal, kEgaPalette, sizeof(pal));
        clipX0 = 0; clipY0 = 0; clipX1 = kNatW - 1; clipY1 = kNatH - 1;
        color = 15; fillColor = 15; fillPattern = 1; bgColor = 0;
        memset(userPattern, 0xFF, sizeof(userPattern));
        linePattern = 0xFFFF; lineThick = 1; writeMode = WM_COPY;
        posX = 0; posY = 0; fontW = 8; fontH = 8;
        textFont = 0; textDir = 0; textScale = 1;
        clipboard = RipImage{};
        buttonStyle = RipButtonStyle{};
        buttons.clear();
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

void drawLine(RipEngine& e, int x0, int y0, int x1, int y1);   /* fwd (used by lineC) */

/* Color-explicit pixel/line/rect helpers for button rendering.  These mirror
   RIPtermJS line()/rectangle()/putpixel() which take an explicit color and use
   COPY_PUT (the button code passes BGI.COPY_PUT everywhere).  They honor the
   current viewport clip but IGNORE the global writeMode (buttons set COPY). */
inline void putPixelC(RipEngine& e, int x, int y, uint8_t c) {
    if (!inClip(e, x, y)) return;
    e.fb[y * kNatW + x] = c;
}
inline void lineC(RipEngine& e, int x0, int y0, int x1, int y1, uint8_t c) {
    uint8_t save = e.color; e.color = c;
    WriteMode sw = e.writeMode; e.writeMode = WM_COPY;
    drawLine(e, x0, y0, x1, y1);
    e.writeMode = sw; e.color = save;
}
inline void rectC(RipEngine& e, int x0, int y0, int x1, int y1, uint8_t c) {
    lineC(e, x0, y0, x1, y0, c);
    lineC(e, x0, y1, x1, y1, c);
    lineC(e, x0, y0, x0, y1, c);
    lineC(e, x1, y0, x1, y1, c);
}
/* Solid single-color filled bar (RIPtermJS _bar with SOLID_FILL). */
inline void barSolid(RipEngine& e, int x0, int y0, int x1, int y1, uint8_t c) {
    if (x0 > x1) std::swap(x0, x1);
    if (y0 > y1) std::swap(y0, y1);
    for (int y = y0; y <= y1; y++)
        for (int x = x0; x <= x1; x++) putPixelC(e, x, y, c);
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
    /* Match RIPtermJS _line(): normalize y0 <= y1 before Bresenham, and for
       thick=3 draw the spine plus two parallel passes offset +/-1 along the
       axis perpendicular to octant(x1 - x0, y0 - y1). */
    if (y1 < y0) {
        std::swap(x0, x1);
        std::swap(y0, y1);
    }
    if (e.lineThick >= 3) {
        int oct = bgiOctant(x1 - x0, y0 - y1);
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
/* BGI ellipse / arc / filled ellipse / sector (BGI.js exact port).   */
/* ------------------------------------------------------------------ */
inline int aspectR(int r) { return (int)((int64_t)r * 372 / 480); }

inline void putPixelArc(RipEngine& e, int x, int y, uint8_t thick) {
    if (thick >= 3) {
        putPixel(e, x, y - 1);
        putPixel(e, x - 1, y);
        putPixel(e, x, y);
        putPixel(e, x + 1, y);
        putPixel(e, x, y + 1);
    } else {
        putPixel(e, x, y);
    }
}

static void ellipseBresenham(RipEngine& e, int cx, int cy, int rx, int ry, uint8_t thick) {
    if (rx < 1) rx = 1;
    if (ry < 1) ry = 1;
    const int64_t xrad2 = 2LL * rx * rx;
    const int64_t yrad2 = 2LL * ry * ry;
    int64_t x = -rx, y = 0;
    int64_t e2 = ry, dx = (1 + 2 * x) * e2 * e2;
    int64_t dy = x * x, err = dx + dy;

    putPixelArc(e, (int)(cx - x), cy, thick);
    putPixelArc(e, (int)(cx + x), cy, thick);

    do {
        putPixelArc(e, (int)(cx - x), (int)(cy + y), thick);
        putPixelArc(e, (int)(cx + x), (int)(cy + y), thick);
        putPixelArc(e, (int)(cx + x), (int)(cy - y), thick);
        putPixelArc(e, (int)(cx - x), (int)(cy - y), thick);
        e2 = err << 1;
        if (e2 <= dy) { y++; dy += xrad2; err += dy; }
        if (e2 >= dx || (err << 1) > dy) { x++; dx += yrad2; err += dx; }
    } while (x < 0);

    while (y <= ry) {
        putPixelArc(e, cx, (int)(cy + y), thick);
        putPixelArc(e, cx, (int)(cy - y), thick);
        y++;
    }
}

static void arcBresenham(RipEngine& e, int cx, int cy, int stangle, int endangle,
                         int rx, int ry, uint8_t thick) {
    if (rx < 1) rx = 1;
    if (ry < 1) ry = 1;
    const double aspRatio = (double)ry / (double)rx;
    constexpr double kDegOverPi = 180.0 / 3.14159265358979323846;
    auto isInArc = [&](int px, int py) {
        int angle = (int)std::floor(std::atan2((double)(cy - py),
                                               (double)std::llround((px - cx) * aspRatio)) * kDegOverPi);
        if (angle < 0) angle += 360;
        return ((angle >= stangle) && (angle < endangle)) || (angle <= endangle - 360);
    };

    const int64_t xrad2 = 2LL * rx * rx;
    const int64_t yrad2 = 2LL * ry * ry;
    int64_t x = -rx, y = 0;
    int64_t e2 = ry, dx = (1 + 2 * x) * e2 * e2;
    int64_t dy = x * x, err = dx + dy;

    if (isInArc((int)(cx - x), cy)) putPixelArc(e, (int)(cx - x), cy, thick);
    if (isInArc((int)(cx + x), cy)) putPixelArc(e, (int)(cx + x), cy, thick);

    do {
        if (isInArc((int)(cx - x), (int)(cy + y))) putPixelArc(e, (int)(cx - x), (int)(cy + y), thick);
        if (isInArc((int)(cx + x), (int)(cy + y))) putPixelArc(e, (int)(cx + x), (int)(cy + y), thick);
        if (isInArc((int)(cx + x), (int)(cy - y))) putPixelArc(e, (int)(cx + x), (int)(cy - y), thick);
        if (isInArc((int)(cx - x), (int)(cy - y))) putPixelArc(e, (int)(cx - x), (int)(cy - y), thick);
        e2 = 2 * err;
        if (e2 <= dy) { y++; dy += xrad2; err += dy; }
        if (e2 >= dx || (2 * err) > dy) { x++; dx += yrad2; err += dx; }
    } while (x < 0);

    while (y <= ry) {
        if (isInArc(cx, (int)(cy + y))) putPixelArc(e, cx, (int)(cy + y), thick);
        if (isInArc(cx, (int)(cy - y))) putPixelArc(e, cx, (int)(cy - y), thick);
        y++;
    }
}

static void arcLines(RipEngine& e, int cx, int cy, int stangle, int endangle, int rx, int ry) {
    constexpr double kTwoPiD = 2.0 * 3.14159265358979323846 / 360.0;
    if (stangle > endangle) endangle += 360;
    int x1 = cx + (int)std::floor(rx * std::cos(stangle * kTwoPiD));
    int y1 = cy - (int)std::floor(ry * std::sin(stangle * kTwoPiD));
    const uint16_t savePat = e.linePattern;
    const WriteMode saveWm = e.writeMode;
    e.linePattern = 0xFFFF;
    e.writeMode = WM_COPY;
    for (int n = stangle; n <= endangle; n++) {
        int x2 = cx + (int)std::floor(rx * std::cos(n * kTwoPiD));
        int y2 = cy - (int)std::floor(ry * std::sin(n * kTwoPiD));
        drawLine(e, x1, y1, x2, y2);
        x1 = x2; y1 = y2;
    }
    e.linePattern = savePat;
    e.writeMode = saveWm;
}

static void drawEllipseArc(RipEngine& e, int cx, int cy, int stangle, int endangle, int rx, int ry) {
    if (stangle == endangle) return;
    if (rx == 0 && ry == 0 && e.lineThick > 1) return;
    if (rx < 1) rx = 1;
    if (ry < 1) ry = 1;
    if (stangle > endangle) endangle += 360;
    const int span = endangle - stangle;
    if (span > 349) {
        if (e.lineThick == 1) ellipseBresenham(e, cx, cy, rx, ry, 1);
        else arcLines(e, cx, cy, 0, 360, rx, ry);
    } else if (span < 2) {
        constexpr double kDegToRad = 3.14159265358979323846 / 180.0;
        int x0 = (int)std::llround(cx + rx * std::cos(stangle * kDegToRad));
        int y0 = (int)std::llround(cy - ry * std::sin(stangle * kDegToRad));
        int x1 = (int)std::llround(cx + rx * std::cos(endangle * kDegToRad));
        int y1 = (int)std::llround(cy - ry * std::sin(endangle * kDegToRad));
        drawLine(e, x0, y0, x1, y1);
    } else {
        if (e.lineThick == 1) arcBresenham(e, cx, cy, stangle, endangle, rx, ry, 1);
        else arcLines(e, cx, cy, stangle, endangle, rx, ry);
    }
}

static void drawFilledEllipse(RipEngine& e, int cx, int cy, int rx, int ry) {
    if (rx < 1) rx = 1;
    if (ry < 1) ry = 1;
    const int64_t xrad2 = 2LL * rx * rx;
    const int64_t yrad2 = 2LL * ry * ry;
    int64_t x = -rx, y = 0;
    int64_t e2 = ry, dx = (1 + 2 * x) * e2 * e2;
    int64_t dy = x * x, err = dx + dy;

    fillSpan(e, (int)(cx + x), cy, (int)(-2 * x + 1));

    int64_t lastY = y;
    do {
        if (y != lastY) {
            int len = (int)(-2 * x + 1);
            fillSpan(e, (int)(cx + x), (int)(cy - y), len);
            fillSpan(e, (int)(cx + x), (int)(cy + y), len);
            lastY = y;
        }
        e2 = 2 * err;
        if (e2 <= dy) { y++; dy += xrad2; err += dy; }
        if (e2 >= dx || (2 * err) > dy) { x++; dx += yrad2; err += dx; }
    } while (x <= 0);
}

void floodFill(RipEngine& e, int x, int y, uint8_t borderIdx, uint8_t fillIdx);

static void drawSector(RipEngine& e, int cx, int cy, int stangle, int endangle, int rx, int ry) {
    if (stangle == endangle) { putPixel(e, cx, cy); return; }
    if (rx < 1) rx = 1;
    if (ry < 1) ry = 1;
    if (stangle > endangle) std::swap(stangle, endangle);
    arcBresenham(e, cx, cy, stangle, endangle, rx, ry, e.lineThick);

    constexpr double kTwoPiD = 2.0 * 3.14159265358979323846 / 360.0;
    int endangle2 = endangle % 360;
    int x1 = cx + (int)std::floor(rx * std::cos(stangle * kTwoPiD));
    int y1 = cy - (int)std::floor(ry * std::sin(stangle * kTwoPiD));
    int x2 = cx + (int)std::floor(rx * std::cos(endangle2 * kTwoPiD));
    int y2 = cy - (int)std::floor(ry * std::sin(endangle2 * kTwoPiD));
    drawLine(e, cx, cy, x1, y1);
    drawLine(e, cx, cy, x2, y2);

    double halfAngle = (endangle - stangle) / 2.0 + stangle;
    int fx = (int)std::llround((rx * std::cos(halfAngle * kTwoPiD)) / 2.0 + cx);
    int fy = (int)std::llround((ry * -std::sin(halfAngle * kTwoPiD)) / 2.0 + cy);
    floodFill(e, fx, fy, e.color, e.fillColor);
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
   Fills the 4-connected region starting at (x,y), stopping ONLY at
   `borderIdx` pixels (never at fill-colored pixels -- RIPtermJS only tests
   the border and relies on the visited mask `mark` to terminate degenerate
   fill==border fills).  A second pass applies the fill pattern over the
   marked region. */
void floodFill(RipEngine& e, int x, int y, uint8_t borderIdx, uint8_t fillIdx) {
    if (!inClip(e, x, y)) return;
    if (e.fb[y * kNatW + x] == borderIdx) return;   /* RIPtermJS: only border check */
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
                int bx = (e.textDir == 0) ? (x0 + col * scale) : (x0 + row * scale);
                int by = (e.textDir == 0) ? (y0 + row * scale) : (y0 - col * scale);
                for (int sy = 0; sy < scale; sy++)
                    for (int sx = 0; sx < scale; sx++)
                        putPixel(e, bx + sx, by + sy);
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

static void drawVectorChar(RipEngine& e, int& cx, int& cy, uint8_t ch,
                           const RipChrFont& f) {
    int scale = e.textScale < 1 ? 1 : e.textScale;
    double actualScale = (scale < 11) ? kFontScales[scale] : 1.0;
    /* NOTE: firstchar+numchars can exceed 255 (e.g. 32+224=256); must not
       truncate to uint8_t or the bounds check always rejects the glyph. */
    if ((int)ch < (int)f.firstchar || (int)ch >= (int)f.firstchar + (int)f.numchars)
        return;
    int ci = ch - f.firstchar;
    const uint8_t* def = f.defdata + f.offsets[ci];
    const int x0 = cx, y0 = cy;
    /* Match BGI.js drawChar(): lineto(..., COPY_PUT, SOLID_LINE, NORM_WIDTH). */
    const uint8_t saveThick = e.lineThick;
    const uint16_t savePat = e.linePattern;
    const WriteMode saveWm = e.writeMode;
    e.lineThick = 1;
    e.linePattern = 0xFFFF;
    e.writeMode = WM_COPY;
    const uint8_t* p = def;
    for (;;) {
        uint8_t xb = p[0], yb = p[1];
        if ((xb & 0x80) == 0 && (yb & 0x80) == 0) break;  /* end of char */
        /* 7-bit two's-complement signed stroke offsets (BGI.js: -(-b & 0x3F)). */
        int dx = (xb & 0x40) ? -((-(int)xb) & 0x3F) : (xb & 0x3F);
        int dy = (yb & 0x40) ? -((-(int)yb) & 0x3F) : (yb & 0x3F);
        dx = (int)(dx * actualScale);
        dy = (int)(dy * actualScale);
        int nx = x0 + ((e.textDir == 0) ? dx : -dy);
        int ny = y0 + ((e.textDir == 0) ? -dy : -dx);
        bool isMove = (xb & 0x80) && !(yb & 0x80);
        bool isDraw = (xb & 0x80) && (yb & 0x80);
        if (isMove) { cx = nx; cy = ny; }
        else if (isDraw) { drawLine(e, cx, cy, nx, ny); cx = nx; cy = ny; }
        p += 2;
    }
    e.lineThick = saveThick;
    e.linePattern = savePat;
    e.writeMode = saveWm;
}

/* Text-height flags (BGI textheight) + metrics, shared by text & buttons. */
enum TextH { TH_VAR=0, TH_MAIN=1, TH_DROP=2, TH_FULL=3, TH_ABOVE=4 };
double ripTextWidth(const RipEngine& e, const std::string& s);
double ripTextHeight(const RipEngine& e, const std::string& s, TextH flags);

void drawRipText(RipEngine& e, int x, int y, const std::string& s) {
    /* Render text at (x,y) honoring the current font/scale/direction.
       No automatic word-wrap: RIPtermJS renders '@' text directly (the
       wrapping seen in some RIPs comes from explicit \r or a 'w' text
       window, not from the text primitive itself). */
    int scale = e.textScale < 1 ? 1 : e.textScale;
    bool vector = (e.textFont != 0) && findVectorFont(e.textFont) != nullptr;
    int cx = x;
    int lineY = y;
    /* Match RIPtermJS _outtext() anchoring for HORIZ_DIR and VERT_DIR. */
    if (vector) {
        double th = ripTextHeight(e, s, TH_FULL);
        if (e.textDir == 0) {
            lineY += (int)th;
        } else {
            cx += (int)th;
            lineY += (int)ripTextWidth(e, s);
        }
    } else if (e.textDir != 0) {
        cx -= (int)ripTextHeight(e, s, TH_FULL);
        lineY += (int)ripTextWidth(e, s) - scale;
    }
    for (char c : s) {
        if (c == '\r' || c == '\n') { lineY += 8 * scale; cx = x; continue; }
        if (vector) {
            const RipChrFont* f = findVectorFont(e.textFont);
            drawVectorChar(e, cx, lineY, (uint8_t)c, *f);
        } else {
            drawBitmapCharScaled(e, cx, lineY, (uint8_t)c);
            if (e.textDir == 0) cx += 8 * scale;
            else lineY -= 8 * scale;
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
/* Text metrics (RIPtermJS textwidth / textheight).                     */
/* ------------------------------------------------------------------ */
/* BGI.charDescenders: 1 = glyph descends below baseline (g j p q y , ; etc). */
static const uint8_t kCharDescenders[256] = {
    0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
    0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
    0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
    0,0,0,0,0,0,0,1,0,0,1,0,0,0,0,0,1,1,0,0,0,0,0,0,0,1,0,0,0,0,0,0,
    1,0,0,0,0,0,0,1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,1,0,0,0,0,0,0,1,
    0,0,0,0,0,0,0,0,0,0,0,1,1,0,0,0,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,
    1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,
    1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1
};
static bool textHasDescender(const std::string& s) {
    for (char c : s) if (kCharDescenders[(uint8_t)c] == 1) return true;
    return false;
}
static const double kFontPadAbove[11] = { 0,10,3,11,11,16,14,9,13,12,19 };

double ripTextWidth(const RipEngine& e, const std::string& s) {
    int fontnum = e.textFont, scale = e.textScale < 1 ? 1 : e.textScale;
    if (fontnum == 0) return (double)s.size() * 8 * scale;
    const RipChrFont* f = findVectorFont(fontnum);
    if (!f || !f->widths) return 0;
    double a = (scale < 11) ? kFontScales[scale] : 1.0;
    double tw = 0;
    for (char c : s) {
        int ci = (uint8_t)c - f->firstchar;
        if (ci < 0 || ci >= f->numchars) continue;
        tw += f->widths[ci] * a;
    }
    return std::floor(tw);
}

double ripTextHeight(const RipEngine& e, const std::string& s, TextH flags) {
    int fontnum = e.textFont, scale = e.textScale < 1 ? 1 : e.textScale;
    if (fontnum == 0) {
        int dropv = textHasDescender(s) ? 1 : 0;
        switch (flags) {
            case TH_VAR:  return (double)scale * (8 + dropv);
            case TH_MAIN: return (double)scale * 8;
            case TH_DROP: return (double)scale * dropv;
            case TH_ABOVE:return 0;
            default:      return (double)scale * 8;
        }
    }
    const RipChrFont* f = findVectorFont(fontnum);
    if (!f) return 0;
    double a = (scale < 11) ? kFontScales[scale] : 1.0;
    double h = 0;
    switch (flags) {
        case TH_VAR:   h = textHasDescender(s) ? (f->top - f->bottom) : f->top;
                       return std::trunc(h * a);
        case TH_MAIN:  return std::trunc(f->top * a);
        case TH_DROP:  return std::trunc(-f->bottom * a);
        case TH_ABOVE: return std::round(kFontPadAbove[fontnum] * a);
        default:       return std::trunc((f->top - f->bottom) * a);
    }
}

/* ------------------------------------------------------------------ */
/* Offscreen bitmap: clipboard (getimage/putimage) + .ICN icons.        */
/* ------------------------------------------------------------------ */
/* Copy a rectangle of the framebuffer into an image.  Note: like the
   reference, getimage reads raw pixels and does NOT apply viewport offset. */
RipImage getImage(RipEngine& e, int left, int top, int right, int bottom) {
    if (left > right) std::swap(left, right);
    if (top > bottom) std::swap(top, bottom);
    RipImage img;
    img.width = right - left + 1;
    img.height = bottom - top + 1;
    if (img.width <= 0 || img.height <= 0) return img;
    img.data.resize((size_t)img.width * img.height);
    size_t o = 0;
    for (int y = top; y <= bottom; y++) {
        if (y < 0 || y >= kNatH) continue;
        for (int x = left; x <= right; x++) {
            uint8_t v = 0;
            if (x >= 0 && x < kNatW) v = e.fb[y * kNatW + x] & 0x0F;
            img.data[o++] = v;
        }
    }
    return img;
}

/* Blend one image onto the framebuffer at (left,top) in a putimage mode.
   Matches RIPtermJS _putimage: offsets by viewport top-left, exits if past
   the right canvas edge, clips bottom.  Uses raw indices (NOT writeMode). */
void putImage(RipEngine& e, int left, int top, const RipImage& img, WriteMode mode) {
    if (!img.valid()) return;
    left += e.clipX0;   /* viewport offset (full-screen viewport => 0) */
    top  += e.clipY0;
    int right = left + img.width - 1;
    int bottom = top + img.height - 1;
    if (right > kNatW - 1) return;            /* reference exits entirely */
    if (bottom > kNatH - 1) bottom = kNatH - 1;
    size_t i = 0;
    for (int y = top; y <= bottom; y++) {
        for (int x = left; x <= right; x++) {
            uint8_t src = (i < img.data.size()) ? (img.data[i] & 0x0F) : 0;
            i++;
            if (x < 0 || x >= kNatW || y < 0 || y >= kNatH) continue;
            uint8_t* dst = &e.fb[y * kNatW + x];
            uint8_t d = *dst & 0x0F;
            switch (mode) {
                case WM_XOR: d ^= src; break;
                case WM_OR:  d |= src; break;
                case WM_AND: d &= src; break;
                case WM_NOT: d = (uint8_t)(~src) & 0x0F; break;
                default:     d = src; break;
            }
            *dst = d;
        }
    }
}

/* Parse a BGI .ICN/.HIC icon: u16 LE width-1, u16 LE height-1, then 4
   bit-planes (plane3..plane0), byteWidth = ceil(w/8), MSB-first.  Returns an
   index image; a missing/short file yields an invalid image (drawn as nothing). */
RipImage readIconFile(const uint8_t* d, size_t n) {
    RipImage img;
    if (!d || n < 4) return img;
    int w = (d[0] | (d[1] << 8)) + 1;
    int h = (d[2] | (d[3] << 8)) + 1;
    if (w <= 1 || h <= 1 || w > kNatW || h > kNatH) return img;
    int byteWidth = (w + 7) / 8;
    if ((size_t)(4 + byteWidth * 4 * h) > n) return img;
    img.width = w; img.height = h;
    img.data.assign((size_t)w * h, 0);
    const uint8_t* fd = d + 4;
    int off2 = byteWidth, off1 = byteWidth * 2, off0 = byteWidth * 3;
    for (int y = 0; y < h; y++) {
        const uint8_t* row = fd + (size_t)y * byteWidth * 4;
        uint8_t* out = &img.data[(size_t)y * w];
        for (int b = 0; b < byteWidth; b++) {
            uint8_t bp3 = row[b], bp2 = row[b + off2], bp1 = row[b + off1], bp0 = row[b + off0];
            for (int bit = 7; bit >= 0; bit--) {
                int px = ((bp3 & 1) << 3) | ((bp2 & 1) << 2) | ((bp1 & 1) << 1) | (bp0 & 1);
                int o = b * 8 + (7 - bit);
                if (o < w) out[o] = (uint8_t)px;
                bp3 >>= 1; bp2 >>= 1; bp1 >>= 1; bp0 >>= 1;
            }
        }
    }
    return img;
}

/* ------------------------------------------------------------------ */
/* RIP_BUTTON rendering (faithful port of RIPtermJS drawButton).        */
/* ------------------------------------------------------------------ */
inline int transformButtonColor(int color, int flags = 1) {
    if (flags & 1) color = (~color) & 0x0F;
    if (flags & 2) color = (color < 8) ? color + 8 : color - 8;
    return color;
}

/* drawBeveledBox: two fillpoly wedges + 4 corner diagonal lines. */
/* Solid-color fillpoly used by the bevel (RIPtermJS _fillpoly with SOLID_FILL
   + a border _drawpoly).  The bevel polygons are simple quads/wedges, so a
   standard even-odd scanline fill reproduces them; the border pass is a
   polyline over the same points in the wedge color. */
static void barSolidPoly(RipEngine& e, int n, const int* pp, uint8_t c) {
    if (n < 3) return;
    int minY = kNatH, maxY = 0;
    for (int i = 0; i < n; i++) {
        int y = pp[i*2+1];
        if (y < minY) minY = y;
        if (y > maxY) maxY = y;
    }
    if (minY < e.clipY0) minY = e.clipY0;
    if (maxY > e.clipY1) maxY = e.clipY1;
    std::vector<double> xnode;
    for (int y = minY; y <= maxY; y++) {
        xnode.clear();
        int j = n - 1;
        for (int i = 0; i < n; i++) {
            int ty1 = pp[j*2+1], ty2 = pp[i*2+1];
            if (((ty2 <= y) && (ty1 > y)) || ((ty1 <= y) && (ty2 > y))) {
                int tx1 = pp[j*2], tx2 = pp[i*2];
                double xval = (ty1 == ty2) ? (double)tx2
                    : (double)(y - ty2) / (double)(ty1 - ty2) * (double)(tx1 - tx2) + (double)tx2;
                xnode.push_back(xval);
            }
            j = i;
        }
        if (xnode.empty()) continue;
        std::sort(xnode.begin(), xnode.end());
        for (size_t k = 0; k + 1 < xnode.size(); k += 2) {
            int x0 = (int)std::ceil(xnode[k]), x1 = (int)std::floor(xnode[k+1]);
            for (int x = x0; x <= x1; x++) putPixelC(e, x, y, c);
        }
    }
    /* border pass (matches fillpoly's trailing _drawpoly) */
    for (int i = 0; i + 1 < n; i++)
        lineC(e, pp[i*2], pp[i*2+1], pp[(i+1)*2], pp[(i+1)*2+1], c);
}

static void drawBeveledBox(RipEngine& e, int x1, int y1, int x2, int y2,
                           uint8_t topl, uint8_t botr, uint8_t corner, int csize) {
    if (!corner || !csize) return;
    int clen = csize - 1;
    int bot[14] = { x2-1,y2-1, x1,y2-1, x1+clen+1,y2-clen-2, x2-clen-1,y2-clen-2,
                    x2-clen-1,y1+clen, x2-1,y1-1, x2-1,y2-1 };
    int top[14] = { x1,y1-1, x2-1,y1-1, x2-clen-2,y1+clen, x1+clen,y1+clen,
                    x1+clen,y2-clen-2, x1,y2-2, x1,y1-1 };
    barSolidPoly(e, 7, bot, botr);
    barSolidPoly(e, 7, top, topl);
    lineC(e, x1, y1-1, x1+clen, y1+clen-1, corner);
    lineC(e, x2-1, y1-1, x2-clen-1, y1+clen-1, corner);
    lineC(e, x1, y2-1, x1+clen, y2-clen-1, corner);
    lineC(e, x2-1, y2-1, x2-clen-1, y2-clen-1, corner);
}

static void drawInvertedBar(RipEngine& e, int x1, int y1, int x2, int y2) {
    /* XOR a white (15) solid bar over the region = palette-invert (XOR 0xF). */
    for (int y = y1; y < y2; y++)
        for (int x = x1; x < x2; x++) {
            if (!inClip(e, x, y)) continue;
            uint8_t* p = &e.fb[y * kNatW + x];
            *p = (*p ^ 15) & 0x0F;
        }
}

/* Draw a button's visual.  (x1,y1)-(x2,y2) are viewport-relative, matching
   the raw RIP_BUTTON coords; the low-level primitives re-apply clip offset.
   Faithful to RIPtermJS drawButton (ripterm.js:1850). */
void drawButton(RipEngine& e, int x1, int y1, int x2, int y2,
                const RipButton& b, bool isSelected) {
    const RipButtonStyle& bs = b.style;
    /* A button is drawable only if Clipboard(1)/Icon(128)/Plain(256). */
    if ((bs.flags & (1 + 128 + 256)) == 0) return;

    std::string label = b.label;
    int bevsize = (bs.flags & 512) ? ((bs.bevsize > 0) ? bs.bevsize : 1) : 0;
    int dback = bs.dback, dfore = bs.dfore, uline = bs.uline_col;
    int down = 0, clip_down = 0;
    bool isInverted = false;
    if (b.flags & 1) isSelected = true;

    int left = x1, top = y1, right = x2, bot = y2;
    if (bs.wid > 0 && bs.hgt > 0) { right = left + bs.wid; bot = top + bs.hgt; }
    if (b.hasImage && b.image.valid()) {
        right = left + b.image.width;
        bot = top + b.image.height;
        clip_down = 1;
    }

    /* restore text style used when the button was created */
    e.textFont = b.tFont; e.textDir = b.tDir; e.textScale = b.tScale;

    if (isSelected && bs.orient != 2) {
        dback = transformButtonColor(dback);
        dfore = transformButtonColor(dfore);
        uline = transformButtonColor(uline);
        /* (alternate rendering shifts label down 1px; origButtons inverts) */
        isInverted = true;
    }

    /* bevel (outside) */
    if (bevsize > 0) {
        if (isSelected) {
            drawBeveledBox(e, left-bevsize, top-bevsize+1, right+bevsize, bot+bevsize,
                           (uint8_t)bs.dark, (uint8_t)bs.bright, (uint8_t)bs.corner_col, bevsize);
        } else {
            drawBeveledBox(e, left-bevsize, top-bevsize+1, right+bevsize, bot+bevsize,
                           (uint8_t)bs.bright, (uint8_t)bs.dark, (uint8_t)bs.corner_col, bevsize);
        }
    }

    /* 1px recess (bit 16) */
    if (bs.flags & 16) {
        lineC(e, left-bevsize-1, top-bevsize-2, right+bevsize, top-bevsize-2, (uint8_t)bs.dark);
        lineC(e, left-bevsize-2, top-bevsize-1, left-bevsize-2, bot+bevsize, (uint8_t)bs.dark);
        lineC(e, right+bevsize+1, top-bevsize-1, right+bevsize+1, bot+bevsize, (uint8_t)bs.bright);
        lineC(e, left-bevsize-1, bot+bevsize+1, right+bevsize, bot+bevsize+1, (uint8_t)bs.bright);
        putPixelC(e, left-bevsize-2, top-bevsize-2, (uint8_t)bs.corner_col);
        putPixelC(e, left-bevsize-2, bot+bevsize+1, (uint8_t)bs.corner_col);
        putPixelC(e, right+bevsize+1, top-bevsize-2, (uint8_t)bs.corner_col);
        putPixelC(e, right+bevsize+1, bot+bevsize+1, (uint8_t)bs.corner_col);
        rectC(e, left-bevsize-1, top-bevsize-1, right+bevsize, bot+bevsize, 0);
    }

    /* image or solid surface */
    if (b.hasImage && b.image.valid()) {
        putImage(e, left, top, b.image, WM_COPY);
    } else {
        barSolid(e, left, top, right-1, bot-1, (uint8_t)bs.surface);
    }

    /* sunken inside border (bit 32768) */
    if (bs.flags & 32768) {
        lineC(e, left, top, right-1, top, (uint8_t)bs.dark);
        lineC(e, left, top, left, bot-1, (uint8_t)bs.dark);
        lineC(e, right-1, top, right-1, bot-1, (uint8_t)bs.bright);
        lineC(e, left, bot-1, right-1, bot-1, (uint8_t)bs.bright);
        putPixelC(e, left, top, (uint8_t)bs.corner_col);
        putPixelC(e, right-1, top, (uint8_t)bs.corner_col);
        putPixelC(e, left, bot-1, (uint8_t)bs.corner_col);
        putPixelC(e, right-1, bot-1, (uint8_t)bs.corner_col);
    }

    /* chisel (bit 8) */
    if (bs.flags & 8) {
        int xin, yin, h = bot - top;
        if (h < 12) { xin = 1; yin = 1; }
        else if (h < 25) { xin = 3; yin = 2; }
        else if (h < 40) { xin = 4; yin = 3; }
        else if (h < 75) { xin = 6; yin = 5; }
        else if (h < 150) { xin = 7; yin = 5; }
        else if (h < 200) { xin = 8; yin = 6; }
        else if (h < 250) { xin = 10; yin = 7; }
        else if (h < 300) { xin = 11; yin = 8; }
        else { xin = 13; yin = 9; }
        lineC(e, left+xin+down, top+yin+down, right-xin-1+down, top+yin+down, (uint8_t)bs.dark);
        lineC(e, right-xin-2+down, top+yin+down, right-xin-2+down, bot-yin-2+down, (uint8_t)bs.dark);
        lineC(e, right-xin-2+down, bot-yin-2+down, left+xin+down, bot-yin-2+down, (uint8_t)bs.dark);
        lineC(e, left+xin+down, bot-yin-1+down, left+xin+down, top+yin+down, (uint8_t)bs.dark);
        rectC(e, left+xin+1+down, top+yin+1+down, right-xin-1+down, bot-yin-1+down, (uint8_t)bs.bright);
    }

    /* clipboard auto-stamp (bit 64) */
    if (bs.flags & 64) {
        clip_down = 1;
        e.clipboard = getImage(e, left-bevsize, top-bevsize, right+bevsize-1, bot+bevsize-1);
    }

    /* label metrics + position */
    double tw = ripTextWidth(e, label);
    double var_h = ripTextHeight(e, label, TH_VAR);
    double main_h = ripTextHeight(e, label, TH_MAIN);
    double above_h = ripTextHeight(e, label, TH_ABOVE);
    double label_h = main_h;
    int tx = left + (right - left) / 2;
    int ty = top + (bot - top) / 2 + 1 + clip_down;
    if (bs.flags & 8192) label_h = var_h;
    switch (bs.orient) {
        case 0: tx -= (int)std::floor(tw / 2); ty = top - (int)label_h - (int)label_h + 2; break;
        case 1: { double th = main_h + (main_h - var_h);
                  tx = left - bevsize - (int)tw - 8;
                  ty -= (int)std::round(th / 2) + (int)above_h - 1; } break;
        case 2: { double th = label_h;
                  tx -= (int)std::round(tw / 2) - down;
                  ty -= (int)std::round(th / 2) + (int)above_h - down; } break;
        case 3: { double th = main_h + (main_h - var_h);
                  tx = right + bevsize + 7;
                  ty -= (int)std::round(th / 2) + (int)above_h - 1; } break;
        case 4: tx -= (int)std::ceil(tw / 2); ty = bot - 2; break;
        default: break;
    }
    if (bs.flags2 & 8) tx = left + 7;
    else if (bs.flags2 & 16) tx = right - (int)tw - 7;

    /* dropshadow (bit 32) then label */
    if (bs.flags & 32) {
        e.color = (uint8_t)dback;
        drawRipText(e, tx + 1, ty + 1, label);
    }
    e.color = (uint8_t)dfore;
    drawRipText(e, tx, ty, label);

    /* hotkey underline/highlight (mouse buttons only) */
    if ((bs.flags & 1024) && ((bs.flags & 2048) || (bs.flags2 & 2))) {
        char hotchar = (char)(b.hotkey & 0xFF);
        size_t idx = label.find(hotchar);
        if (idx != std::string::npos) {
            int under_yoff = (kCharDescenders[(uint8_t)hotchar & 0xFF] == 0) ? 2 : 3;
            int hx = tx + (int)std::floor(ripTextWidth(e, label.substr(0, idx)));
            if (bs.flags2 & 2) { e.color = (uint8_t)uline; drawRipText(e, hx, ty, std::string(1, hotchar)); }
            if (bs.flags & 2048) {
                if (bs.flags & 32) { e.color = (uint8_t)dback; drawRipText(e, hx + 1, ty + under_yoff + 1, "_"); }
                e.color = (uint8_t)uline; drawRipText(e, hx, ty + under_yoff, "_");
            }
        }
    }

    if (isInverted) drawInvertedBar(e, left-bevsize, top-bevsize, right+bevsize, bot+bevsize);
}

/* Create a button record (simplified interaction hook) and return its label. */
static void splitButtonText(const std::string& text, std::string& icon,
                            std::string& label, std::string& cmd) {
    icon.clear(); label.clear(); cmd.clear();
    size_t p1 = text.find("<>");
    if (p1 == std::string::npos) { label = text; return; }
    icon = text.substr(0, p1);
    size_t p2 = text.find("<>", p1 + 2);
    if (p2 == std::string::npos) { label = text.substr(p1 + 2); return; }
    label = text.substr(p1 + 2, p2 - (p1 + 2));
    cmd = text.substr(p2 + 2);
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
/* 4-base-36-digit field (used by RIP_BUTTON_STYLE flags, a 16-bit value). */
inline int mega4(const char* s) {
    int v = 0;
    for (int i = 0; i < 4; i++) {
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

/* Circle-family radius aspect correction is defined earlier (aspectR). */

/* Execute one Level-0 command token (after the leading '!').           */
void execCommand(RipEngine& e, const char* tok, size_t len) {
    if (len == 0) return;
    size_t i = 0;
    /* optional leading level digit(s): '1'..'9' prefix = Level N.  Level-0
       commands have no digit prefix.  We implement Level 0 fully, the palette
       remap commands (Q, a), and the interaction commands (1B/1U buttons,
       1C/1P clipboard, 1I icon, 1M mouse region).  Rendering fidelity for
       buttons/icons is exact; the interaction protocol is simplified (we
       record buttons/regions for optional hit-testing, but a static render
       just draws them). */
    char cmd = tok[0];
    const char* p = tok + 1;
    size_t rem = len - 1;
    if (tok[0] >= '1' && tok[0] <= '9') {   /* Level-N prefix */
        if (len < 2) return;
        char lcmd = tok[1];
        const char* lp = tok + 2;
        size_t lrem = len - 2;
        auto lneed = [&](size_t n) { return lrem >= n; };
        /* Dispatch the interaction commands here (they share letters with
           Level-0 primitives, so they cannot fall into the shared switch).
           Palette Q/a still fall through to the shared switch below. */
        switch (lcmd) {
        case 'Q': case 'a':
            break;                      /* handled in shared switch */
        case 'B': { /* RIP_BUTTON_STYLE: 14 fields '22242222222222' (30 chars) */
            if (lneed(30)) {
                RipButtonStyle bs;
                bs.wid = mega2(lp + 0);
                bs.hgt = mega2(lp + 2);
                bs.orient = mega2(lp + 4);
                bs.flags = mega4(lp + 6);
                bs.bevsize = mega2(lp + 10);
                bs.dfore = mega2(lp + 12);
                bs.dback = mega2(lp + 14);
                bs.bright = mega2(lp + 16);
                bs.dark = mega2(lp + 18);
                bs.surface = mega2(lp + 20);
                bs.grp_no = mega2(lp + 22);
                bs.flags2 = mega2(lp + 24);
                bs.uline_col = mega2(lp + 26);
                bs.corner_col = mega2(lp + 28);
                bs.set = true;
                e.buttonStyle = bs;
            }
            return;
        }
        case 'U': { /* RIP_BUTTON: x0,y0,x1,y1,hotkey,flags (2 each, 12 chars) + text */
            if (lneed(12)) {
                int x0 = mega2(lp + 0), y0 = mega2(lp + 2);
                int bx1 = mega2(lp + 4), by1 = mega2(lp + 6);
                int hotkey = mega2(lp + 8);
                int bflags = mega2(lp + 10);
                std::string text(lp + 12, lrem - 12);
                std::string icon, label, hcmd;
                splitButtonText(text, icon, label, hcmd);

                RipButton btn;
                btn.hotkey = hotkey;
                btn.flags = bflags;
                btn.label = label;
                btn.cmdText = hcmd;
                btn.style = e.buttonStyle;
                btn.tFont = e.textFont; btn.tDir = e.textDir; btn.tScale = e.textScale;
                int bev = (btn.style.flags & 512) ? ((btn.style.bevsize > 0) ? btn.style.bevsize : 1) : 0;

                if (btn.style.flags & 128) {          /* icon button */
                    std::string fname = icon;
                    for (auto& c : fname) c = (char)toupper((unsigned char)c);
                    if (!fname.empty() && fname.find('.') == std::string::npos) fname += ".ICN";
                    auto it = e.icons.find(fname);
                    if (it != e.icons.end() && it->second.valid()) { btn.image = it->second; btn.hasImage = true; }
                }
                if ((btn.style.flags & 1) && e.clipboard.valid()) {   /* clipboard button */
                    btn.image = e.clipboard; btn.hasImage = true;
                }
                if (btn.style.wid > 0 && btn.style.hgt > 0) { bx1 = x0 + btn.style.wid; by1 = y0 + btn.style.hgt; }
                if (btn.hasImage && btn.image.valid()) { bx1 = x0 + btn.image.width; by1 = y0 + btn.image.height; }

                btn.ax1 = e.clipX0 + x0 - bev;
                btn.ay1 = e.clipY0 + y0 - bev;
                btn.ax2 = e.clipX0 + bx1 + bev;
                btn.ay2 = e.clipY0 + by1 + bev;
                if ((btn.style.flags & 1024) && (btn.style.flags & (1 + 128 + 256)))
                    e.buttons.insert(e.buttons.begin(), btn);
                drawButton(e, x0, y0, bx1, by1, btn, false);
            }
            return;
        }
        case 'C': { /* RIP_GET_IMAGE -> clipboard */
            if (lneed(9))
                e.clipboard = getImage(e, mega2(lp), mega2(lp + 2), mega2(lp + 4), mega2(lp + 6));
            return;
        }
        case 'P': { /* RIP_PUT_IMAGE from clipboard */
            if (lneed(7)) {
                WriteMode mode = (WriteMode)(mega2(lp + 4) & 7);
                putImage(e, mega2(lp), mega2(lp + 2), e.clipboard, mode);
            }
            return;
        }
        case 'I': { /* RIP_LOAD_ICON */
            if (lneed(9)) {
                int x = mega2(lp), y = mega2(lp + 2);
                WriteMode mode = (WriteMode)(mega2(lp + 4) & 7);
                int clipflag = mega2(lp + 6);
                std::string fname(lp + 9, lrem - 9);
                for (auto& c : fname) c = (char)toupper((unsigned char)c);
                if (!fname.empty() && fname.find('.') == std::string::npos) fname += ".ICN";
                auto it = e.icons.find(fname);
                if (it != e.icons.end() && it->second.valid()) {
                    putImage(e, x, y, it->second, mode);
                    if (clipflag == 1) e.clipboard = it->second;
                }
            }
            return;
        }
        case 'M': { /* RIP_MOUSE region */
            if (lneed(12)) {
                RipButton r;
                r.isButton = false;
                r.invertFlag = (mega2(lp + 8) == 1);
                r.cmdText.assign(lp + 12, lrem - 12);
                r.ax1 = e.clipX0 + mega2(lp + 0);
                r.ay1 = e.clipY0 + mega2(lp + 2);
                r.ax2 = e.clipX0 + mega2(lp + 4) - 1;
                r.ay2 = e.clipY0 + mega2(lp + 6) - 1;
                e.buttons.insert(e.buttons.begin(), r);
            }
            return;
        }
        default:
            return;   /* other Level-N (1K/1w text windows, 1G, 1D, ...) skip */
        }
        cmd = lcmd; p = lp; rem = lrem;   /* palette Q/a continue below */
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
            static const uint16_t kStyles[5] = {0xFFFF, 0xCCCC, 0xFC78, 0xF8F8, 0xFFFF};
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
    case 'E': /* erase graphics viewport */
        for (int y = e.clipY0; y <= e.clipY1; y++)
            for (int x = e.clipX0; x <= e.clipX1; x++)
                e.fb[y * kNatW + x] = e.bgColor;
        e.posX = 0; e.posY = 0;
        break;
    case 'R': /* rectangle outline */
        if (need(8)) {
            int x0=mega2(p), y0=mega2(p+2), x1=mega2(p+4), y1=mega2(p+6);
            if (x0 > x1) std::swap(x0, x1);
            if (y0 > y1) std::swap(y0, y1);
            drawRect(e, x0, y0, x1-x0+1, y1-y0+1, false);
        }
        break;
    case 'B': /* filled bar */
        if (need(8)) {
            int x0=mega2(p), y0=mega2(p+2), x1=mega2(p+4), y1=mega2(p+6);
            if (x0 > x1) std::swap(x0, x1);
            if (y0 > y1) std::swap(y0, y1);
            /* bar uses fill color/pattern */
            uint8_t saveColor = e.color; e.color = e.fillColor;
            drawRect(e, x0, y0, x1-x0+1, y1-y0+1, true);
            e.color = saveColor;
        }
        break;
    case 'C': /* circle (BGI aspect-adjusted ellipse: rx=r, ry=aspectR(r)) */
        if (need(6)) {
            int r = mega2(p+4);
            drawEllipseArc(e, mega2(p), mega2(p+2), 0, 360, r, aspectR(r));
        }
        break;
    case 'o': /* filled oval + outline (matches RIPtermJS RIP_FILLED_OVAL) */
        if (need(8)) {
            int cx = mega2(p), cy = mega2(p+2), rx = mega2(p+4), ry = mega2(p+6);
            drawFilledEllipse(e, cx, cy, rx, ry);
            drawEllipseArc(e, cx, cy, 0, 360, rx, ry);
        }
        break;
    case 'O': case 'V': /* oval / oval arc */
        if (need(12)) drawEllipseArc(e, mega2(p), mega2(p+2), mega2(p+4), mega2(p+6), mega2(p+8), mega2(p+10));
        break;
    case 'A': /* circular arc */
        if (need(10)) {
            int r = mega2(p+8);
            drawEllipseArc(e, mega2(p), mega2(p+2), mega2(p+4), mega2(p+6), r, aspectR(r));
        }
        break;
    case 'I': /* pie slice */
        if (need(10)) {
            int r = mega2(p+8);
            drawSector(e, mega2(p), mega2(p+2), mega2(p+4), mega2(p+6), r, aspectR(r));
        }
        break;
    case 'i': /* oval pie slice */
        if (need(12)) drawSector(e, mega2(p), mega2(p+2), mega2(p+4), mega2(p+6), mega2(p+8), mega2(p+10));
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
                /* then outline in draw color only if fg != bg (BGI.js _fillpoly) */
                if (e.color != e.bgColor)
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

/* Process one full RIPscrip text buffer.
   Faithful port of RIPtermJS's RIP state machine (ripterm.js ST_*).  A command
   is introduced by '!' (ST_BANG) followed by '|' (ST_RIPCMD); the command letter
   then args are split by '|'.  CRITICAL: inside an argument (ST_RIPARG) a CR or
   LF ALWAYS terminates the command (state -> ST_CR), and a '\' enters ST_BSLASH
   which is the ONLY way a literal CR/LF is embedded in an argument.  A bare '!'
   inside an argument goes to ST_RIPBANG: it is pushed, and a following '|' pops
   it and dispatches (so '!' does NOT end a command, but CR/LF DOES).  The old
   heuristic (embed CR/LF unless followed by CR/LF/'!') corrupted polygon/fill
   commands that legitimately end with "\n!" and regressed LD-JIZZ1 90.2->80.8. */
enum RipSt {
    ST_START, ST_ANSI, ST_RIPCMD, ST_RIPARG, ST_BANG, ST_BSLASH, ST_CR,
    ST_RIPBANG, ST_ANSI_ESC, ST_ANSI_CSI, ST_ANSI_RIP1, ST_ANSI_RIP2
};
struct RipCmdSpan {
    size_t endOffset = 0;
    std::string tok;
};

/* Tokenize one full RIPscrip byte buffer using the RIPtermJS state machine,
   recording each command's token and stream end byte offset. */
void tokenizeRip(const uint8_t* data, size_t len, std::vector<RipCmdSpan>& outCmds) {
    outCmds.clear();
    RipSt st = ST_START;
    bool ripEnabled = true;
    std::string cmd, args;
    auto dispatch = [&](size_t endOff) {
        if (cmd.size() >= 2) {
            std::string tok;
            tok.reserve((cmd.size() - 1) + args.size());
            tok.append(cmd, 1, std::string::npos);   /* command letter, no '!' */
            tok.append(args);
            if (!tok.empty()) outCmds.push_back({ endOff, std::move(tok) });
        }
        cmd.clear(); args.clear();
    };
    for (size_t i = 0; i < len; i++) {
        uint8_t b = data[i];
        char c = (char)b;
        switch (st) {
        case ST_START:
            cmd.clear(); args.clear();
            if ((b == '!' || b == 1 || b == 2) && ripEnabled) st = ST_BANG;
            else if (b == 27) st = ST_ANSI_ESC;
            else if (b == '\r' || b == '\n') { /* stay in ST_START */ }
            else st = ST_ANSI;
            break;
        case ST_CR:
            if (b == '\n') { /* swallow LF of CR/LF */ }
            else if ((b == '!' || b == 1 || b == 2) && ripEnabled) st = ST_BANG;
            else if (b == 27) st = ST_ANSI_ESC;
            else st = ST_ANSI;
            break;
        case ST_BANG:
            if (b == '|') { cmd.clear(); cmd.push_back('!'); st = ST_RIPCMD; }
            else st = ST_ANSI;
            break;
        case ST_RIPBANG:
            /* '!' seen in ST_RIPARG (not properly escaped). */
            if (b == '|') {
                if (!args.empty() && args.back() == '!') args.pop_back();
                dispatch(i + 1); st = ST_RIPCMD; cmd.push_back('!');
            } else {
                args.push_back(c); st = ST_RIPARG;   /* continue the arg */
            }
            break;
        case ST_ANSI:
            if (b == '\r' || b == '\n') st = ST_START;
            else if ((b == 1 || b == 2) && ripEnabled) st = ST_BANG;
            else if (b == 27) st = ST_ANSI_ESC;
            break;
        case ST_ANSI_ESC:
            if (b == '\r' || b == '\n') st = ST_START;
            else if (b == '[') st = ST_ANSI_CSI;
            else st = ST_ANSI;
            break;
        case ST_ANSI_CSI:
            if (b == '\r' || b == '\n') st = ST_START;
            else if (b == '!') st = ST_ANSI;
            else if (b == '0') { /* stay in ST_ANSI_CSI */ }
            else if (b == '1') st = ST_ANSI_RIP1;
            else if (b == '2') st = ST_ANSI_RIP2;
            else st = ST_ANSI;
            break;
        case ST_ANSI_RIP1:
            if (b == '\r' || b == '\n') st = ST_START;
            else if (b == '!') { ripEnabled = false; st = ST_ANSI; }
            else st = ST_ANSI;
            break;
        case ST_ANSI_RIP2:
            if (b == '\r' || b == '\n') st = ST_START;
            else if (b == '!') { ripEnabled = true; st = ST_ANSI; }
            else st = ST_ANSI;
            break;
        case ST_RIPCMD:
            cmd.push_back(c);
            st = (b >= '0' && b <= '9') ? ST_RIPCMD : ST_RIPARG;
            break;
        case ST_RIPARG:
            if (b == '|') { dispatch(i + 1); st = ST_RIPCMD; cmd.push_back('!'); }
            else if (b == '\r' || b == '\n') { dispatch(i + 1); st = ST_CR; }
            else if (b == '!') { args.push_back(c); st = ST_RIPBANG; }
            else if (b == '\\') { st = ST_BSLASH; }
            else args.push_back(c);
            break;
        case ST_BSLASH:
            if (b != '\r' && b != '\n') { args.push_back(c); st = ST_RIPARG; }
            /* CR/LF after '\' are dropped (the escape consumed them) */
            break;
        }
    }
    if (st == ST_RIPARG || st == ST_RIPBANG || st == ST_RIPCMD) dispatch(len);
}

/* Stretch native 640x350 indexed framebuffer -> 640x400 BGRA. */
void stretchToBgra(const RipEngine& eng, std::vector<uint8_t>& outPixels) {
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
}

struct RipSnap {
    size_t cmdIdx = 0;
    RipEngine eng;
};

struct RipPlaybackImpl {
    size_t rawSize = 0;
    std::vector<RipCmdSpan> cmds;
    RipEngine eng;
    size_t cmdPos = 0;
    size_t streamPos = 0;
    std::vector<RipSnap> snaps;
};

int seekRipToCmd(RipPlaybackImpl* d, size_t targetCmd, size_t newStreamPos,
                 std::vector<uint8_t>& outPixels, bool forceStretch) {
    if (targetCmd > d->cmds.size()) targetCmd = d->cmds.size();
    d->streamPos = (newStreamPos > d->rawSize) ? d->rawSize : newStreamPos;
    if (targetCmd == d->cmdPos) {
        if (forceStretch) stretchToBgra(d->eng, outPixels);
        return 0;
    }
    if (targetCmd < d->cmdPos) {
        d->eng.reset();
        d->cmdPos = 0;
        /* Restore nearest snapshot <= targetCmd for fast backward dragging. */
        for (size_t i = d->snaps.size(); i > 0; i--) {
            if (d->snaps[i - 1].cmdIdx <= targetCmd) {
                d->eng = d->snaps[i - 1].eng;
                d->cmdPos = d->snaps[i - 1].cmdIdx;
                break;
            }
        }
    }
    for (size_t k = d->cmdPos; k < targetCmd; k++) {
        const std::string& tok = d->cmds[k].tok;
        execCommand(d->eng, tok.data(), tok.size());
    }
    d->cmdPos = targetCmd;
    stretchToBgra(d->eng, outPixels);
    return 1;
}

} /* namespace */

struct RipPlayback {
    RipPlaybackImpl impl;
};

/* Render a whole .rip byte stream (data/len) into a 640x400 BGRA raster.
   On success returns 1, sets *outW/*outH and fills outPixels
   (width*height*4 bytes, BGRA, top-down). */
int retro_rip_render(const uint8_t* data, size_t len,
                     std::vector<uint8_t>& outPixels, int* outW, int* outH) {
    if (!data || len == 0) return 0;

    std::vector<RipCmdSpan> cmds;
    tokenizeRip(data, len, cmds);
    RipEngine eng;
    eng.reset();
    for (const auto& c : cmds)
        execCommand(eng, c.tok.data(), c.tok.size());

    stretchToBgra(eng, outPixels);
    *outW = kOutW;
    *outH = kOutH;
    return 1;
}

RipPlayback* retro_rip_create(const uint8_t* data, size_t len,
                              std::vector<uint8_t>& outPixels, int* outW, int* outH) {
    if (!data || len == 0) return nullptr;
    RipPlayback* p = new RipPlayback();
    RipPlaybackImpl* d = &p->impl;
    d->rawSize = len;
    tokenizeRip(data, len, d->cmds);
    d->eng.reset();
    const size_t n = d->cmds.size();
    const size_t snapStep = (n >= 64) ? (n / 16) : 0;
    for (size_t k = 0; k < n; k++) {
        execCommand(d->eng, d->cmds[k].tok.data(), d->cmds[k].tok.size());
        if (snapStep > 0 && ((k + 1) % snapStep) == 0 && (k + 1) < n) {
            RipSnap s;
            s.cmdIdx = k + 1;
            s.eng = d->eng;
            d->snaps.push_back(std::move(s));
        }
    }
    d->cmdPos = n;
    d->streamPos = len;
    stretchToBgra(d->eng, outPixels);
    *outW = kOutW;
    *outH = kOutH;
    return p;
}

void retro_rip_destroy(RipPlayback* p) {
    delete p;
}

int retro_rip_get_frame_count(const RipPlayback* p) {
    return p ? (int)p->impl.cmds.size() : 0;
}

size_t retro_rip_get_stream_pos(const RipPlayback* p) {
    return p ? p->impl.streamPos : 0;
}

size_t retro_rip_get_stream_size(const RipPlayback* p) {
    return p ? p->impl.rawSize : 0;
}

int retro_rip_advance_to_byte(RipPlayback* p, size_t targetByte,
                                std::vector<uint8_t>& outPixels) {
    if (!p) return 0;
    RipPlaybackImpl* d = &p->impl;
    if (targetByte > d->rawSize) targetByte = d->rawSize;
    size_t targetCmd = d->cmdPos;
    while (targetCmd < d->cmds.size() && d->cmds[targetCmd].endOffset <= targetByte)
        targetCmd++;
    /* Flush any trailing commands on reaching end-of-stream. */
    if (targetByte >= d->rawSize) targetCmd = d->cmds.size();
    return seekRipToCmd(d, targetCmd, targetByte, outPixels, false);
}

void retro_rip_seek_byte(RipPlayback* p, size_t targetByte,
                         std::vector<uint8_t>& outPixels) {
    if (!p) return;
    RipPlaybackImpl* d = &p->impl;
    if (targetByte > d->rawSize) targetByte = d->rawSize;
    auto it = std::upper_bound(
        d->cmds.begin(), d->cmds.end(), targetByte,
        [](size_t byteOff, const RipCmdSpan& s) { return byteOff < s.endOffset; });
    size_t targetCmd = (size_t)(it - d->cmds.begin());
    if (targetByte >= d->rawSize) targetCmd = d->cmds.size();
    seekRipToCmd(d, targetCmd, targetByte, outPixels, true);
}

void retro_rip_seek_frame(RipPlayback* p, int frame,
                          std::vector<uint8_t>& outPixels) {
    if (!p) return;
    RipPlaybackImpl* d = &p->impl;
    if (d->cmds.empty()) {
        seekRipToCmd(d, 0, d->rawSize, outPixels, true);
        return;
    }
    if (frame < 0) frame = 0;
    if (frame >= (int)d->cmds.size()) frame = (int)d->cmds.size() - 1;
    size_t targetCmd = (size_t)frame + 1;
    size_t bytePos = (targetCmd == d->cmds.size())
        ? d->rawSize
        : d->cmds[targetCmd - 1].endOffset;
    seekRipToCmd(d, targetCmd, bytePos, outPixels, true);
}
