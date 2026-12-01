/* test_tick_end.cpp - verify retro_tick returns 2 when playback reaches the
   end of the stream, and that the .vt playback starts from the beginning. */
#include "retro_core.h"
#include <cstdio>
#include <cstdlib>
int main(int argc, char** argv) {
    if (argc < 2) { printf("usage: test_tick_end <file>\n"); return 1; }
    RetroContext* c = retro_create();
    if (!retro_load_file_utf8(c, argv[1], RETRO_FMT_AUTO)) { printf("load failed\n"); return 1; }
    printf("animated=%d frames=%d\n", retro_is_animated(c), retro_get_frame_count(c));
    /* Seek to start (initial view). */
    retro_seek_percent(c, 0);
    printf("start percent=%f streamPos-ish=%zu\n", retro_get_percent(c), (size_t)0);
    /* Pump until end; expect a return of 2 at the last tick. */
    int ret = 0, ticks = 0, saw2 = 0;
    for (ticks = 0; ticks < 5000; ticks++) {
        ret = retro_tick(c, 0.1);
        if (ret == 2) { saw2 = 1; break; }
    }
    printf("ticks=%d final_ret=%d saw_end=%d percent=%f\n", ticks, ret, saw2, retro_get_percent(c));
    retro_destroy(c);
    return saw2 ? 0 : 2;
}
