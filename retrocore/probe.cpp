/* probe.cpp - diagnostic CLI for RetroArtCore.
   Run `retro_probe --help` for full feature list, options, and examples. */
#include "retro_core.h"
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <vector>

#define RP_STR2(x) #x
#define RP_STR(x)  RP_STR2(x)
#ifndef RETRO_VER_STR
#  define RETRO_VER_STR 1.7.0
#endif
#define RP_VERSION RP_STR(RETRO_VER_STR)

static void print_help(FILE* out) {
    fprintf(out,
        "retro_probe %s - RetroArtCore Metadata & Diagnostic Inspector\n"
        "\n"
        "FEATURES\n"
        "  - Auto-detects and loads all RetroArtCore formats (.nfo, .diz, .ans,\n"
        "    .xb/.xbin, .rip, .cast, .vt, .dur).\n"
        "  - Reports detected format ID, grid dimensions, pixel size, animation\n"
        "    status, iCE color flag, baud rate, frame count, and font metrics.\n"
        "  - Optionally dumps ANSI-colored UTF-8 text or raw P6 PPM raster.\n"
        "\n"
        "USAGE\n"
        "  retro_probe <file> [OPTIONS]\n"
        "  retro_probe --help | -h | --version | -V\n"
        "\n"
        "OPTIONS\n"
        "  --text              Dump rendered character grid as UTF-8 + ANSI SGR text\n"
        "  --out <file.ppm>    Write rendered framebuffer as binary P6 PPM image\n"
        "  -h, --help          Print this help message and exit\n"
        "  -V, --version       Print version information and exit\n"
        "\n"
        "EXAMPLES\n"
        "  1. Inspect format metadata:\n"
        "       retro_probe examples/BEAR.RIP\n"
        "       retro_probe examples/dont-worry.vt\n"
        "\n"
        "  2. Print ANSI-colored text preview in terminal:\n"
        "       retro_probe examples/AYL-SWE.NFO --text\n"
        "\n"
        "  3. Export raw PPM raster for pixel inspection:\n"
        "       retro_probe examples/misfit_LetsGoCrazy.xb --out out.ppm\n",
        RP_VERSION);
}

int main(int argc, char** argv) {
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
            print_help(stdout);
            return 0;
        }
        if (strcmp(argv[i], "--version") == 0 || strcmp(argv[i], "-V") == 0) {
            printf("retro_probe %s\n", RP_VERSION);
            return 0;
        }
    }
    if (argc < 2) { print_help(stderr); return 1; }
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

    printf("format=%d cols=%d rows=%d anim=%d ice=%d font=%dx%d size=%dx%d frames=%d baud=%d\n",
           (int)retro_get_format(ctx),
           retro_get_cols(ctx), retro_get_rows(ctx),
           retro_is_animated(ctx), retro_is_ice_colors(ctx),
           retro_get_font_width(ctx), retro_get_font_height(ctx),
           retro_get_width(ctx), retro_get_height(ctx),
           retro_get_frame_count(ctx), retro_get_baud_rate(ctx));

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
