/* retro_dur.cpp - parse Durdraw .dur files (gzip-compressed JSON).
   Produces a set of frames (each a full cols*rows grid of cells with per-cell
   fg/bg from the colorMap), matching Durdraw's frame-based refresh model. */
#include "retro_internal.h"
#include "retro_dur.h"
#include "retro_json.h"
#include <cstdlib>
#include <cstring>
#include <vector>

extern bool retro_gzip_inflate(const uint8_t* src, size_t srcLen, std::vector<uint8_t>& out);

/* Map a UTF-8 code point to a CP437 byte for the common block/line glyphs
   used by ANSI art; ASCII stays as-is; everything else becomes ' '. */
static uint8_t utf8_to_cp437(uint32_t cp) {
    if (cp < 0x80) return (uint8_t)cp;
    switch (cp) {
        case 0x2588: return 0xDB; /* full block */
        case 0x2584: return 0xDC; /* lower half */
        case 0x2580: return 0xDF; /* upper half */
        case 0x2591: return 0xB0; /* light shade */
        case 0x2592: return 0xB1; /* medium shade */
        case 0x2593: return 0xB2; /* dark shade */
        case 0x2500: return 0xC4; /* light horizontal */
        case 0x2502: return 0xB3; /* light vertical */
        case 0x250C: return 0xDA; /* down-right */
        case 0x2510: return 0xBF; /* down-left */
        case 0x2514: return 0xC0; /* up-right */
        case 0x2518: return 0xD9; /* up-left */
        default: return ' ';
    }
}

/* Decode one UTF-8 code point; advances p. Returns 0 at end. */
static uint32_t utf8_decode(const char* s, size_t len, size_t& i) {
    if (i >= len) return 0;
    uint8_t c = (uint8_t)s[i];
    if (c < 0x80) { i++; return c; }
    if ((c & 0xE0) == 0xC0 && i + 1 < len) {
        uint32_t v = ((c & 0x1F) << 6) | ((uint8_t)s[i + 1] & 0x3F);
        i += 2; return v;
    }
    if ((c & 0xF0) == 0xE0 && i + 2 < len) {
        uint32_t v = ((c & 0x0F) << 12) | (((uint8_t)s[i + 1] & 0x3F) << 6) | ((uint8_t)s[i + 2] & 0x3F);
        i += 3; return v;
    }
    if ((c & 0xF8) == 0xF0 && i + 3 < len) {
        uint32_t v = ((c & 0x07) << 18) | (((uint8_t)s[i + 1] & 0x3F) << 12) | (((uint8_t)s[i + 2] & 0x3F) << 6) | ((uint8_t)s[i + 3] & 0x3F);
        i += 4; return v;
    }
    i++;
    return c;
}

static int color_index(const Json* c, const std::string& fmt) {
    if (!c || c->type != Json::JArr || c->size() < 1) return 7;
    int idx = (int)c->arr[0].asNum(7);
    /* 16-colour mode stores index 1..16; map to 0..15. */
    if (fmt == "16" && idx >= 1 && idx <= 16) idx -= 1;
    if (idx < 0) idx = 0;
    if (idx > 255) idx = 255;
    return idx;
}

bool parse_dur(const uint8_t* data, size_t len, DurMovieData& out) {
    out = DurMovieData();
    /* Decompress the gzip JSON. */
    std::vector<uint8_t> json;
    if (!retro_gzip_inflate(data, len, json)) return false;
    std::string text((const char*)json.data(), json.size());
    Json root;
    if (!json_parse(text, root)) return false;
    const Json* movie = root.get("DurMovie");
    if (!movie || !movie->isObj()) return false;

    const Json* fmt = movie->get("colorFormat");
    std::string colorFormat = (fmt && fmt->type == Json::JStr) ? fmt->str : "256";
    const Json* ver = movie->get("formatVersion");
    double fver = ver ? ver->asNum(8) : 8;

    int cols = 0, rows = 0;
    const Json* cj = movie->get("columns");
    const Json* lj = movie->get("lines");
    if (!cj) cj = movie->get("sizeX");
    if (!lj) lj = movie->get("sizeY");
    if (cj) cols = (int)cj->asNum(80);
    if (lj) rows = (int)lj->asNum(25);
    if (cols < 1) cols = 80;
    if (rows < 1) rows = 25;
    out.cols = cols;
    out.rows = rows;

    const Json* fr = movie->get("framerate");
    if (fr) out.fps = fr->asNum(6.0);
    if (out.fps < 0.1) out.fps = 6.0;

    const Json* frames = movie->get("frames");
    if (!frames || !frames->isArr()) return false;

    for (size_t f = 0; f < frames->size(); f++) {
        const Json* frame = &frames->arr[f];
        const Json* contents = frame->get("contents");
        const Json* cmap = frame->get("colorMap");
        const Json* delay = frame->get("delay");
        if (!contents || !contents->isArr()) continue;

        DurFrameData df;
        df.cells.assign((size_t)cols * rows, RetroCell{32, 15, 0});
        /* Version 7 stores colorMap as [column][line]; v8 as [line][column]. */
        bool v7 = fver < 8;
        for (int line = 0; line < rows && (size_t)line < contents->size(); line++) {
            const Json& rowj = contents->arr[line];
            std::string s = rowj.asStr();
            size_t si = 0;
            for (int col = 0; col < cols; col++) {
                uint32_t cp = utf8_decode(s.c_str(), s.size(), si);
                uint8_t code = utf8_to_cp437(cp);
                int fg = 7, bg = 0;
                if (cmap && cmap->isArr()) {
                    const Json* cell = nullptr;
                    if (v7) {
                        if ((size_t)col < cmap->size()) {
                            const Json& cl = cmap->arr[col];
                            if (cl.isArr() && (size_t)line < cl.size()) cell = &cl.arr[line];
                        }
                    } else {
                        if ((size_t)line < cmap->size()) {
                            const Json& cl = cmap->arr[line];
                            if (cl.isArr() && (size_t)col < cl.size()) cell = &cl.arr[col];
                        }
                    }
                    if (cell) {
                        fg = color_index(cell, colorFormat);
                        if (cell->size() > 1) {
                            int bgv = (int)cell->arr[1].asNum(0);
                            if (colorFormat == "16" && bgv >= 1 && bgv <= 16) bgv -= 1;
                            bg = bgv;
                        }
                    }
                }
                RetroCell& c2 = df.cells[(size_t)line * cols + col];
                c2.code = code; c2.fg = (uint16_t)fg; c2.bg = (uint16_t)bg;
            }
        }
        df.delay = delay ? delay->asNum(0) : 0.0;
        out.frames.push_back(std::move(df));
    }
    return !out.frames.empty();
}
