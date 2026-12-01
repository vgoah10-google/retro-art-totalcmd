/* retroview.c - RetroArtView, a Total Commander Lister (WLX) plugin.
 *
 * Renders retro art files (NFO / ANS / XBin / RIP / CAST) as a zoomable
 * image using the shared RetroArtCore engine. The core produces a unified
 * BGRA pixel framebuffer; this plugin blits it to a Win32 window with
 * StretchBlt (HALFTONE when shrinking, COLORONCOLOR when enlarging to keep
 * pixel art crisp), with scrollbars, mouse-wheel zoom and animation via a
 * WM_TIMER that drives retro_tick().
 *
 * Implements the WLX v2.13 interface (Unicode + ANSI).
 * Build: see build.bat
 */
#include <windows.h>
#include <commctrl.h>
#include <wchar.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "listplug.h"
#include "retro_core.h"

/* ------------------------------------------------------------------ */
/* Config                                                              */
/* ------------------------------------------------------------------ */
#define TOOLBAR_H      28
#define MIN_ZOOM       0.05
#define MAX_ZOOM       20.0
#define ANIM_TIMER_ID  1
#define ANIM_INTERVAL  16   /* ms — ~60 FPS for animation */

/* Toolbar IDs */
#define IDC_ZOOMOUT   100
#define IDC_ZOOMRESET 101
#define IDC_ZOOMIN    102
#define IDC_FIT       103
#define IDC_START     104
#define IDC_STOP      105
#define IDC_SPEED     106
#define IDC_SEEK      107

static const wchar_t* g_className = L"RetroArtViewWnd";
/* The ini file the plugin actually reads. Per the TC plugin guide, settings
   live in the "default ini name" passed to ListSetDefaultParams (usually the
   TC wincmd.ini). A plugin-local RetroArtView.ini next to the DLL, when
   present, takes precedence. */
static char   g_iniName[MAX_PATH] = {0};      /* TC default ini (wincmd.ini) */
static char   g_pluginIni[MAX_PATH] = {0};    /* plugin dir \ RetroArtView.ini */
static char   g_configIni[MAX_PATH] = {0};    /* the one we actually use */
static BOOL   g_configResolved = FALSE;
static BOOL   g_classRegistered = FALSE;

typedef struct {
    BOOL     center;
    COLORREF bg;
    COLORREF fg;
    BOOL     fitDefault;
    double   speed;
} CONFIG;

static unsigned parseHex(const char* s) {
    unsigned v = 0;
    for (int i = 0; s[i] && i < 6; i++) {
        char c = s[i]; int d;
        if (c >= '0' && c <= '9') d = c - '0';
        else if (c >= 'a' && c <= 'f') d = c - 'a' + 10;
        else if (c >= 'A' && c <= 'F') d = c - 'A' + 10;
        else break;
        v = (v << 4) | d;
    }
    return v;
}

/* Parse a colour value: decimal 0..16777215 or RRGGBB hex. Returns def on
   any parse failure. */
static COLORREF parseColor(const char* s, COLORREF def) {
    if (!s || !*s) return def;
    /* Decimal? */
    char* end = NULL;
    long dv = strtol(s, &end, 10);
    if (end != s && *end == '\0' && dv >= 0) {
        return RGB((dv >> 16) & 0xFF, (dv >> 8) & 0xFF, dv & 0xFF);
    }
    /* Hex RRGGBB? */
    unsigned v = parseHex(s);
    if (v) return RGB((v >> 16) & 0xFF, (v >> 8) & 0xFF, v & 0xFF);
    return def;
}

/* Read a colour from the TC wincmd.ini [Lister] section. TC itself uses
   BackColor / TextColor, but some configs / older builds use BgColor / FgColor
   (or the plugin's own [Settings] keys). We accept both spellings. */
/* Resolve which ini file to read. Per the TC plugin guide, settings live in
   the "default ini name" (wincmd.ini). A plugin-local RetroArtView.ini next
   to the DLL takes precedence when present. */
static void resolveConfigIni(void) {
    if (g_configResolved) return;
    g_configResolved = TRUE;
    const char* use = g_iniName;
    if (g_pluginIni[0]) {
        /* Only prefer the plugin ini if it actually exists. */
        if (GetFileAttributesA(g_pluginIni) != INVALID_FILE_ATTRIBUTES)
            use = g_pluginIni;
    }
    strncpy(g_configIni, use, MAX_PATH - 1);
    g_configIni[MAX_PATH - 1] = '\0';
}

/* Read a colour from the plugin's own [Settings] section. Accepts
   Background/Text and BgColor/FgColor aliases. */
static COLORREF readPluginColor(const char* key, const char* alt, COLORREF def) {
    char buf[32] = {0};
    if (GetPrivateProfileStringA("Settings", key, "", buf, sizeof(buf), g_configIni) && buf[0])
        return parseColor(buf, def);
    buf[0] = 0;
    if (GetPrivateProfileStringA("Settings", alt, "", buf, sizeof(buf), g_configIni) && buf[0])
        return parseColor(buf, def);
    return def;
}

static CONFIG loadConfig(void) {
    resolveConfigIni();
    CONFIG c;
    c.center = (GetPrivateProfileIntA("Settings", "Center", 1, g_configIni) != 0);
    c.fitDefault = (GetPrivateProfileIntA("Settings", "FitToWindow", 0, g_pluginIni) != 0);
    /* Initial playback speed (default 1). */
    c.speed = 1.0;
    {
        char buf[16] = {0};
        if (GetPrivateProfileStringA("Settings", "Speed", "1", buf, sizeof(buf), g_configIni) && buf[0]) {
            double s = atof(buf);
            if (s >= 0.5 && s <= 4.0) c.speed = s;
        }
    }
    /* Background / foreground: from the plugin ini only. If unset, the
       canvas outside the art is the default white window background (and the
       text default is black), so no Lister colour is read. */
    c.bg = readPluginColor("Background", "BgColor", RGB(255, 255, 255));
    c.fg = readPluginColor("Text", "FgColor", RGB(0, 0, 0));
    return c;
}

/* ------------------------------------------------------------------ */
/* Per-window state                                                    */
/* ------------------------------------------------------------------ */

typedef struct {
    RetroContext* core;

    CONFIG  cfg;

    /* Off-screen raster (DIB) */
    HDC     memDC;
    HBITMAP memBmp;
    HBITMAP oldBmp;
    int     bmpW, bmpH;        /* full raster size in pixels */
    void*   bmpBits;           /* DIB section bits (BGRA) */

    /* View state */
    BOOL    fit;
    double  zoom;
    int     topLine, leftCol;  /* scroll position in raster pixels */
    int     visW, visH;        /* visible raster area in px */
    BOOL    hasVScroll, hasHScroll;

    /* Animation */
    BOOL    animating;
    ULONGLONG lastTick;
    double  speed;           /* playback speed multiplier (0.5, 1, 2, 4) */
    BOOL    animCtlShown;    /* whether the animation controls are visible */

    /* Toolbar */
    HWND    btnOut, btnReset, btnIn, btnFit;
    HWND    btnStart, btnStop, btnSpeed, seekbar;
    int     lastSeekPos;

    HBRUSH  bgBrush;

    /* Persistent double-buffer (avoids flicker during scroll/zoom). */
    HDC     backDC;
    HBITMAP backBmp, backOld;
    int     backW, backH;
} VIEW;

#define GETPV(hwnd) ((VIEW*)GetWindowLongPtrW((hwnd), GWLP_USERDATA))

/* ------------------------------------------------------------------ */
/* Raster: re-render core's BGRA into the DIB                          */
/* ------------------------------------------------------------------ */

static void freeRaster(VIEW* v) {
    if (v->memDC) {
        if (v->oldBmp) SelectObject(v->memDC, v->oldBmp);
        v->oldBmp = NULL;
    }
    if (v->memBmp) { DeleteObject(v->memBmp); v->memBmp = NULL; }
    if (v->memDC)  { DeleteDC(v->memDC); v->memDC = NULL; }
    v->bmpW = v->bmpH = 0;
    v->bmpBits = NULL;
}

/* Build the DIB from the core's current framebuffer. */
static BOOL buildRaster(HWND hwnd, VIEW* v) {
    if (!v->core) return FALSE;
    int w = retro_get_width(v->core);
    int h = retro_get_height(v->core);
    const uint8_t* px = retro_get_pixels(v->core);
    if (w <= 0 || h <= 0 || !px) return FALSE;

    /* Reuse the DIB across frames (only rebuild when the size changes);
       per-frame CreateDIBSection on a large canvas (e.g. 32 MB) causes
       allocation churn, stutter and visible flicker. */
    if (!v->memDC || v->bmpW != w || v->bmpH != h) {
        freeRaster(v);
        HDC screen = GetDC(hwnd);
        v->memDC = CreateCompatibleDC(screen);
        BITMAPINFO bi;
        memset(&bi, 0, sizeof(bi));
        bi.bmiHeader.biSize        = sizeof(bi.bmiHeader);
        bi.bmiHeader.biWidth       = w;
        bi.bmiHeader.biHeight      = -h;      /* top-down */
        bi.bmiHeader.biPlanes      = 1;
        bi.bmiHeader.biBitCount    = 32;
        bi.bmiHeader.biCompression = BI_RGB;
        v->memBmp = CreateDIBSection(v->memDC, &bi, DIB_RGB_COLORS, &v->bmpBits, NULL, 0);
        if (!v->memBmp) { ReleaseDC(hwnd, screen); return FALSE; }
        v->oldBmp = (HBITMAP)SelectObject(v->memDC, v->memBmp);
        v->bmpW = w;
        v->bmpH = h;
        ReleaseDC(hwnd, screen);
    }

    /* Copy core BGRA -> DIB BGRA (both are 32bpp BGRA). */
    memcpy(v->bmpBits, px, (size_t)w * h * 4);
    return TRUE;
}

/* ------------------------------------------------------------------ */
/* View layout / scroll                                                */
/* ------------------------------------------------------------------ */

static void updateScrollbars(HWND hwnd, VIEW* v) {
    RECT rc; GetClientRect(hwnd, &rc);
    int availW = rc.right - rc.left;
    int availH = rc.bottom - rc.top - TOOLBAR_H;
    if (availW < 1) availW = 1;
    if (availH < 1) availH = 1;

    if (v->fit || !v->memDC) {
        v->hasVScroll = v->hasHScroll = FALSE;
        v->visW = v->bmpW;
        v->visH = v->bmpH;
        v->topLine = v->leftCol = 0;
    } else {
        v->visW = (int)(availW / v->zoom);
        v->visH = (int)(availH / v->zoom);
        v->hasVScroll = v->bmpH > v->visH;
        v->hasHScroll = v->bmpW > v->visW;
        int maxT = v->bmpH - v->visH; if (maxT < 0) maxT = 0;
        int maxL = v->bmpW - v->visW; if (maxL < 0) maxL = 0;
        if (v->topLine > maxT) v->topLine = maxT;
        if (v->topLine < 0) v->topLine = 0;
        if (v->leftCol > maxL) v->leftCol = maxL;
        if (v->leftCol < 0) v->leftCol = 0;
    }

    SCROLLINFO si; memset(&si, 0, sizeof(si));
    si.cbSize = sizeof(si); si.fMask = SIF_RANGE | SIF_PAGE | SIF_POS;
    si.nMin = 0; si.nMax = v->bmpH - 1; si.nPage = (UINT)v->visH; si.nPos = v->topLine;
    SetScrollInfo(hwnd, SB_VERT, &si, TRUE);
    ShowScrollBar(hwnd, SB_VERT, v->hasVScroll);

    memset(&si, 0, sizeof(si));
    si.cbSize = sizeof(si); si.fMask = SIF_RANGE | SIF_PAGE | SIF_POS;
    si.nMin = 0; si.nMax = v->bmpW - 1; si.nPage = (UINT)v->visW; si.nPos = v->leftCol;
    SetScrollInfo(hwnd, SB_HORZ, &si, TRUE);
    ShowScrollBar(hwnd, SB_HORZ, v->hasHScroll);
}

static void computeFitZoom(HWND hwnd, VIEW* v) {
    RECT rc; GetClientRect(hwnd, &rc);
    int availW = rc.right - rc.left;
    int availH = rc.bottom - rc.top - TOOLBAR_H;
    if (availW < 8) availW = 8;
    if (availH < 8) availH = 8;
    if (v->bmpW <= 0 || v->bmpH <= 0) { v->zoom = 1.0; return; }
    double sx = (double)availW / v->bmpW;
    double sy = (double)availH / v->bmpH;
    v->zoom = (sx < sy) ? sx : sy;
    if (v->zoom < MIN_ZOOM) v->zoom = MIN_ZOOM;
    if (v->zoom > MAX_ZOOM) v->zoom = MAX_ZOOM;
}

static void rebuildView(HWND hwnd, VIEW* v) {
    if (v->fit) computeFitZoom(hwnd, v);
    buildRaster(hwnd, v);
    updateScrollbars(hwnd, v);
    InvalidateRect(hwnd, NULL, TRUE);
}

/* ------------------------------------------------------------------ */
/* Paint                                                               */
/* ------------------------------------------------------------------ */

/* Choose a stretch mode that avoids sharp geometric distortion: use crisp
   COLORONCOLOR for (near-)integer scales (keeps pixel art sharp) and smooth
   HALFTONE otherwise (non-integer scales would otherwise produce jagged,
   uneven pixels). */
static void setStretchMode(HDC dc, double z) {
    int ri = (int)(z + 0.5);
    if (z >= 1.0 && fabs(z - ri) < 0.01) SetStretchBltMode(dc, COLORONCOLOR);
    else SetStretchBltMode(dc, HALFTONE);
    SetBrushOrgEx(dc, 0, 0, NULL);
}

/* Ensure the persistent back buffer matches the client size. */
static BOOL ensureBackBuffer(HWND hwnd, VIEW* v, int w, int h) {
    if (v->backDC && v->backW == w && v->backH == h) return TRUE;
    if (v->backDC) {
        if (v->backOld) SelectObject(v->backDC, v->backOld);
        if (v->backBmp) DeleteObject(v->backBmp);
        DeleteDC(v->backDC);
        v->backDC = NULL; v->backBmp = NULL; v->backOld = NULL;
    }
    if (w < 1) w = 1;
    if (h < 1) h = 1;
    HDC screen = GetDC(hwnd);
    v->backDC = CreateCompatibleDC(screen);
    v->backBmp = CreateCompatibleBitmap(screen, w, h);
    v->backOld = (HBITMAP)SelectObject(v->backDC, v->backBmp);
    ReleaseDC(hwnd, screen);
    v->backW = w; v->backH = h;
    return v->backDC != NULL;
}

static void paint(HWND hwnd, VIEW* v) {
    PAINTSTRUCT ps;
    HDC dc = BeginPaint(hwnd, &ps);
    RECT rc; GetClientRect(hwnd, &rc);
    int viewX = 0, viewY = TOOLBAR_H;
    int viewW = rc.right - rc.left;
    int viewH = (rc.bottom - rc.top) - TOOLBAR_H;
    if (viewW < 1) viewW = 1;
    if (viewH < 1) viewH = 1;

    /* Draw into the persistent back buffer, then blit once (no flicker). */
    if (!ensureBackBuffer(hwnd, v, rc.right - rc.left, rc.bottom - rc.top)) {
        FillRect(dc, &rc, v->bgBrush);
        EndPaint(hwnd, &ps);
        return;
    }
    HDC bdc = v->backDC;
    FillRect(bdc, &rc, v->bgBrush);
    if (!v->memDC || v->bmpW <= 0 || v->bmpH <= 0) {
        BitBlt(dc, 0, 0, rc.right - rc.left, rc.bottom - rc.top, bdc, 0, 0, SRCCOPY);
        EndPaint(hwnd, &ps);
        return;
    }

    if (v->fit) {
        double sx = (double)viewW / v->bmpW;
        double sy = (double)viewH / v->bmpH;
        double s = (sx < sy) ? sx : sy;
        int dstW = (int)(v->bmpW * s + 0.5);
        int dstH = (int)(v->bmpH * s + 0.5);
        if (dstW < 1) dstW = 1;
        if (dstH < 1) dstH = 1;
        int ox = v->cfg.center ? (viewW - dstW) / 2 : 0;
        int oy = v->cfg.center ? (viewH - dstH) / 2 : 0;
        if (ox < 0) ox = 0;
        if (oy < 0) oy = 0;
        setStretchMode(bdc, s);
        StretchBlt(bdc, ox, viewY + oy, dstW, dstH, v->memDC, 0, 0, v->bmpW, v->bmpH, SRCCOPY);
    } else {
        int srcX = v->leftCol, srcY = v->topLine;
        int srcW = v->visW, srcH = v->visH;
        if (srcX + srcW > v->bmpW) srcW = v->bmpW - srcX;
        if (srcY + srcH > v->bmpH) srcH = v->bmpH - srcY;
        if (srcW < 1) srcW = 1;
        if (srcH < 1) srcH = 1;
        int dstW = (int)(srcW * v->zoom + 0.5);
        int dstH = (int)(srcH * v->zoom + 0.5);
        if (dstW < 1) dstW = 1;
        if (dstH < 1) dstH = 1;
        int dx = viewX, dy = viewY;
        if (v->cfg.center) {
            if (dstW < viewW) dx = viewX + (viewW - dstW) / 2;
            if (dstH < viewH) dy = viewY + (viewH - dstH) / 2;
        }
        setStretchMode(bdc, v->zoom);
        StretchBlt(bdc, dx, dy, dstW, dstH, v->memDC, srcX, srcY, srcW, srcH, SRCCOPY);
    }
    BitBlt(dc, 0, 0, rc.right - rc.left, rc.bottom - rc.top, bdc, 0, 0, SRCCOPY);
    EndPaint(hwnd, &ps);
}

/* ------------------------------------------------------------------ */
/* Toolbar                                                             */
/* ------------------------------------------------------------------ */

static void updateToolbar(VIEW* v) {
    if (v->btnOut)  SetWindowTextW(v->btnOut,  L"\x2212");
    if (v->btnIn)   SetWindowTextW(v->btnIn,   L"+");
    if (v->btnFit)  SetWindowTextW(v->btnFit,  v->fit ? L"Fit" : L"1:1");
    if (v->btnReset) {
        wchar_t t[16];
        if (v->fit) swprintf(t, 16, L"Auto");
        else swprintf(t, 16, L"%d%%", (int)(v->zoom * 100 + 0.5));
        SetWindowTextW(v->btnReset, t);
    }
    /* Single play/pause toggle: shows ▶ when paused, ⏸ (or ⏹) when playing. */
    if (v->btnStart) SetWindowTextW(v->btnStart, v->animating ? L"\x23F8" : L"\x25B6");
    if (v->btnSpeed) {
        wchar_t t[16];
        if (v->speed >= 1.0) swprintf(t, 16, L"x%d", (int)(v->speed + 0.5));
        else swprintf(t, 16, L"x%.1f", v->speed);
        SetWindowTextW(v->btnSpeed, t);
    }
}

static void layoutToolbar(HWND hwnd, VIEW* v) {
    if (!v->btnOut) return;
    RECT rc; GetClientRect(hwnd, &rc);
    int avail = rc.right - rc.left;
    int y = 2, x = 4, w;
    w = 26; MoveWindow(v->btnOut, x, y, w, TOOLBAR_H - 6, TRUE); x += w + 4;
    w = 46; MoveWindow(v->btnReset, x, y, w, TOOLBAR_H - 6, TRUE); x += w + 4;
    w = 26; MoveWindow(v->btnIn, x, y, w, TOOLBAR_H - 6, TRUE); x += w + 4;
    w = 46; MoveWindow(v->btnFit, x, y, w, TOOLBAR_H - 6, TRUE); x += w + 4;

    /* Animation controls, right-aligned: Start, Stop, Speed, time bar. */
    if (v->animCtlShown) {
        int cw = 26, sw = 40;
        int rx = avail - 4;
        /* Time bar takes remaining width on the right of the zoom buttons. */
        int barW = 120;
        if (barW > avail - x - 4 - (cw * 2 + sw + 8)) barW = avail - x - 4 - (cw * 2 + sw + 8);
        if (barW < 40) barW = 40;
        rx -= barW; MoveWindow(v->seekbar, rx, y, barW, TOOLBAR_H - 6, TRUE); rx -= 4;
        rx -= sw;   MoveWindow(v->btnSpeed, rx, y, sw, TOOLBAR_H - 6, TRUE); rx -= 4;
        rx -= cw;   MoveWindow(v->btnStart, rx, y, cw, TOOLBAR_H - 6, TRUE);
    }
}

static WNDPROC g_origBtnProc = NULL;
static LRESULT CALLBACK BtnProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
    if (msg == WM_KEYDOWN && wParam == VK_ESCAPE)
        return SendMessageW(GetParent(hwnd), msg, wParam, lParam);
    return CallWindowProcW(g_origBtnProc, hwnd, msg, wParam, lParam);
}

static void createToolbar(HWND hwnd, VIEW* v) {
    DWORD style = WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON;
    HFONT gui = (HFONT)GetStockObject(DEFAULT_GUI_FONT);
    v->btnOut   = CreateWindowExW(0, L"BUTTON", L"\x2212", style, 0,0,0,0, hwnd, (HMENU)(INT_PTR)IDC_ZOOMOUT,   GetModuleHandleW(NULL), NULL);
    v->btnReset = CreateWindowExW(0, L"BUTTON", L"100%",   style, 0,0,0,0, hwnd, (HMENU)(INT_PTR)IDC_ZOOMRESET, GetModuleHandleW(NULL), NULL);
    v->btnIn    = CreateWindowExW(0, L"BUTTON", L"+",      style, 0,0,0,0, hwnd, (HMENU)(INT_PTR)IDC_ZOOMIN,    GetModuleHandleW(NULL), NULL);
    v->btnFit   = CreateWindowExW(0, L"BUTTON", L"Fit",    style, 0,0,0,0, hwnd, (HMENU)(INT_PTR)IDC_FIT,       GetModuleHandleW(NULL), NULL);
    HWND btns[4] = { v->btnOut, v->btnReset, v->btnIn, v->btnFit };
    for (int i = 0; i < 4; i++) {
        if (!btns[i]) continue;
        SendMessageW(btns[i], WM_SETFONT, (WPARAM)gui, TRUE);
        if (!g_origBtnProc) g_origBtnProc = (WNDPROC)GetWindowLongPtrW(btns[i], GWLP_WNDPROC);
        SetWindowLongPtrW(btns[i], GWLP_WNDPROC, (LONG_PTR)BtnProc);
    }

    /* Animation controls, only created when the document is animated. */
    v->animCtlShown = v->core && retro_is_animated(v->core);
    if (v->animCtlShown) {
        /* Single play/pause toggle button (no separate Stop). */
        v->btnStart = CreateWindowExW(0, L"BUTTON", L"\x25B6", style, 0,0,0,0, hwnd, (HMENU)(INT_PTR)IDC_START, GetModuleHandleW(NULL), NULL);
        v->btnStop  = NULL;
        v->btnSpeed = CreateWindowExW(0, L"BUTTON", L"x1",    style, 0,0,0,0, hwnd, (HMENU)(INT_PTR)IDC_SPEED, GetModuleHandleW(NULL), NULL);
        v->seekbar  = CreateWindowExW(0, TRACKBAR_CLASSW, L"",
                                      WS_CHILD | WS_VISIBLE | TBS_HORZ | TBS_AUTOTICKS,
                                      0,0,0,0, hwnd, (HMENU)(INT_PTR)IDC_SEEK, GetModuleHandleW(NULL), NULL);
        HWND actl[2] = { v->btnStart, v->btnSpeed };
        for (int i = 0; i < 2; i++) {
            if (!actl[i]) continue;
            SendMessageW(actl[i], WM_SETFONT, (WPARAM)gui, TRUE);
            if (!g_origBtnProc) g_origBtnProc = (WNDPROC)GetWindowLongPtrW(actl[i], GWLP_WNDPROC);
            SetWindowLongPtrW(actl[i], GWLP_WNDPROC, (LONG_PTR)BtnProc);
        }
        SendMessageW(v->seekbar, WM_SETFONT, (WPARAM)gui, TRUE);
        SendMessageW(v->seekbar, TBM_SETRANGE, TRUE, MAKELPARAM(0, 1000));
        SendMessageW(v->seekbar, TBM_SETTICFREQ, 100, 0);
        SendMessageW(v->seekbar, TBM_SETPOS, TRUE, 0);
    }

    layoutToolbar(hwnd, v);
    updateToolbar(v);
}

static void setZoom(VIEW* v, double z) {
    v->fit = FALSE;
    v->zoom = z;
    if (v->zoom < MIN_ZOOM) v->zoom = MIN_ZOOM;
    if (v->zoom > MAX_ZOOM) v->zoom = MAX_ZOOM;
}

/* Toggle fit-to-window. When turning fit OFF we always return to 1:1 (100%%)
   so the user gets the true pixel size back. The last fit/1:1 choice is
   remembered in the plugin's own ini (never the TC wincmd.ini) so the next
   window opens in the same mode. */
static void toggleFit(HWND hwnd, VIEW* v) {
    v->fit = !v->fit;
    v->zoom = 1.0;   /* reset to 1:1; computeFitZoom overrides if fit */
    if (g_pluginIni[0]) {
        char buf[8];
        sprintf(buf, "%d", v->fit ? 1 : 0);
        WritePrivateProfileStringA("Settings", "FitToWindow", buf, g_pluginIni);
    }
    rebuildView(hwnd, v);
    updateToolbar(v);
}

/* ------------------------------------------------------------------ */
/* Animation                                                           */
/* ------------------------------------------------------------------ */

static void startAnimation(HWND hwnd, VIEW* v) {
    if (!v->core || !retro_is_animated(v->core)) return;
    v->animating = TRUE;
    v->lastTick = GetTickCount64();
    SetTimer(hwnd, ANIM_TIMER_ID, ANIM_INTERVAL, NULL);
    updateToolbar(v);
}

static void stopAnimation(HWND hwnd, VIEW* v) {
    if (v->animating) { KillTimer(hwnd, ANIM_TIMER_ID); v->animating = FALSE; }
    updateToolbar(v);
}

/* Update the time bar from the core's play position. */
static void updateSeek(VIEW* v) {
    if (!v->seekbar) return;
    double p = v->core ? retro_get_percent(v->core) : 0.0;
    if (p < 0) p = 0; if (p > 1) p = 1;
    int pos = (int)(p * 1000);
    if (pos == v->lastSeekPos) return;   /* avoid redrawing the thumb every tick */
    v->lastSeekPos = pos;
    SendMessageW(v->seekbar, TBM_SETPOS, TRUE, (LPARAM)pos);
}

/* ------------------------------------------------------------------ */
/* Clipboard / search                                                  */
/* ------------------------------------------------------------------ */

static void copyAll(HWND hwnd, VIEW* v) {
    if (!v->core || retro_get_cols(v->core) <= 0) return;
    int cols = retro_get_cols(v->core), rows = retro_get_rows(v->core);
    size_t cap = (size_t)rows * (cols + 2) + 16;
    char* buf = (char*)malloc(cap);
    if (!buf) return;
    size_t used = 0;
    for (int r = 0; r < rows && used + cols + 2 < cap; r++) {
        for (int c = 0; c < cols; c++) {
            uint8_t code, fg, bg;
            retro_get_cell(v->core, c, r, &code, &fg, &bg);
            buf[used++] = (char)code;
        }
        buf[used++] = '\r'; buf[used++] = '\n';
    }
    buf[used] = '\0';
    if (OpenClipboard(hwnd)) {
        EmptyClipboard();
        HGLOBAL hg = GlobalAlloc(GMEM_MOVEABLE, used + 1);
        if (hg) {
            char* dst = (char*)GlobalLock(hg);
            if (dst) { memcpy(dst, buf, used); dst[used] = '\0'; GlobalUnlock(hg); SetClipboardData(CF_TEXT, hg); }
            else GlobalFree(hg);
        }
        CloseClipboard();
    }
    free(buf);
}

static int doSearch(HWND hwnd, VIEW* v, const wchar_t* needle, int params) {
    if (!v->core || !needle || !*needle) return 0;
    int nlen = (int)wcslen(needle);
    int cols = retro_get_cols(v->core), rows = retro_get_rows(v->core);
    int startRow = (params & lcs_findfirst) ? 0 : v->topLine;
    int backwards = (params & lcs_backwards) != 0;
    if (!backwards) {
        for (int r = startRow; r < rows; r++) {
            for (int c = 0; c + nlen <= cols; c++) {
                int match = 1;
                for (int k = 0; k < nlen; k++) {
                    uint8_t code, fg, bg;
                    retro_get_cell(v->core, c + k, r, &code, &fg, &bg);
                    if (code != needle[k]) { match = 0; break; }
                }
                if (match) { v->topLine = r * retro_get_font_height(v->core); updateScrollbars(hwnd, v); InvalidateRect(hwnd, NULL, TRUE); return 1; }
            }
        }
    } else {
        for (int r = startRow; r >= 0; r--) {
            for (int c = cols - nlen; c >= 0; c--) {
                int match = 1;
                for (int k = 0; k < nlen; k++) {
                    uint8_t code, fg, bg;
                    retro_get_cell(v->core, c + k, r, &code, &fg, &bg);
                    if (code != needle[k]) { match = 0; break; }
                }
                if (match) { v->topLine = r * retro_get_font_height(v->core); updateScrollbars(hwnd, v); InvalidateRect(hwnd, NULL, TRUE); return 1; }
            }
        }
    }
    return 0;
}

/* ------------------------------------------------------------------ */
/* Window procedure                                                    */
/* ------------------------------------------------------------------ */

static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    VIEW* v = GETPV(hwnd);
    switch (msg) {
    case WM_CREATE: {
        CREATESTRUCTW* cs = (CREATESTRUCTW*)lParam;
        v = (VIEW*)cs->lpCreateParams;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)v);
        v->bgBrush = CreateSolidBrush(v->cfg.bg);
        createToolbar(hwnd, v);
        return 0;
    }
    case WM_PAINT: paint(hwnd, v); return 0;
    case WM_ERASEBKGND: return 1;
    case WM_SIZE:
        if (v) { layoutToolbar(hwnd, v); rebuildView(hwnd, v); }
        return 0;
    case WM_TIMER:
        if (v && wParam == ANIM_TIMER_ID && v->animating) {
            ULONGLONG now = GetTickCount64();
            double dt = (double)(now - v->lastTick) / 1000.0;
            v->lastTick = now;
            int t = retro_tick(v->core, dt * v->speed);
            if (t) {
                buildRaster(hwnd, v);
                /* Invalidate only the content area (below the toolbar).
                   Invalidating the whole client also redraws the toolbar
                   background every frame, which makes the play button and
                   the seek bar flicker. */
                RECT rr; GetClientRect(hwnd, &rr);
                if (rr.bottom > TOOLBAR_H) rr.top = TOOLBAR_H;
                InvalidateRect(hwnd, &rr, FALSE);
            }
            /* 2 = stream finished: stop on the last frame, button back to play. */
            if (t == 2) {
                stopAnimation(hwnd, v);
                updateToolbar(v);
            }
            updateSeek(v);
        }
        return 0;
    case WM_COMMAND: {
        if (v && HIWORD(wParam) == BN_CLICKED) {
            switch (LOWORD(wParam)) {
            case IDC_ZOOMOUT: setZoom(v, v->zoom / 1.15); rebuildView(hwnd, v); updateToolbar(v); return 0;
            case IDC_ZOOMIN:  setZoom(v, v->zoom * 1.15); rebuildView(hwnd, v); updateToolbar(v); return 0;
            case IDC_ZOOMRESET: setZoom(v, 1.0); rebuildView(hwnd, v); updateToolbar(v); return 0;
            case IDC_FIT:
                toggleFit(hwnd, v);
                return 0;
            case IDC_START:
                /* Toggle play/pause on the single control. */
                if (v->animating) stopAnimation(hwnd, v);
                else startAnimation(hwnd, v);
                return 0;
            case IDC_SPEED: {
                static const double speeds[] = {0.5, 1.0, 2.0, 4.0};
                int idx = 0;
                for (int i = 0; i < 4; i++) if (v->speed >= speeds[i] - 0.01) idx = i;
                idx = (idx + 1) % 4;
                v->speed = speeds[idx];
                updateToolbar(v);
                return 0;
            }
            }
            SetFocus(hwnd);
        }
        return 0;
    }
    case WM_VSCROLL: {
        if (!v) return 0;
        int maxT = v->bmpH - v->visH; if (maxT < 0) maxT = 0;
        switch (LOWORD(wParam)) {
        case SB_LINEUP: v->topLine -= (int)(v->zoom * 12); break;
        case SB_LINEDOWN: v->topLine += (int)(v->zoom * 12); break;
        case SB_PAGEUP: v->topLine -= v->visH; break;
        case SB_PAGEDOWN: v->topLine += v->visH; break;
        case SB_TOP: v->topLine = 0; break;
        case SB_BOTTOM: v->topLine = maxT; break;
        case SB_THUMBTRACK: case SB_THUMBPOSITION: {
            SCROLLINFO si; memset(&si, 0, sizeof(si)); si.cbSize = sizeof(si); si.fMask = SIF_TRACKPOS;
            if (GetScrollInfo(hwnd, SB_VERT, &si)) v->topLine = si.nTrackPos;
            break;
        }
        default: return 0;
        }
        if (v->topLine < 0) v->topLine = 0;
        if (v->topLine > maxT) v->topLine = maxT;
        updateScrollbars(hwnd, v); InvalidateRect(hwnd, NULL, TRUE);
        return 0;
    }
    case WM_HSCROLL: {
        if (!v) return 0;
        /* Time-bar (trackbar) drag: seek the animation. */
        if (v->seekbar && (HWND)lParam == v->seekbar) {
            int code = LOWORD(wParam);
            if (code == TB_THUMBTRACK || code == TB_THUMBPOSITION ||
                code == TB_LINEUP || code == TB_LINEDOWN || code == TB_TOP || code == TB_BOTTOM) {
                int pos = (int)SendMessageW(v->seekbar, TBM_GETPOS, 0, 0);
                if (v->core && retro_is_animated(v->core)) {
                    retro_seek_percent(v->core, pos / 1000.0);
                    buildRaster(hwnd, v);
                    InvalidateRect(hwnd, NULL, TRUE);
                }
            }
            return 0;
        }
        int maxL = v->bmpW - v->visW; if (maxL < 0) maxL = 0;
        switch (LOWORD(wParam)) {
        case SB_LINEUP: v->leftCol -= (int)(v->zoom * 12); break;
        case SB_LINEDOWN: v->leftCol += (int)(v->zoom * 12); break;
        case SB_PAGEUP: v->leftCol -= v->visW; break;
        case SB_PAGEDOWN: v->leftCol += v->visW; break;
        case SB_TOP: v->leftCol = 0; break;
        case SB_BOTTOM: v->leftCol = maxL; break;
        case SB_THUMBTRACK: case SB_THUMBPOSITION: {
            SCROLLINFO si; memset(&si, 0, sizeof(si)); si.cbSize = sizeof(si); si.fMask = SIF_TRACKPOS;
            if (GetScrollInfo(hwnd, SB_HORZ, &si)) v->leftCol = si.nTrackPos;
            break;
        }
        default: return 0;
        }
        if (v->leftCol < 0) v->leftCol = 0;
        if (v->leftCol > maxL) v->leftCol = maxL;
        updateScrollbars(hwnd, v); InvalidateRect(hwnd, NULL, TRUE);
        return 0;
    }
    case WM_MOUSEWHEEL: {
        if (!v) return 0;
        int delta = GET_WHEEL_DELTA_WPARAM(wParam) / WHEEL_DELTA;
        if (wParam & MK_CONTROL) {
            setZoom(v, (delta > 0) ? v->zoom * 1.15 : v->zoom / 1.15);
            rebuildView(hwnd, v); updateToolbar(v);
        } else if (v->hasVScroll) {
            int maxT = v->bmpH - v->visH; if (maxT < 0) maxT = 0;
            v->topLine -= delta * (int)(v->zoom * 36);
            if (v->topLine < 0) v->topLine = 0;
            if (v->topLine > maxT) v->topLine = maxT;
            updateScrollbars(hwnd, v); InvalidateRect(hwnd, NULL, TRUE);
        }
        return 0;
    }
    case WM_KEYDOWN: {
        if (!v) return 0;
        BOOL handled = TRUE;
        switch (wParam) {
        case VK_UP: if (v->hasVScroll) v->topLine -= (int)(v->zoom * 12); break;
        case VK_DOWN: if (v->hasVScroll) v->topLine += (int)(v->zoom * 12); break;
        case VK_LEFT: if (v->hasHScroll) v->leftCol -= (int)(v->zoom * 12); break;
        case VK_RIGHT: if (v->hasHScroll) v->leftCol += (int)(v->zoom * 12); break;
        case VK_PRIOR: if (v->hasVScroll) v->topLine -= v->visH; break;
        case VK_NEXT: if (v->hasVScroll) v->topLine += v->visH; break;
        case VK_HOME: v->topLine = 0; v->leftCol = 0; break;
        case VK_END: v->topLine = v->bmpH - v->visH; break;
        case 0x46: /* F */
            toggleFit(hwnd, v); return 0;
        case 0x2B: case 0x6B:
            setZoom(v, v->zoom * 1.15); rebuildView(hwnd, v); updateToolbar(v); return 0;
        case 0x2D: case 0x6D:
            setZoom(v, v->zoom / 1.15); rebuildView(hwnd, v); updateToolbar(v); return 0;
        case 0x30: case 0x60:
            setZoom(v, 1.0); rebuildView(hwnd, v); updateToolbar(v); return 0;
        case VK_SPACE: /* play / pause animation */
            if (v->animating) stopAnimation(hwnd, v); else startAnimation(hwnd, v);
            return 0;
        default: handled = FALSE;
        }
        if (handled) {
            int maxT = v->bmpH - v->visH; if (maxT < 0) maxT = 0;
            int maxL = v->bmpW - v->visW; if (maxL < 0) maxL = 0;
            if (v->topLine < 0) v->topLine = 0;
            if (v->topLine > maxT) v->topLine = maxT;
            if (v->leftCol < 0) v->leftCol = 0;
            if (v->leftCol > maxL) v->leftCol = maxL;
            updateScrollbars(hwnd, v); InvalidateRect(hwnd, NULL, TRUE);
            return 0;
        }
        return SendMessageW(GetParent(hwnd), msg, wParam, lParam);
    }
    case WM_SETFOCUS: SetFocus(hwnd); return 0;
    case WM_DESTROY: {
        if (v) {
            stopAnimation(hwnd, v);
            freeRaster(v);
            if (v->backDC) {
                if (v->backOld) SelectObject(v->backDC, v->backOld);
                if (v->backBmp) DeleteObject(v->backBmp);
                DeleteDC(v->backDC);
                v->backDC = NULL; v->backBmp = NULL; v->backOld = NULL;
            }
            if (v->bgBrush) DeleteObject(v->bgBrush);
            if (v->core) retro_destroy(v->core);
            free(v);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
        }
        return 0;
    }
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

static void initCommonControls(void) {
    static BOOL done = FALSE;
    if (done) return;
    INITCOMMONCONTROLSEX icc;
    icc.dwSize = sizeof(icc);
    icc.dwICC = ICC_BAR_CLASSES;
    InitCommonControlsEx(&icc);
    done = TRUE;
}

static void registerClass(void) {
    if (g_classRegistered) return;
    initCommonControls();
    WNDCLASSEXW wc;
    memset(&wc, 0, sizeof(wc));
    wc.cbSize        = sizeof(wc);
    wc.style         = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc   = WndProc;
    wc.hInstance     = GetModuleHandleW(NULL);
    wc.hCursor       = LoadCursor(NULL, IDC_ARROW);
    wc.lpszClassName = g_className;
    RegisterClassExW(&wc);
    g_classRegistered = TRUE;
}

/* ------------------------------------------------------------------ */
/* WLX exported functions                                              */
/* ------------------------------------------------------------------ */

HWND __stdcall ListLoadW(HWND ParentWin, WCHAR* FileToLoad, int ShowFlags) {
    if (!FileToLoad) return NULL;

    VIEW* v = (VIEW*)calloc(1, sizeof(VIEW));
    if (!v) return NULL;
    v->cfg = loadConfig();
    v->fit = v->cfg.fitDefault;
    v->zoom = 1.0;
    v->speed = v->cfg.speed;
    if (v->speed <= 0) v->speed = 1.0;

    v->core = retro_create();
    if (!v->core || !retro_load_file(v->core, FileToLoad, RETRO_FMT_AUTO)) {
        if (v->core) retro_destroy(v->core);
        free(v);
        return NULL;
    }

    registerClass();
    HWND hwnd = CreateWindowExW(0, g_className, L"RetroArtView",
                                WS_CHILD | WS_VISIBLE | WS_VSCROLL | WS_HSCROLL,
                                0, 0, 0, 0, ParentWin, NULL,
                                GetModuleHandleW(NULL), v);
    if (!hwnd) {
        retro_destroy(v->core);
        free(v);
        return NULL;
    }

    rebuildView(hwnd, v);
    startAnimation(hwnd, v);
    return hwnd;
}

HWND __stdcall ListLoad(HWND ParentWin, char* FileToLoad, int ShowFlags) {
    if (!FileToLoad) return NULL;
    WCHAR wpath[MAX_PATH];
    MultiByteToWideChar(CP_ACP, 0, FileToLoad, -1, wpath, MAX_PATH);
    return ListLoadW(ParentWin, wpath, ShowFlags);
}

void __stdcall ListCloseWindow(HWND ListWin) {
    if (ListWin) DestroyWindow(ListWin);
}

void __stdcall ListGetDetectString(char* DetectString, int maxlen) {
    const char* s = "EXT=\"NFO\" | EXT=\"ANS\" | EXT=\"XB\" | EXT=\"RIP\" | EXT=\"CAST\" | EXT=\"DIZ\" | EXT=\"VT\"";
    if (maxlen > 0) {
        strncpy(DetectString, s, (size_t)maxlen - 1);
        DetectString[maxlen - 1] = '\0';
    }
}

void __stdcall ListSetDefaultParams(ListDefaultParamStruct* dps) {
    if (dps && dps->DefaultIniName[0])
        strncpy(g_iniName, dps->DefaultIniName, MAX_PATH - 1);
    /* Build the plugin-local ini path: <DLL dir>\RetroArtView.ini */
    wchar_t dll[MAX_PATH];
    if (GetModuleFileNameW(NULL, dll, MAX_PATH) > 0) {
        wchar_t* slash = wcsrchr(dll, L'\\');
        if (slash) { slash[1] = L'\0'; }
        wcscat(dll, L"RetroArtView.ini");
        WideCharToMultiByte(CP_ACP, 0, dll, -1, g_pluginIni, MAX_PATH, NULL, NULL);
    }
}

int __stdcall ListSearchTextW(HWND ListWin, WCHAR* SearchString, int SearchParameter) {
    VIEW* v = GETPV(ListWin);
    if (!v) return 0;
    return doSearch(ListWin, v, SearchString, SearchParameter);
}

int __stdcall ListSearchText(HWND ListWin, char* SearchString, int SearchParameter) {
    if (!SearchString) return 0;
    WCHAR ws[512];
    MultiByteToWideChar(CP_ACP, 0, SearchString, -1, ws, 512);
    return ListSearchTextW(ListWin, ws, SearchParameter);
}

int __stdcall ListSendCommand(HWND ListWin, int Command, int Parameter) {
    VIEW* v = GETPV(ListWin);
    if (!v) return LISTPLUGIN_ERROR;
    switch (Command) {
    case lc_copy: copyAll(ListWin, v); return LISTPLUGIN_OK;
    case lc_selectall: return LISTPLUGIN_OK;
    default: return LISTPLUGIN_OK;
    }
}
