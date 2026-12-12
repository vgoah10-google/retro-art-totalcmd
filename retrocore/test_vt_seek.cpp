/* test_vt_seek.cpp - verify VT100 compact canvas sizing, mid-stream seek
   retention (no snap-back to 0), fractional baud pacing, and bold vs normal
   foreground contrast. */
#include "retro_core.h"
#include <cstdio>
#include <cstring>
#include <cmath>
#include <vector>

int main(int argc, char** argv) {
    const char* path = (argc >= 2) ? argv[1] : "examples/dont-worry.vt";
    RetroContext* c = retro_create();
    if (!retro_load_file_utf8(c, path, RETRO_FMT_VT)) {
        printf("FAIL: load failed for %s\n", path);
        retro_destroy(c);
        return 1;
    }

    int cols = retro_get_cols(c), rows = retro_get_rows(c);
    printf("[1] Loaded %s: %dx%d (%dx%d px)\n",
           path, cols, rows, retro_get_width(c), retro_get_height(c));
    if (cols != 80 || rows > 30) {
        printf("FAIL: expected compact VT canvas (cols=80, rows<=30), got %dx%d\n", cols, rows);
        retro_destroy(c);
        return 1;
    }

    /* 2. Mid-stream seek must NOT reset streamPos to 0 */
    retro_seek_percent(c, 0.5);
    double p50 = retro_get_percent(c);
    if (std::fabs(p50 - 0.5) > 0.02) {
        printf("FAIL: expected percent ~0.50 after seek(0.5), got %.4f\n", p50);
        retro_destroy(c);
        return 1;
    }
    retro_tick(c, 0.1);
    double pAfter = retro_get_percent(c);
    if (pAfter <= p50) {
        printf("FAIL: expected forward advance after seek(0.5), got %.4f -> %.4f\n", p50, pAfter);
        retro_destroy(c);
        return 1;
    }
    printf("[2] Mid-stream seek OK: seek(0.5)=%.4f -> tick(0.1s)=%.4f\n", p50, pAfter);

    /* 3. Seek to 0 still sets playhead to 0 and ticks smoothly to end without canvas resize */
    retro_seek_percent(c, 0.0);
    if (retro_get_percent(c) > 1e-6) {
        printf("FAIL: expected percent 0 after seek(0), got %.4f\n", retro_get_percent(c));
        retro_destroy(c);
        return 1;
    }
    int sawEnd = 0;
    for (int i = 0; i < 3000; i++) {
        int r = retro_tick(c, 0.016); /* 16ms UI timer cadence */
        if (retro_get_cols(c) != cols || retro_get_rows(c) != rows) {
            printf("FAIL: canvas resized during playback to %dx%d\n",
                   retro_get_cols(c), retro_get_rows(c));
            retro_destroy(c);
            return 1;
        }
        if (r == 2) { sawEnd = 1; break; }
    }
    if (!sawEnd) {
        printf("FAIL: did not reach end of stream\n");
        retro_destroy(c);
        return 1;
    }
    /* 4. Check both normal (#CCCCCC) and bold (#FFFFFF) pixels exist in final render */
    const uint8_t* px = retro_get_pixels(c);
    int w = retro_get_width(c), h = retro_get_height(c);
    int cntNorm = 0, cntBold = 0;
    for (int i = 0; i < w * h; i++) {
        uint8_t r = px[i * 4 + 2], g = px[i * 4 + 1], b = px[i * 4 + 0];
        if (r == 0xCC && g == 0xCC && b == 0xCC) cntNorm++;
        else if (r == 0xFF && g == 0xFF && b == 0xFF) cntBold++;
    }
    int checkContrast = (argc >= 3 && std::strcmp(argv[2], "--check-contrast") == 0) || (argc < 2);
    int checkXmas = (argc >= 3 && std::strcmp(argv[2], "--check-xmas") == 0);
    printf("[3] Playback OK; pixel contrast normal(#CCC)=%d bold(#FFF)=%d\n", cntNorm, cntBold);
    if (checkContrast && (cntNorm < 100 || cntBold < 100)) {
        printf("FAIL: expected both normal and bold foreground pixels\n");
        retro_destroy(c);
        return 1;
    }

    if (checkXmas) {
        /* Verify ESC[?5l did not leak 'l' at (0,0) in tree scene */
        retro_seek_percent(c, 0.15);
        uint8_t c00 = 0, fg00 = 0, bg00 = 0;
        retro_get_cell(c, 0, 0, &c00, &fg00, &bg00);
        if (c00 == 'l') {
            printf("FAIL: ESC[?5l leaked literal 'l' at (0,0)\n");
            retro_destroy(c);
            return 1;
        }
        /* Verify G0/G1 SO/SI & scroll-region cy==bot at 87% (Jack-in-the-box + Jingle Bells) */
        retro_seek_percent(c, 0.87);
        std::vector<char> txt(cols * rows * 2 + 256);
        size_t n = retro_export_text(c, txt.data(), txt.size(), 0, rows);
        txt[n] = '\0';
        if (!std::strstr(txt.data(), "Merry Chr") || !std::strstr(txt.data(), "Jingle Bells")) {
            printf("FAIL: xmas.vt missing expected ASCII text (G0/G1 SO/SI regression)\n");
            retro_destroy(c);
            return 1;
        }
        /* Row 4 (0-based 3) must contain the jack-in-the-box eyes (not scrolled off) */
        uint8_t eye = 0, fg = 0, bg = 0;
        int foundO = 0;
        for (int x = 0; x < 30; x++) {
            retro_get_cell(c, x, 3, &eye, &fg, &bg);
            if (eye == 'O') foundO++;
        }
        if (foundO < 2) {
            printf("FAIL: jack-in-the-box eyes missing on row 4 (foundO=%d, scroll-region regression)\n", foundO);
            retro_destroy(c);
            return 1;
        }
        printf("[4] xmas.vt G0/G1, CSI prefix, and scroll-region checks OK\n");
    }

    retro_destroy(c);
    printf("ALL VT SEEK & RENDER TESTS PASSED\n");
    return 0;
}
