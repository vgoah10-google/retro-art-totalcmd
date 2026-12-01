/* test_vt_canvas.cpp - reproduce bug: VT canvas size changes during playback.
   Loads a .vt, ticks through it, and records retro_get_height() at each step.
   A correct implementation keeps the canvas size stable (no growth) and the
   playhead advances smoothly. */
#include "retro_core.h"
#include <cstdio>

int main(int argc, char** argv) {
    if (argc < 2) { printf("usage: test_vt_canvas <file.vt>\n"); return 1; }
    RetroContext* c = retro_create();
    if (!retro_load_file_utf8(c, argv[1], RETRO_FMT_VT)) { printf("load failed\n"); return 1; }
    printf("animated=%d frames=%d\n", retro_is_animated(c), retro_get_frame_count(c));
    printf("initial: cols=%d rows=%d w=%d h=%d\n",
           retro_get_cols(c), retro_get_rows(c), retro_get_width(c), retro_get_height(c));
    retro_seek_percent(c, 0);

    int prevH = retro_get_height(c), changes = 0, maxH = 0, minH = 1 << 30;
    int ticks = 0, sawEnd = 0;
    for (ticks = 0; ticks < 2000; ticks++) {
        int r = retro_tick(c, 0.1);
        int h = retro_get_height(c);
        int w = retro_get_width(c);
        if (h != prevH) { changes++; printf("tick %d: height %d -> %d (w=%d)\n", ticks, prevH, h, w); prevH = h; }
        if (h > maxH) maxH = h;
        if (h < minH) minH = h;
        if (r == 2) { sawEnd = 1; printf("end at tick %d\n", ticks); break; }
    }
    printf("result: ticks=%d sawEnd=%d canvas_changes=%d height range [%d..%d]\n",
           ticks, sawEnd, changes, minH, maxH);
    printf("VERDICT: %s\n", (changes == 0) ? "PASS (stable canvas)" : "FAIL (canvas size changed)");
    retro_destroy(c);
    return changes == 0 ? 0 : 1;
}
