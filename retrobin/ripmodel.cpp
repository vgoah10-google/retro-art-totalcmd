// ripmodel.cpp -- reference model of RIPtermJS's exact RIPscrip OUTLINE
// rasterization (Z bezier, L line, P/l/p polygon, C circle, O/o oval, R rect,
// B bar), rendered natively at 640x350 into an indexed framebuffer, then
// diffed against RetroArtCore's own native dump (build_out/_native.bin).
//
// Purpose: isolate the pixel-stepping difference that lets flood fill leak.
// Build:   cl /O2 /std:c++17 ripmodel.cpp
// Usage:   ripmodel <file.rip> [region x0 y0 x1 y1]
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cstdint>
#include <cmath>
#include <vector>
#include <string>
#include <algorithm>

static const int W = 640, H = 350;
static unsigned char fb[W * H];   // indexed 0-15

static void put(int x, int y, int c) {
    if (x >= 0 && x < W && y >= 0 && y < H) fb[y * W + x] = (unsigned char)c;
}

// ---- RIPtermJS line_bresenham (per-pixel bounds via put) -------------------
static int g_color = 8;
static void lineBres(int x1, int y1, int x2, int y2) {
    int dx = abs(x2 - x1), dy = abs(y2 - y1);
    int xi1, xi2, yi1, yi2, den, num, numadd, numpixels;
    if (x2 >= x1) { xi1 = xi2 = 1; } else { xi1 = xi2 = -1; }
    if (y2 >= y1) { yi1 = yi2 = 1; } else { yi1 = yi2 = -1; }
    if (dx >= dy) {
        xi1 = 0; yi2 = 0; den = dx; num = dx / 2; numadd = dy; numpixels = dx;
    } else {
        xi2 = 0; yi1 = 0; den = dy; num = dy / 2; numadd = dx; numpixels = dy;
    }
    for (int c = 0; c <= numpixels; c++) {
        put(x1, y1, g_color);
        num += numadd;
        if (num >= den) { num -= den; x1 += xi1; y1 += yi1; }
        x1 += xi2; y1 += yi2;
    }
}

static int mega2(const char* s) {
    static const char* B36 = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ";
    int n = 0;
    for (int i = 0; i < 2; i++) {
        const char* p = strchr(B36, s[i]);
        n = n * 36 + (p ? (int)(p - B36) : 0);
    }
    return n;
}

// ---- RIPtermJS _drawbezier -------------------------------------------------
static void drawBezier(int cnt, int x1,int y1,int x2,int y2,int x3,int y3,int x4,int y4) {
    if (cnt < 1) {
        double d01 = sqrt((double)((x2-x1)*(x2-x1) + (y2-y1)*(y2-y1)));
        double d12 = sqrt((double)((x3-x2)*(x3-x2) + (y3-y2)*(y3-y2)));
        double d23 = sqrt((double)((x4-x3)*(x4-x3) + (y4-y3)*(y4-y3)));
        double s = floor((d01 + d12 + d23) / 10.0);
        cnt = (int)std::max(5.0, std::min(500.0, s));
    }
    double step = 1.0 / (double)cnt;
    int xp = x1, yp = y1;
    for (double t = step; t < 1.0; t += step) {
        double t1 = 1.0 - t;
        int xn = (int)floor(t1*t1*t1*x1 + 3.0*t*t1*t1*x2 + 3.0*t*t*t1*x3 + t*t*t*x4);
        int yn = (int)floor(t1*t1*t1*y1 + 3.0*t*t1*t1*y2 + 3.0*t*t*t1*y3 + t*t*t*y4);
        lineBres(xp, yp, xn, yn);
        xp = xn; yp = yn;
    }
    lineBres(xp, yp, x4, y4);
}

// ---- polygon outline / fill (drawpoly closes last->first) ------------------
static void drawPoly(const std::vector<int>& pts, bool filled) {
    int n = (int)pts.size() / 2;
    if (n < 2) return;
    if (!filled) {
        for (int k = 0; k < n - 1; k++)
            lineBres(pts[2*k], pts[2*k+1], pts[2*k+2], pts[2*k+3]);
        lineBres(pts[2*(n-1)], pts[2*(n-1)+1], pts[0], pts[1]);
    } else {
        // scanline even-odd fill + outline (RIPtermJS _fillpoly)
        int y0 = H, y1 = 0;
        for (int k = 0; k < n; k++) { y0 = std::min(y0, pts[2*k+1]); y1 = std::max(y1, pts[2*k+1]); }
        for (int y = y0; y <= y1; y++) {
            std::vector<int> xs;
            for (int k = 0; k < n; k++) {
                int ax = pts[2*k], ay = pts[2*k+1];
                int bx = pts[2*((k+1)%n)], by = pts[2*((k+1)%n)+1];
                if ((ay <= y && by > y) || (by <= y && ay > y)) {
                    double t = (double)(y - ay) / (double)(by - ay);
                    xs.push_back((int)floor(ax + t * (bx - ax)));
                }
            }
            std::sort(xs.begin(), xs.end());
            for (size_t i = 0; i + 1 < xs.size(); i += 2)
                for (int x = xs[i]; x <= xs[i+1]; x++) put(x, y, g_color);
        }
    }
}

// ---- RIPtermJS _floodfill (4-connected span, viewport-edge guard) --------
static unsigned char fillpix[W * H];
static void ffPut(int x, int y, int color) {
    // ff_putpixel: pattern-ON -> fill color, pattern-OFF -> bgcolor (0).
    // We model solid fill (pattern 0) -> just fill color.
    if (x >= 0 && x < W && y >= 0 && y < H) fb[y * W + x] = (unsigned char)color;
}
static int getpx(int x, int y) {
    if (x < 0 || x >= W || y < 0 || y >= H) return -1;
    return fb[y * W + x];
}
static void floodFill(int x0, int y0, int border, int fillcolor) {
    if (x0 < 0 || x0 >= W || y0 < 0 || y0 >= H) return;
    if (getpx(x0, y0) == border) return;
    memset(fillpix, 0, sizeof fillpix);
    std::vector<std::pair<int,int>> stack;
    stack.push_back({x0, y0});
    while (!stack.empty()) {
        auto cur = stack.back(); stack.pop_back();   // copy: push invalidates refs
        int x = cur.first, y = cur.second;
        int x1 = x, x2 = x + 1;
        while (x1 >= 0 && getpx(x1, y) != border) x1--;
        x1++;
        while (x2 < W && getpx(x2, y) != border) x2++;
        x2--;
        bool spanUp = false, spanDown = false;
        for (int px = x1; px <= x2; px++) {
            ffPut(px, y, fillcolor);
            if (px >= 0 && px < W && y >= 0 && y < H) fillpix[y * W + px] = 1;
            if (px <= 0 || px >= W - 1) continue;   // viewport-edge guard
            if (!spanUp && y > 0 && getpx(px, y-1) != border && !(y-1>=0 && y-1<H && fillpix[(y-1)*W+px])) {
                stack.push_back({px, y-1}); spanUp = true;
            } else if (spanUp && y > 0 && getpx(px, y-1) == border) {
                spanUp = false;
            }
            if (!spanDown && y < H-1 && getpx(px, y+1) != border && !(y+1>=0 && y+1<H && fillpix[(y+1)*W+px])) {
                stack.push_back({px, y+1}); spanDown = true;
            } else if (spanDown && y < H-1 && getpx(px, y+1) == border) {
                spanDown = false;
            }
        }
    }
}

int main(int argc, char** argv) {
    if (argc < 2) { fprintf(stderr, "usage: ripmodel <file.rip> [x0 y0 x1 y1]\n"); return 1; }
    FILE* f = fopen(argv[1], "rb");
    if (!f) { fprintf(stderr, "no file\n"); return 1; }
    std::vector<char> data;
    { char buf[65536]; size_t n; while ((n = fread(buf,1,sizeof buf,f))>0) data.insert(data.end(),buf,buf+n); }
    fclose(f);
    size_t start = 0;
    for (size_t i = 0; i < data.size(); i++) if (data[i] == 0x1A) { start = i + 1; break; }
    std::vector<std::string> toks;
    std::string cur; bool started = false;
    for (size_t i = start; i < data.size(); i++) {
        char ch = data[i];
        if (ch == '!') { started = true; cur.clear(); continue; }
        if (!started) continue;
        if (ch == '|') { toks.push_back(cur); cur.clear(); }
        else cur.push_back(ch);
    }
    toks.push_back(cur);

    memset(fb, 0, sizeof fb);
    int curColor = 8;
    int fillColor = 8;
    for (auto& tk : toks) {
        size_t i = 0;
        // Skip a Level-N digit prefix ONLY if a non-digit command letter follows.
        // This preserves single-letter commands whose first arg is a digit
        // (e.g. S0109 -> cmd 'S', not '9'; Z3405... -> cmd 'Z').
        if (!tk.empty() && tk[0] >= '1' && tk[0] <= '9') {
            size_t j = 0;
            while (j < tk.size() && tk[j] >= '0' && tk[j] <= '9') j++;
            if (j < tk.size() && (tk[j] < '0' || tk[j] > '9') && tk[j] != 'Z' && tk[j] != 'L')
                i = j;
        }
        if (i >= tk.size()) continue;
        char cmd = tk[i];
        const char* a = tk.c_str() + i + 1;
        int rem = (int)tk.size() - (int)i - 1;
        // color commands update fg
        if (cmd == 'c' && rem >= 2) { curColor = mega2(a) & 15; g_color = curColor; continue; }
        if (cmd == 'S' && rem >= 4) { fillColor = mega2(a + 2) & 15; continue; }   // fill style: pattern,color
        g_color = curColor;
        if (cmd == 'F' && rem >= 6) {
            int x = mega2(a), y = mega2(a + 2), border = mega2(a + 4) & 15;
            floodFill(x, y, border, fillColor);
        }
        else if (cmd == 'Z' && rem >= 18) {
            int c[9]; for (int k = 0; k < 9; k++) c[k] = mega2(a + k*2);
            drawBezier(c[8], c[0],c[1],c[2],c[3],c[4],c[5],c[6],c[7]);
        } else if (cmd == 'L' && rem >= 8) {
            int c[4]; for (int k = 0; k < 4; k++) c[k] = mega2(a + k*2);
            lineBres(c[0], c[1], c[2], c[3]);
        } else if ((cmd == 'P' || cmd == 'l') && rem >= 2) {
            int n = mega2(a);
            std::vector<int> pts;
            for (int k = 0; k < n*2 && rem >= 2 + (k+1)*2; k++) pts.push_back(mega2(a + 2 + k*2));
            drawPoly(pts, false);
        } else if (cmd == 'p' && rem >= 2) {
            int n = mega2(a);
            std::vector<int> pts;
            for (int k = 0; k < n*2 && rem >= 2 + (k+1)*2; k++) pts.push_back(mega2(a + 2 + k*2));
            drawPoly(pts, true);
        } else if (cmd == 'R' && rem >= 8) {   // rectangle outline
            int c[4]; for (int k = 0; k < 4; k++) c[k] = mega2(a + k*2);
            lineBres(c[0],c[1],c[2],c[1]); lineBres(c[2],c[1],c[2],c[3]);
            lineBres(c[2],c[3],c[0],c[3]); lineBres(c[0],c[3],c[0],c[1]);
        } else if (cmd == 'B' && rem >= 8) {   // filled bar -- uses FILL color, not draw color
            int c[4]; for (int k = 0; k < 4; k++) c[k] = mega2(a + k*2);
            int xa = std::min(c[0],c[2]), xb = std::max(c[0],c[2]);
            int ya = std::min(c[1],c[3]), yb = std::max(c[1],c[3]);
            for (int y = ya; y <= yb; y++) for (int x = xa; x <= xb; x++) put(x, y, fillColor);
        }
    }

    // ---- diff against RetroArtCore native dump if present ------------------
    if (argc >= 6) {
        int x0 = atoi(argv[2]), y0 = atoi(argv[3]), x1 = atoi(argv[4]), y1 = atoi(argv[5]);
        FILE* nf = fopen("build_out/_native.bin", "rb");
        if (!nf) { fprintf(stderr, "no _native.bin (run renderer with RIP_NATIVE=1 RIP_NOFILL=1)\n"); return 1; }
        std::vector<unsigned char> mine(W * H);
        fread(mine.data(), 1, W * H, nf);
        fclose(nf);
        int onlyModel = 0, onlyMine = 0;
        FILE* d = fopen("build_out/_diff.txt", "w");
        // Full value diff (both are indexed 0-15 in native 640x350).
        int valdiff = 0;
        for (int y = y0; y <= y1; y++) for (int x = x0; x <= x1; x++) {
            int m = mine[y*W+x], o = fb[y*W+x];
            if (m != o) {
                valdiff++;
                fprintf(d, "D %d %d model=%d mine=%d\n", x, y, o, m);
            }
        }
        fclose(d);
        fprintf(stderr, "region [%d,%d]-[%d,%d]: value-diff=%d\n", x0,y0,x1,y1, valdiff);
    } else {
        FILE* o = fopen("build_out/_model.bin", "wb");
        fwrite(fb, 1, sizeof fb, o); fclose(o);
        // Also write a viewable PNG (EGA palette) via a simple PPM->PNG-free path:
        // we emit a PPM (P6) that ImageMagick can convert.
        static const unsigned char ega[16][3] = {
            {0,0,0},{0,0,170},{0,170,0},{0,170,170},{170,0,0},{170,0,170},{170,170,0},{170,170,170},
            {85,85,85},{85,85,255},{85,255,85},{85,255,255},{255,85,85},{255,85,255},{255,255,85},{255,255,255}};
        FILE* p = fopen("build_out/_model.ppm", "wb");
        fprintf(p, "P6\n%d %d\n255\n", W, H);
        for (int y = 0; y < H; y++) for (int x = 0; x < W; x++)
            fwrite(ega[fb[y*W+x] & 15], 1, 3, p);
        fclose(p);
        fprintf(stderr, "wrote _model.bin/_model.ppm\n");
    }
    return 0;
}
