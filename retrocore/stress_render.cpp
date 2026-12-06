/* stress_render.cpp - render every example at many ticks to reproduce the
   Total Commander preview crash outside TC. Exit non-zero on crash (caught by
   the wrapper). Build: see stress_build.bat */
#include "retro_core.h"
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

static void render_one(const char* path, double pct, long ticks)
{
    RetroContext* c = retro_create();
    if (!c) { fprintf(stderr, "create failed\n"); return; }
    if (!retro_load_file_utf8(c, path, RETRO_FMT_AUTO)) { retro_destroy(c); return; }
    if (ticks >= 0) { for (long i = 0; i < ticks; ++i) retro_tick(c, 0.033); }
    else retro_seek_percent(c, pct);
    int w = retro_get_width(c), h = retro_get_height(c);
    const uint8_t* px = retro_get_pixels(c);
    if (px && w > 0 && h > 0) {
        /* touch every row's last pixel to catch stride/overflow */
        volatile uint8_t sink = 0;
        for (int y = 0; y < h; ++y)
            sink ^= px[((size_t)y * w + (w - 1)) * 4 + 3];
        (void)sink;
    }
    retro_destroy(c);
}

int main(int argc, char** argv)
{
    std::vector<std::string> files;
    for (int i = 1; i < argc; ++i) files.push_back(argv[i]);
    if (files.empty()) { fprintf(stderr, "usage: stress file...\n"); return 2; }
    for (size_t f = 0; f < files.size(); ++f) {
        fprintf(stderr, "[%zu/%zu] %s\n", f + 1, files.size(), files[f].c_str());
        /* static seek + a run of animation ticks */
        for (double p = 0.0; p <= 1.0; p += 0.05) render_one(files[f].c_str(), p, -1);
        for (long tk = 0; tk < 400; tk += 7) render_one(files[f].c_str(), -1, tk);
    }
    fprintf(stderr, "stress done\n");
    return 0;
}