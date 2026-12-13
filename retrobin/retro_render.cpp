/* retro_render.cpp - CLI renderer for the Yazi plugin and command-line tools.
 *
 * Run `retro_render --help` for full feature list, options, and examples.
 *
 * PNG output uses a tiny built-in encoder (zlib stored-deflate) so
 * the binary stays single-file with no external deps.
 */
#include "retro_core.h"
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <string>
#include <vector>

#define RR_STR2(x) #x
#define RR_STR(x)  RR_STR2(x)
#ifndef RETRO_VER_STR
#  define RETRO_VER_STR 1.7.0
#endif
#define RR_VERSION RR_STR(RETRO_VER_STR)

static void print_help(FILE* out) {
    fprintf(out,
        "retro_render %s - RetroArtCore CLI Renderer (Yazi & standalone)\n"
        "\n"
        "FEATURES\n"
        "  - Unified C/C++ engine rendering retro text, ANSI, and vector art to\n"
        "    32-bit RGBA PNG (built-in zero-dependency encoder), PPM, or ANSI text.\n"
        "  - Supported formats:\n"
        "      .nfo / .diz   CP437 static text art (SAUCE width-aware)\n"
        "      .ans          ANSI X3.64 static art & SAUCE FileType=2 ANSImation\n"
        "      .xb / .xbin   XBin binary snapshots (custom palette/font, RLE)\n"
        "      .rip          Self-contained RIPscrip v1.54+ vector engine (640x400 EGA,\n"
        "                    Borland .CHR fonts, 115.2 kbps replay & frame seeking)\n"
        "      .vt / .large  VT100 terminal animations (G0/G1 SO/SI, DECSTBM, scan-lines)\n"
        "      .cast         asciicast v2 NDJSON recordings\n"
        "      .dur          Durdraw multi-frame gzip JSON animations\n"
        "\n"
        "USAGE\n"
        "  retro_render <file> [OPTIONS]\n"
        "  retro_render --help | -h | --version | -V\n"
        "\n"
        "OUTPUT OPTIONS\n"
        "  --out <file.png>      Write rendered RGBA image as PNG (default: PPM to stdout)\n"
        "  --mode text           Export UTF-8 + ANSI SGR text to stdout instead of image\n"
        "  --skip <N>            Text mode: skip first N rows (default: 0)\n"
        "  --lines <M>           Text mode: emit at most M rows (0 = all)\n"
        "  --probe               Print document metadata (KEY=VALUE) and exit\n"
        "\n"
        "GEOMETRY & CROP OPTIONS\n"
        "  --width <N>           Scale output image width to N pixels (preserves aspect)\n"
        "  --crop-y <N>          Crop starting at raster Y offset N pixels (default: 0)\n"
        "  --crop-h <N>          Crop height to N raster pixels (0 = to bottom)\n"
        "\n"
        "ANIMATION & PLAYBACK OPTIONS\n"
        "  --preview             Smart preview mode: pick a visible representative frame\n"
        "                        for animated .vt/.cast/.ans/.dur/.rip (ideal for Yazi)\n"
        "  --percent <0.0..1.0>  Seek animated stream directly to fractional position\n"
        "  --time <T>            For frame-based formats (.dur/.rip/0x1A .ans): seek to\n"
        "                        frame index T; for raw .vt/.cast: advance T seconds\n"
        "  --advance <N>         Advance playback by N additional 100 ms ticks\n"
        "  --baud <BPS>          Override virtual serial baud rate (300..921600 bps;\n"
        "                        default: 14400 for VT/ANS, 115200 for RIP)\n"
        "\n"
        "VT100 / DEC RENDERING TUNING\n"
        "  --dec-double          Enable true 2x DEC double-width/height rows (ESC # 3/4/6)\n"
        "  --scan-scale <1..8>   DEC scan-line thickness in px (compiled default: 1)\n"
        "  --scan-dash <5..100>  DEC U+23BA-23BD dash width %% (compiled default: 45)\n"
        "  --scan-align <0|1>    Dash alignment: 1=flush-left (default), 0=centred\n"
        "  --cell-width <N>      Override character cell width in px (0 = native 8)\n"
        "  --cell-height <N>     Override character cell height in px (0 = native 16)\n"
        "\n"
        "GENERAL OPTIONS\n"
        "  -h, --help            Print this help message and exit\n"
        "  -V, --version         Print version information and exit\n"
        "\n"
        "EXAMPLES\n"
        "  1. Render static NFO / ANS / XBin / RIP art to PNG:\n"
        "       retro_render examples/BEAR.RIP --out bear.png\n"
        "       retro_render examples/AYL-SWE.NFO --out nfo.png\n"
        "\n"
        "  2. Smart Yazi preview for any format (never blank on .vt/.cast/.ans):\n"
        "       retro_render examples/dont-worry.vt --preview --out preview.png\n"
        "\n"
        "  3. Scrub RIPscrip or VT100 animation to 50%% or specific time:\n"
        "       retro_render examples/BEAR.RIP --percent 0.5 --out bear_mid.png\n"
        "       retro_render examples/xmas.vt --time 28.0 --out xmas_jingle.png\n"
        "\n"
        "  4. Render Durdraw animation frame 2:\n"
        "       retro_render examples/test.dur --time 2 --out dur_f2.png\n"
        "\n"
        "  5. Crop a tall ANSI banner for scrolled viewport preview:\n"
        "       retro_render examples/belinda.ans --crop-y 320 --crop-h 640 --out slice.png\n"
        "\n"
        "  6. Export ANSI text window or inspect file metadata:\n"
        "       retro_render examples/test1.diz --mode text --skip 0 --lines 24\n"
        "       retro_render examples/BEAR.RIP --probe\n",
        RR_VERSION);
}

static bool raster_has_visible_content(const RetroContext* ctx) {
    int W = retro_get_width(ctx), H = retro_get_height(ctx);
    const uint8_t* px = retro_get_pixels(ctx);
    if (!px || W <= 0 || H <= 0) return false;
    uint8_t b0 = px[0], g0 = px[1], r0 = px[2];
    size_t total = (size_t)W * H;
    size_t step = total > 4096 ? total / 4096 : 1;
    for (size_t i = 0; i < total; i += step) {
        if (px[i * 4 + 0] != b0 || px[i * 4 + 1] != g0 || px[i * 4 + 2] != r0)
            return true;
    }
    return false;
}

/* ------------------------------------------------------------------ */
/* Minimal PNG encoder (8-bit RGBA, no interlace, stored-deflate)      */
/* ------------------------------------------------------------------ */

static void put_u32(std::vector<uint8_t>& v, uint32_t x) {
    v.push_back((uint8_t)(x >> 24));
    v.push_back((uint8_t)(x >> 16));
    v.push_back((uint8_t)(x >> 8));
    v.push_back((uint8_t)x);
}

/* CRC-32 (IEEE 802.3) table. */
static uint32_t crc32_of(const uint8_t* data, size_t n) {
    static uint32_t table[256];
    static bool init = false;
    if (!init) {
        for (uint32_t i = 0; i < 256; i++) {
            uint32_t c = i;
            for (int k = 0; k < 8; k++)
                c = (c & 1) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
            table[i] = c;
        }
        init = true;
    }
    uint32_t c = 0xFFFFFFFFu;
    for (size_t i = 0; i < n; i++)
        c = table[(c ^ data[i]) & 0xFF] ^ (c >> 8);
    return c ^ 0xFFFFFFFFu;
}

/* zlib stream wrapping stored (uncompressed) deflate blocks. */
static std::vector<uint8_t> zlib_stored(const uint8_t* data, size_t n) {
    std::vector<uint8_t> out;
    out.push_back(0x78); out.push_back(0x01); /* zlib header, no dict */
    size_t pos = 0;
    while (pos < n) {
        size_t block = n - pos > 65535 ? 65535 : n - pos;
        bool last = (pos + block >= n);
        out.push_back(last ? 1 : 0);
        out.push_back((uint8_t)(block & 0xFF));
        out.push_back((uint8_t)(block >> 8));
        out.push_back((uint8_t)(~block & 0xFF));
        out.push_back((uint8_t)((~block >> 8) & 0xFF));
        out.insert(out.end(), data + pos, data + pos + block);
        pos += block;
    }
    /* adler32 */
    uint32_t a = 1, b = 0;
    for (size_t i = 0; i < n; i++) { a = (a + data[i]) % 65521; b = (b + a) % 65521; }
    uint32_t adler = (b << 16) | a;
    out.push_back((uint8_t)(adler >> 24));
    out.push_back((uint8_t)(adler >> 16));
    out.push_back((uint8_t)(adler >> 8));
    out.push_back((uint8_t)adler);
    return out;
}

static int write_png(const char* path, const uint8_t* rgba, int w, int h) {
    /* Convert BGRA -> RGBA for PNG. */
    std::vector<uint8_t> raw((size_t)h * (w * 4 + 1));
    for (int y = 0; y < h; y++) {
        raw[(size_t)y * (w * 4 + 1)] = 0; /* filter: none */
        for (int x = 0; x < w; x++) {
            size_t si = ((size_t)y * w + x) * 4;
            size_t di = (size_t)y * (w * 4 + 1) + 1 + (size_t)x * 4;
            raw[di + 0] = rgba[si + 2]; /* R */
            raw[di + 1] = rgba[si + 1]; /* G */
            raw[di + 2] = rgba[si + 0]; /* B */
            raw[di + 3] = rgba[si + 3]; /* A */
        }
    }
    std::vector<uint8_t> comp = zlib_stored(raw.data(), raw.size());

    std::vector<uint8_t> png;
    const uint8_t sig[8] = {0x89,0x50,0x4E,0x47,0x0D,0x0A,0x1A,0x0A};
    png.insert(png.end(), sig, sig + 8);

    /* IHDR */
    std::vector<uint8_t> ihdr;
    put_u32(ihdr, (uint32_t)w);
    put_u32(ihdr, (uint32_t)h);
    ihdr.push_back(8); /* bit depth */
    ihdr.push_back(6); /* RGBA */
    ihdr.push_back(0); ihdr.push_back(0); ihdr.push_back(0);
    /* IHDR chunk: length, type, data, crc */
    put_u32(png, 13);
    size_t ihdrTypePos = png.size();
    png.insert(png.end(), {0x49,0x48,0x44,0x52}); /* "IHDR" */
    png.insert(png.end(), ihdr.begin(), ihdr.end());
    put_u32(png, crc32_of(&png[ihdrTypePos], 4 + 13));

    /* IDAT chunk */
    put_u32(png, (uint32_t)comp.size());
    size_t idatTypePos = png.size();
    png.insert(png.end(), {0x49,0x44,0x41,0x54}); /* "IDAT" */
    png.insert(png.end(), comp.begin(), comp.end());
    put_u32(png, crc32_of(&png[idatTypePos], 4 + comp.size()));

    /* IEND chunk */
    put_u32(png, 0);
    size_t iendTypePos = png.size();
    png.insert(png.end(), {0x49,0x45,0x4E,0x44}); /* "IEND" */
    put_u32(png, crc32_of(&png[iendTypePos], 4));

    FILE* f = fopen(path, "wb");
    if (!f) return -1;
    fwrite(png.data(), 1, png.size(), f);
    fclose(f);
    return 0;
}

/* ------------------------------------------------------------------ */
int main(int argc, char** argv) {
    setbuf(stderr, NULL);
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--help") || !strcmp(argv[i], "-h")) {
            print_help(stdout);
            return 0;
        }
        if (!strcmp(argv[i], "--version") || !strcmp(argv[i], "-V")) {
            printf("retro_render %s\n", RR_VERSION);
            return 0;
        }
    }
    if (argc < 2) {
        print_help(stderr);
        return 1;
    }

    int outW = 0, cropY = 0, cropH = 0, skip = 0, lines = 0;
    double timeSec = -1.0;
    double percentArg = -1.0;
    int baudArg = 0;
    int advanceTicks = 0;
    bool modeText = false, probe = false, previewMode = false;
    int decDouble = -1;
    int scanScale = -1;  /* -1 = keep retrocore compiled golden default */
    int scanDash = -1;
    int scanAlign = -1;
    int cellWidth = 0;   /* cell width px override (0=auto=8; >0 stretches glyphs/dashes) */
    int cellHeight = 0;  /* cell height px override (0=auto=16; >0 stretches glyphs taller) */
    const char* outPath = NULL;
    for (int i = 2; i < argc; i++) {
        if (!strcmp(argv[i], "--width") && i + 1 < argc) outW = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--crop-y") && i + 1 < argc) cropY = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--crop-h") && i + 1 < argc) cropH = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--out") && i + 1 < argc) outPath = argv[++i];
        else if (!strcmp(argv[i], "--mode") && i + 1 < argc) modeText = !strcmp(argv[++i], "text");
        else if (!strcmp(argv[i], "--skip") && i + 1 < argc) skip = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--lines") && i + 1 < argc) lines = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--time") && i + 1 < argc) timeSec = atof(argv[++i]);
        else if (!strcmp(argv[i], "--percent") && i + 1 < argc) percentArg = atof(argv[++i]);
        else if (!strcmp(argv[i], "--baud") && i + 1 < argc) baudArg = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--preview")) previewMode = true;
        else if (!strcmp(argv[i], "--advance") && i + 1 < argc) advanceTicks = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--probe")) probe = true;
        else if (!strcmp(argv[i], "--dec-double")) decDouble = 1;
        else if (!strcmp(argv[i], "--scan-scale") && i + 1 < argc) scanScale = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--scan-dash") && i + 1 < argc) scanDash = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--scan-align") && i + 1 < argc) scanAlign = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--cell-width") && i + 1 < argc) cellWidth = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--cell-height") && i + 1 < argc) cellHeight = atoi(argv[++i]);
    }

    RetroContext* ctx = retro_create();
    if (!retro_load_file_utf8(ctx, argv[1], RETRO_FMT_AUTO)) {
        fprintf(stderr, "load failed: %s\n", retro_last_error(ctx));
        retro_destroy(ctx);
        return 1;
    }

    if (decDouble >= 0) retro_set_dec_double(ctx, decDouble);
    if (scanScale >= 0) retro_set_scan_line_scale(ctx, scanScale);
    if (scanDash >= 0) retro_set_scan_line_dash(ctx, scanDash);
    if (scanAlign >= 0) retro_set_scan_line_align(ctx, scanAlign);
    if (cellWidth > 0) retro_set_cell_width(ctx, cellWidth);
    if (cellHeight > 0) retro_set_cell_height(ctx, cellHeight);
    if (baudArg > 0) retro_set_baud_rate(ctx, baudArg);

    if (percentArg >= 0.0 && retro_is_animated(ctx)) {
        retro_seek_percent(ctx, percentArg);
    } else if (timeSec >= 0 && retro_is_animated(ctx)) {
        int frames = retro_get_frame_count(ctx);
        if (frames > 0) {
            /* Has explicit frame markers (Durdraw / RIP / 0x1A .ans): seek by frame. */
            retro_seek_frame(ctx, (int)timeSec);
        } else {
            /* Raw VT/CAST stream: feed ticks up to timeSec. */
            for (double t = 0; t < timeSec; t += 0.1) retro_tick(ctx, 0.1);
        }
    } else if (previewMode && retro_is_animated(ctx)) {
        /* Smart preview: RIP already loads at 100% (final frame); framed
           animations (.dur / 0x1A .ans) seek to frame 0; raw VT/CAST streams
           probe representative positions so previews are never blank. */
        if (retro_get_format(ctx) != RETRO_FMT_RIP) {
            int frames = retro_get_frame_count(ctx);
            if (frames > 0) {
                retro_seek_frame(ctx, 0);
                if (!raster_has_visible_content(ctx) && frames > 1) {
                    int candidates[] = { frames / 2, 1, frames - 1 };
                    for (int f : candidates) {
                        if (f >= 0 && f < frames) {
                            retro_seek_frame(ctx, f);
                            if (raster_has_visible_content(ctx)) break;
                        }
                    }
                }
            } else {
                static const double probes[] = {0.85, 0.50, 0.25, 0.10, 0.99};
                for (double p : probes) {
                    retro_seek_percent(ctx, p);
                    if (raster_has_visible_content(ctx)) break;
                }
            }
        }
    }
    for (int i = 0; i < advanceTicks; i++) {
        retro_tick(ctx, 0.1); /* 100 ms per tick */
    }

    if (probe) {
        printf("format=%d\ncols=%d\nrows=%d\nwidth=%d\nheight=%d\nanimated=%d\nice=%d\nfont_w=%d\nfont_h=%d\nframes=%d\nbaud=%d\n",
               retro_get_format(ctx),
               retro_get_cols(ctx), retro_get_rows(ctx),
               retro_get_width(ctx), retro_get_height(ctx),
               retro_is_animated(ctx), retro_is_ice_colors(ctx),
               retro_get_font_width(ctx), retro_get_font_height(ctx),
               retro_get_frame_count(ctx), retro_get_baud_rate(ctx));
        retro_destroy(ctx);
        return 0;
    }

    if (modeText) {
        std::vector<char> buf(1 << 20);
        size_t n = retro_export_text(ctx, buf.data(), buf.size(), skip, lines);
        fwrite(buf.data(), 1, n, stdout);
        retro_destroy(ctx);
        return 0;
    }

    int W = retro_get_width(ctx), H = retro_get_height(ctx);
    const uint8_t* px = retro_get_pixels(ctx);
    if (!px || W <= 0 || H <= 0) { retro_destroy(ctx); return 1; }

    /* Apply crop. */
    if (cropY < 0) cropY = 0;
    if (cropY >= H) cropY = H - 1;
    int ch = cropH > 0 ? cropH : (H - cropY);
    if (ch > H - cropY) ch = H - cropY;
    if (ch < 1) ch = 1;

    /* Scale to width if requested. */
    int srcW = W, srcH = ch;
    int dstW = outW > 0 ? outW : W;
    int dstH = (int)((double)srcH * dstW / srcW + 0.5);
    if (dstH < 1) dstH = 1;

    std::vector<uint8_t> out((size_t)dstW * dstH * 4, 0);
    if (dstW == srcW && dstH == srcH) {
        memcpy(out.data(), px + (size_t)cropY * W * 4, (size_t)srcW * srcH * 4);
    } else {
        for (int y = 0; y < dstH; y++) {
            int sy = cropY + (int)((double)y * srcH / dstH);
            if (sy >= H) sy = H - 1;
            for (int x = 0; x < dstW; x++) {
                int sx = (int)((double)x * srcW / dstW);
                if (sx >= W) sx = W - 1;
                size_t si = ((size_t)sy * W + sx) * 4;
                size_t di = ((size_t)y * dstW + x) * 4;
                memcpy(&out[di], &px[si], 4);
            }
        }
    }

    if (outPath) {
        if (write_png(outPath, out.data(), dstW, dstH) != 0) {
            fprintf(stderr, "write failed\n");
            retro_destroy(ctx);
            return 1;
        }
        fprintf(stderr, "wrote %s (%dx%d)\n", outPath, dstW, dstH);
    } else {
        /* Write PPM to stdout. */
        printf("P6\n%d %d\n255\n", dstW, dstH);
        fwrite(out.data(), 1, (size_t)dstW * dstH * 4, stdout);
    }

    retro_destroy(ctx);
    return 0;
}
