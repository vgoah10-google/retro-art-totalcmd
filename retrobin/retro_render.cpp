/* retro_render.cpp - CLI renderer for the Yazi plugin.
 *
 * Usage:
 *   retro_render <file> [options]
 *     --width N          target output width in pixels (scales to fit)
 *     --crop-y N         crop top offset in raster pixels
 *     --crop-h N         crop height in raster pixels
 *     --out <file.png>   write PNG (requires a PNG encoder; falls back to PPM)
 *     --mode text        write UTF-8 + ANSI text to stdout
 *     --skip N --lines M text window (rows)
 *     --time T           for animations: seek to T seconds then render
 *     --probe            print metadata to stdout as KEY=VALUE
 *
 * PNG output uses a tiny built-in encoder (zlib via a minimal deflate) so
 * the binary stays single-file with no external deps.
 */
#include "retro_core.h"
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <string>
#include <vector>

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
    if (argc < 2) {
        fprintf(stderr, "usage: retro_render <file> [--width N] [--crop-y N] [--crop-h N] [--out f.png] [--mode text] [--skip N --lines M] [--time T] [--probe]\n");
        return 1;
    }

    int outW = 0, cropY = 0, cropH = 0, skip = 0, lines = 0;
    double timeSec = -1.0;
    int advanceTicks = 0;
    bool modeText = false, probe = false;
    int decDouble = 0;
    int scanScale = 2;   /* DEC scan-line thickness px (1=thin 2=normal 4=thick 8=xthick) */
    int scanDash = 100;  /* DEC scan-line dash length % of cell width (100=solid, ~45=dashed/Linux) */
    int scanAlign = 0;   /* DEC scan-line dash alignment (0=centred, 1=flush-left/Linux) */
    int scanJitter = 0;  /* DEC scan-line per-char jitter (0=off, 1-100=ragged lengths) */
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
        else if (!strcmp(argv[i], "--advance") && i + 1 < argc) advanceTicks = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--probe")) probe = true;
        else if (!strcmp(argv[i], "--dec-double")) decDouble = 1;
        else if (!strcmp(argv[i], "--scan-scale") && i + 1 < argc) scanScale = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--scan-dash") && i + 1 < argc) scanDash = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--scan-align") && i + 1 < argc) scanAlign = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--scan-jitter") && i + 1 < argc) scanJitter = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--cell-width") && i + 1 < argc) cellWidth = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--cell-height") && i + 1 < argc) cellHeight = atoi(argv[++i]);
    }

    RetroContext* ctx = retro_create();
    if (!retro_load_file_utf8(ctx, argv[1], RETRO_FMT_AUTO)) {
        fprintf(stderr, "load failed: %s\n", retro_last_error(ctx));
        retro_destroy(ctx);
        return 1;
    }

    retro_set_dec_double(ctx, decDouble);
    retro_set_scan_line_scale(ctx, scanScale);
    retro_set_scan_line_dash(ctx, scanDash);
    retro_set_scan_line_align(ctx, scanAlign);
    retro_set_scan_line_jitter(ctx, scanJitter);
    if (cellWidth > 0) retro_set_cell_width(ctx, cellWidth);
    if (cellHeight > 0) retro_set_cell_height(ctx, cellHeight);

    if (timeSec >= 0 && retro_is_animated(ctx)) {
        int frames = retro_get_frame_count(ctx);
        if (frames > 0) {
            /* Has explicit 0x1A frame separators: seek by frame. */
            retro_seek_frame(ctx, (int)timeSec);
        } else {
            /* Raw VT stream (no frame markers): feed ticks up to timeSec.
               (Previously scaled by a hard-coded /60 duration, which missed
               content — e.g. the bullet trail — that appears at a different
               point in the stream than timeSec/60.) */
            for (double t = 0; t < timeSec; t += 0.1) retro_tick(ctx, 0.1);
        }
    }
    for (int i = 0; i < advanceTicks; i++) {
        retro_tick(ctx, 0.1); /* 100 ms per tick */
    }

    if (probe) {
        printf("cols=%d\nrows=%d\nwidth=%d\nheight=%d\nanimated=%d\nice=%d\nfont_w=%d\nfont_h=%d\nframes=%d\n",
               retro_get_cols(ctx), retro_get_rows(ctx),
               retro_get_width(ctx), retro_get_height(ctx),
               retro_is_animated(ctx), retro_is_ice_colors(ctx),
               retro_get_font_width(ctx), retro_get_font_height(ctx),
               retro_get_frame_count(ctx));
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
