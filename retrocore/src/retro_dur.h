/* retro_dur.h - Durdraw .dur parsing interface. */
#pragma once
#include "retro_internal.h"
#include <vector>

struct DurFrameData {
    std::vector<RetroCell> cells;
    double delay = 0.0;
};

struct DurMovieData {
    int cols = 0, rows = 0;
    double fps = 6.0;
    std::vector<DurFrameData> frames;
};

/* Parse a .dur (gzip-compressed JSON). Returns true on success. */
bool parse_dur(const uint8_t* data, size_t len, DurMovieData& out);
