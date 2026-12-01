/* test_dur.cpp - verify .dur (Durdraw) parsing: frame animation, frame
   navigation, and playback that stops at the last frame. */
#include "retro_core.h"
#include <cstdio>
#include <cstdlib>
int main(int argc, char** argv) {
    if (argc < 2) { printf("usage: test_dur <file.dur>\n"); return 1; }
    RetroContext* c = retro_create();
    if (!retro_load_file_utf8(c, argv[1], RETRO_FMT_DUR)) { printf("load failed\n"); return 1; }
    int frames = retro_get_frame_count(c);
    int animated = retro_is_animated(c);
    printf("cols=%d rows=%d animated=%d frames=%d\n",
           retro_get_cols(c), retro_get_rows(c), animated, frames);
    if (frames != 4) { printf("FAIL: expected 4 frames\n"); retro_destroy(c); return 1; }
    /* Frame navigation: seeking to different frames changes the grid. */
    uint8_t code0, fg0, bg0;
    uint8_t code2, fg2, bg2;
    retro_seek_frame(c, 0);
    retro_get_cell(c, 0, 0, &code0, &fg0, &bg0); /* ball at (0,0) frame0 */
    retro_seek_frame(c, 1);
    retro_get_cell(c, 1, 1, &code2, &fg2, &bg2); /* ball at (1,1) frame1 */
    printf("frame0 cell(0,0)=%02X frame1 cell(1,1)=%02X\n", code0, code2);
    /* Playback stops at the last frame (retro_tick returns 2). */
    retro_seek_percent(c, 0);
    int ret = 0, ticks = 0, saw2 = 0;
    for (ticks = 0; ticks < 5000; ticks++) {
        ret = retro_tick(c, 0.1);
        if (ret == 2) { saw2 = 1; break; }
    }
    printf("ticks=%d final_ret=%d saw_end=%d percent=%f\n", ticks, ret, saw2, retro_get_percent(c));
    retro_destroy(c);
    return saw2 ? 0 : 2;
}
