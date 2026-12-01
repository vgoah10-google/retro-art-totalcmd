/* probe.cpp - test harness for retrocore.
   Usage: retro_probe <file> [--text] [--out <file.ppm>] */
#include "retro_core.h"
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <vector>

int main(int argc, char** argv) {
    if (argc < 2) { fprintf(stderr, "usage: %s <file> [--text] [--out f.ppm]\n", argv[0]); return 1; }
    try {
    bool text = false;
    const char* out = NULL;
    for (int i = 2; i < argc; i++) {
        if (strcmp(argv[i], "--text") == 0) text = true;
        else if (strcmp(argv[i], "--out") == 0 && i + 1 < argc) out = argv[++i];
    }

    RetroContext* ctx = retro_create();
    if (!retro_load_file_utf8(ctx, argv[1], RETRO_FMT_AUTO)) {
        fprintf(stderr, "load failed: %s\n", retro_last_error(ctx));
        retro_destroy(ctx);
        return 1;
    }

    printf("format=%d cols=%d rows=%d anim=%d ice=%d font=%dx%d size=%dx%d\n",
           (int)retro_get_cols(ctx) > 0 ? 1 : 0,
           retro_get_cols(ctx), retro_get_rows(ctx),
           retro_is_animated(ctx), retro_is_ice_colors(ctx),
           retro_get_font_width(ctx), retro_get_font_height(ctx),
           retro_get_width(ctx), retro_get_height(ctx));

    if (text) {
        static std::vector<char> buf(1 << 20);
        size_t n = retro_export_text(ctx, buf.data(), buf.size(), 0, 0);
        fwrite(buf.data(), 1, n, stdout);
        putchar('\n');
    }

    if (out) {
        int w = retro_get_width(ctx), h = retro_get_height(ctx);
        const uint8_t* px = retro_get_pixels(ctx);
        if (!px || w <= 0 || h <= 0) { fprintf(stderr, "no pixels\n"); retro_destroy(ctx); return 1; }
        FILE* f = fopen(out, "wb");
        if (!f) { fprintf(stderr, "cannot write %s\n", out); retro_destroy(ctx); return 1; }
        fprintf(f, "P6\n%d %d\n255\n", w, h);
        for (int i = 0; i < w * h; i++) {
            uint8_t b = px[i*4+0], g = px[i*4+1], r = px[i*4+2];
            fputc(r, f); fputc(g, f); fputc(b, f);
        }
        fclose(f);
        printf("wrote %s (%dx%d)\n", out, w, h);
    }

    retro_destroy(ctx);
    return 0;
    } catch (...) {
        fprintf(stderr, "exception\n");
        return 1;
    }
}
