/* test_rip_playback.cpp - verify RIPscrip full-speed initial load,
   115.2 kbps streaming replay, kbps speed scaling, and exact frame seek. */
#include "retro_core.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cmath>
#include <vector>

static std::vector<uint8_t> snapshot_pixels(const RetroContext* c) {
    int w = retro_get_width(c);
    int h = retro_get_height(c);
    const uint8_t* p = retro_get_pixels(c);
    if (!p || w <= 0 || h <= 0) return {};
    return std::vector<uint8_t>(p, p + (size_t)w * h * 4);
}

int main(int argc, char** argv) {
    const char* path = (argc >= 2) ? argv[1] : "examples/BEAR.RIP";
    RetroContext* c = retro_create();
    if (!retro_load_file_utf8(c, path, RETRO_FMT_AUTO)) {
        printf("FAIL: load failed for %s (%s)\n", path, retro_last_error(c));
        retro_destroy(c);
        return 1;
    }

    /* 1. Initial load: full-speed rendered, animated=1, baud=115200, percent=1.0 */
    if (retro_get_format(c) != RETRO_FMT_RIP) {
        printf("FAIL: expected RETRO_FMT_RIP, got %d\n", (int)retro_get_format(c));
        retro_destroy(c);
        return 1;
    }
    if (!retro_is_animated(c)) {
        printf("FAIL: expected retro_is_animated == 1 for RIP\n");
        retro_destroy(c);
        return 1;
    }
    if (retro_get_baud_rate(c) != 115200) {
        printf("FAIL: expected default baud 115200, got %d\n", retro_get_baud_rate(c));
        retro_destroy(c);
        return 1;
    }
    if (std::fabs(retro_get_percent(c) - 1.0) > 1e-6) {
        printf("FAIL: expected initial percent 1.0, got %f\n", retro_get_percent(c));
        retro_destroy(c);
        return 1;
    }
    int frames = retro_get_frame_count(c);
    if (frames <= 10) {
        printf("FAIL: expected >10 RIP frames, got %d\n", frames);
        retro_destroy(c);
        return 1;
    }
    std::vector<uint8_t> finalPx = snapshot_pixels(c);
    if (finalPx.size() != (size_t)640 * 400 * 4) {
        printf("FAIL: unexpected pixel buffer size %zu\n", finalPx.size());
        retro_destroy(c);
        return 1;
    }
    printf("[1] Initial full-speed load OK: frames=%d baud=%d pct=%.3f\n",
           frames, retro_get_baud_rate(c), retro_get_percent(c));

    /* 2. Seek to 0 -> empty canvas -> tick at 115.2 kbps -> matches finalPx on completion */
    retro_seek_percent(c, 0.0);
    if (std::fabs(retro_get_percent(c)) > 1e-6) {
        printf("FAIL: expected percent 0.0 after seek(0), got %f\n", retro_get_percent(c));
        retro_destroy(c);
        return 1;
    }
    std::vector<uint8_t> zeroPx = snapshot_pixels(c);
    if (zeroPx == finalPx) {
        printf("FAIL: canvas at percent 0 should differ from completed frame\n");
        retro_destroy(c);
        return 1;
    }

    int sawMid = 0, sawEnd = 0, ticks = 0;
    for (ticks = 0; ticks < 2000; ticks++) {
        int r = retro_tick(c, 0.02); /* 20ms steps */
        double p = retro_get_percent(c);
        if (p > 0.1 && p < 0.9 && !sawMid) {
            std::vector<uint8_t> midPx = snapshot_pixels(c);
            if (midPx != zeroPx && midPx != finalPx) sawMid = 1;
        }
        if (r == 2) { sawEnd = 1; break; }
    }
    if (!sawMid || !sawEnd) {
        printf("FAIL: replay failed sawMid=%d sawEnd=%d ticks=%d pct=%f\n",
               sawMid, sawEnd, ticks, retro_get_percent(c));
        retro_destroy(c);
        return 1;
    }
    std::vector<uint8_t> endPx = snapshot_pixels(c);
    if (endPx != finalPx) {
        printf("FAIL: replayed end pixels differ from initial full-speed render\n");
        retro_destroy(c);
        return 1;
    }
    printf("[2] 115.2 kbps replay OK: ticks=%d (%.2fs), exact final match\n",
           ticks, ticks * 0.02);

    /* 3. Changing kbps changes byte rate proportionally + clamp guard */
    retro_set_baud_rate(c, 100);
    if (retro_get_baud_rate(c) < 300) {
        printf("FAIL: expected baud clamp >= 300, got %d\n", retro_get_baud_rate(c));
        retro_destroy(c);
        return 1;
    }
    retro_set_baud_rate(c, 14400);
    retro_seek_percent(c, 0.0);
    for (int i = 0; i < 8; i++) retro_tick(c, 0.01); /* 0.08s -> ~115B */
    double pct14k = retro_get_percent(c);

    retro_set_baud_rate(c, 115200);
    retro_seek_percent(c, 0.0);
    for (int i = 0; i < 8; i++) retro_tick(c, 0.01); /* 0.08s -> ~921B */
    double pct115k = retro_get_percent(c);

    double ratio = (pct14k > 0.0) ? (pct115k / pct14k) : 0.0;
    /* Note: stream advances in complete RIP command chunks, so small streams
       quantize slightly around the exact 8.0x byte ratio. */
    if (pct115k >= 0.99 || ratio < 6.0 || ratio > 10.0) {
        printf("FAIL: expected ~8x speed ratio (115200/14400), got %.3f (pct14k=%.4f pct115k=%.4f)\n",
               ratio, pct14k, pct115k);
        retro_destroy(c);
        return 1;
    }
    printf("[3] Baud rate scaling OK: 14.4k=%.4f, 115.2k=%.4f, ratio=%.2fx\n",
           pct14k, pct115k, ratio);

    /* 4. Exact frame seeking: forward vs backward seek to same frame must match byte-for-byte */
    int fA = frames / 4;
    int fB = (frames * 3) / 4;
    retro_seek_percent(c, 0.0);
    retro_seek_frame(c, fA);
    std::vector<uint8_t> fwdA = snapshot_pixels(c);

    retro_seek_frame(c, fB);
    std::vector<uint8_t> fwdB = snapshot_pixels(c);
    if (fwdA == fwdB) {
        printf("FAIL: frames %d and %d produced identical pixels\n", fA, fB);
        retro_destroy(c);
        return 1;
    }

    /* Seek to end then backward to fA */
    retro_seek_frame(c, frames - 1);
    if (snapshot_pixels(c) != finalPx) {
        printf("FAIL: last frame seek != finalPx\n");
        retro_destroy(c);
        return 1;
    }
    retro_seek_frame(c, fA);
    std::vector<uint8_t> backA = snapshot_pixels(c);
    if (backA != fwdA) {
        printf("FAIL: backward seek to frame %d differs from forward seek\n", fA);
        retro_destroy(c);
        return 1;
    }
    printf("[4] Frame seek consistency OK: frame %d/%d forward==backward\n", fA, frames);

    retro_destroy(c);
    printf("ALL RIP PLAYBACK TESTS PASSED\n");
    return 0;
}
