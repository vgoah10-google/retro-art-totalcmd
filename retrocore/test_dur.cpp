/* test_dur.cpp - verify .dur (Durdraw) parsing, frame navigation, per-frame
   variable delay playback, and end-of-stream percent == 1.0 behavior. */
#include "retro_core.h"
#include <cstdio>
#include <cstdlib>
#include <cmath>

static int test_movie(const char* path, int expectedFrames, double minDurSec) {
    RetroContext* c = retro_create();
    if (!retro_load_file_utf8(c, path, RETRO_FMT_AUTO)) {
        printf("FAIL: load failed for %s: %s\n", path, retro_last_error(c));
        retro_destroy(c);
        return 1;
    }
    int fmt = retro_get_format(c);
    int frames = retro_get_frame_count(c);
    int animated = retro_is_animated(c);
    printf("[%s] fmt=%d cols=%d rows=%d animated=%d frames=%d\n",
           path, fmt, retro_get_cols(c), retro_get_rows(c), animated, frames);
    if (fmt != RETRO_FMT_DUR) {
        printf("FAIL: expected format=%d (DUR), got %d\n", RETRO_FMT_DUR, fmt);
        retro_destroy(c);
        return 1;
    }
    if (expectedFrames > 0 && frames != expectedFrames) {
        printf("FAIL: expected %d frames, got %d\n", expectedFrames, frames);
        retro_destroy(c);
        return 1;
    }
    if (animated) {
        if (retro_get_percent(c) > 1e-6) {
            printf("FAIL: initial percent should be 0.0, got %f\n", retro_get_percent(c));
            retro_destroy(c);
            return 1;
        }
        retro_seek_frame(c, frames - 1);
        retro_seek_percent(c, 0.0);
        int ret = 0, ticks = 0, saw2 = 0;
        double elapsed = 0.0;
        for (ticks = 0; ticks < 5000; ticks++) {
            ret = retro_tick(c, 0.1);
            elapsed += 0.1;
            if (ret == 2) { saw2 = 1; break; }
        }
        double endPct = retro_get_percent(c);
        printf("  playback: ticks=%d elapsed=%.1fs saw_end=%d end_percent=%.4f\n",
               ticks + 1, elapsed, saw2, endPct);
        if (!saw2 || std::fabs(endPct - 1.0) > 1e-6) {
            printf("FAIL: expected saw_end=1 and end_percent=1.0\n");
            retro_destroy(c);
            return 1;
        }
        if (minDurSec > 0.0 && elapsed < minDurSec) {
            printf("FAIL: elapsed %.2fs < expected min duration %.2fs (per-frame delay ignored?)\n",
                   elapsed, minDurSec);
            retro_destroy(c);
            return 1;
        }
    }
    retro_destroy(c);
    return 0;
}

int main(int argc, char** argv) {
    if (argc >= 2) {
        return test_movie(argv[1], argc >= 3 ? atoi(argv[2]) : 0, argc >= 4 ? atof(argv[3]) : 0.0);
    }
    int fail = 0;
    fail |= test_movie("examples/test.dur", 4, 0.5);
    fail |= test_movie("examples/test16.dur", 2, 0.2);
    fail |= test_movie("examples/indyz-linuxfire.dur", 3, 0.2);
    fail |= test_movie("examples/rain.dur", 5, 0.5);
    fail |= test_movie("durdraw/durdraw/examples/cm-doge.dur", 4, 8.5);
    fail |= test_movie("durdraw/durdraw/examples/tux-pizza.dur", 15, 0.8);
    fail |= test_movie("durdraw/durdraw/examples/file_id.dur", 0, 0.0);
    return fail ? 1 : 0;
}
