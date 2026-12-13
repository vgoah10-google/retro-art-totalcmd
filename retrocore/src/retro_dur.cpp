/* retro_dur.cpp - full Durdraw .dur file parser (v5 / v6 / v7 / v8+,
   gzip-compressed or plain JSON, 16-color & 256-color modes, legacy color
   upgrade tables, per-frame variable delays, and Unicode block/mosaic art).

   Reference: durdraw/durdraw/durdraw_file.py, durdraw_color_curses.py,
   durdraw_ui_curses.py (loadFromFile, convertToCurrentFormat, reloadLowColorPairs). */
#include "retro_internal.h"
#include "retro_dur.h"
#include "retro_json.h"
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

extern bool retro_gzip_inflate(const uint8_t* src, size_t srcLen, std::vector<uint8_t>& out);

/* Decode one UTF-8 code point; advances i. Returns 0 at end. */
static uint32_t utf8_decode(const char* s, size_t len, size_t& i) {
    if (i >= len) return 0;
    uint8_t c = (uint8_t)s[i];
    if (c < 0x80) { i++; return c; }
    if ((c & 0xE0) == 0xC0 && i + 1 < len) {
        uint32_t v = ((uint32_t)(c & 0x1F) << 6) | ((uint8_t)s[i + 1] & 0x3F);
        i += 2; return v;
    }
    if ((c & 0xF0) == 0xE0 && i + 2 < len) {
        uint32_t v = ((uint32_t)(c & 0x0F) << 12) |
                     (((uint32_t)((uint8_t)s[i + 1] & 0x3F)) << 6) |
                     ((uint8_t)s[i + 2] & 0x3F);
        i += 3; return v;
    }
    if ((c & 0xF8) == 0xF0 && i + 3 < len) {
        uint32_t v = ((uint32_t)(c & 0x07) << 18) |
                     (((uint32_t)((uint8_t)s[i + 1] & 0x3F)) << 12) |
                     (((uint32_t)((uint8_t)s[i + 2] & 0x3F)) << 6) |
                     ((uint8_t)s[i + 3] & 0x3F);
        i += 4; return v;
    }
    i++;
    return ' ';
}

/* Map a decoded Unicode codepoint to either:
   - a CP437 bitmap font index (< 0x100) for ASCII, CP437 box drawing,
     shades, and standard CP437 symbols, OR
   - a direct Unicode codepoint (>= 0x100) for procedural pixel-exact
     rasterization in retro_core.cpp (Block Elements U+2580-259F,
     Diagonals U+2571-2573, Geometric Triangles U+25E2-25E5,
     Starbursts U+2733-2734, Legacy Computing Symbols U+1FB00-1FB9F). */
uint32_t retro_unicode_to_cell_code(uint32_t cp) {
    if (cp == 0) return ' ';
    if (cp < 0x20 || cp == 0x7F) return ' '; /* strip_unprintable_characters */
    if (cp < 0x80) return cp;

    /* Preserve procedural Unicode art ranges directly (>= 0x100). */
    if (cp == 0x2591) return 0xB0; /* light shade -> CP437 */
    if (cp == 0x2592) return 0xB1; /* medium shade -> CP437 */
    if (cp == 0x2593) return 0xB2; /* dark shade -> CP437 */
    if (cp >= 0x2580 && cp <= 0x259F) return cp; /* Block Elements (half/eighth/quadrants) */
    if (cp >= 0x2571 && cp <= 0x2573) return cp; /* Box diagonals ╱ ╲ ╳ */
    if (cp >= 0x25E2 && cp <= 0x25E5) return cp; /* Triangles ◢ ◣ ◤ ◥ */
    if (cp == 0x2733 || cp == 0x2734) return cp; /* Starbursts ✳ ✴ */
    if (cp >= 0x1FB00 && cp <= 0x1FB9F) return cp; /* Legacy Computing sextants/wedges/eighths */

    /* Complete CP437 box-drawing + common symbols table. */
    switch (cp) {
        /* Box drawing (single, double, mixed) */
        case 0x2500: return 0xC4; /* ─ */
        case 0x2502: return 0xB3; /* │ */
        case 0x250C: return 0xDA; /* ┌ */
        case 0x2510: return 0xBF; /* ┐ */
        case 0x2514: return 0xC0; /* └ */
        case 0x2518: return 0xD9; /* ┘ */
        case 0x251C: return 0xC3; /* ├ */
        case 0x2524: return 0xB4; /* ┤ */
        case 0x252C: return 0xC2; /* ┬ */
        case 0x2534: return 0xC1; /* ┴ */
        case 0x253C: return 0xC5; /* ┼ */
        case 0x2550: return 0xCD; /* ═ */
        case 0x2551: return 0xBA; /* ║ */
        case 0x2552: return 0xD5; /* ╒ */
        case 0x2553: return 0xD6; /* ╓ */
        case 0x2554: return 0xC9; /* ╔ */
        case 0x2555: return 0xB8; /* ╕ */
        case 0x2556: return 0xB7; /* ╖ */
        case 0x2557: return 0xBB; /* ╗ */
        case 0x2558: return 0xD4; /* ╘ */
        case 0x2559: return 0xD3; /* ╙ */
        case 0x255A: return 0xC8; /* ╚ */
        case 0x255B: return 0xBE; /* ╛ */
        case 0x255C: return 0xBD; /* ╜ */
        case 0x255D: return 0xBC; /* ╝ */
        case 0x255E: return 0xC6; /* ╞ */
        case 0x255F: return 0xC7; /* ╟ */
        case 0x2560: return 0xCC; /* ╠ */
        case 0x2561: return 0xB5; /* ╡ */
        case 0x2562: return 0xB6; /* ╢ */
        case 0x2563: return 0xB9; /* ╣ */
        case 0x2564: return 0xD1; /* ╤ */
        case 0x2565: return 0xD2; /* ╥ */
        case 0x2566: return 0xCB; /* ╦ */
        case 0x2567: return 0xCF; /* ╧ */
        case 0x2568: return 0xD0; /* ╨ */
        case 0x2569: return 0xCA; /* ╩ */
        case 0x256A: return 0xD8; /* ╪ */
        case 0x256B: return 0xD7; /* ╫ */
        case 0x256C: return 0xCE; /* ╬ */
        /* Rounded box corners fallback to single corners */
        case 0x256D: return 0xDA; /* ╭ */
        case 0x256E: return 0xBF; /* ╮ */
        case 0x256F: return 0xD9; /* ╯ */
        case 0x2570: return 0xC0; /* ╰ */
        /* Common CP437 geometric / punctuation / Greek / math glyphs */
        case 0x00A0: return ' ';  /* NBSP */
        case 0x00A1: return 0xAD; /* ¡ */
        case 0x00A2: return 0x9B; /* ¢ */
        case 0x00A3: return 0x9C; /* £ */
        case 0x00A5: return 0x9D; /* ¥ */
        case 0x00A7: return 0x15; /* § */
        case 0x00AB: return 0xAE; /* « */
        case 0x00AC: return 0xAA; /* ¬ */
        case 0x00B0: return 0xF8; /* ° */
        case 0x00B1: return 0xF1; /* ± */
        case 0x00B2: return 0xFD; /* ² */
        case 0x00B5: return 0xE6; /* µ */
        case 0x00B6: return 0x14; /* ¶ */
        case 0x00B7: return 0xFA; /* · */
        case 0x00BB: return 0xAF; /* » */
        case 0x00BC: return 0xAC; /* ¼ */
        case 0x00BD: return 0xAB; /* ½ */
        case 0x00BF: return 0xA8; /* ¿ */
        case 0x00F7: return 0xF6; /* ÷ */
        case 0x0393: return 0xE2; /* Γ */
        case 0x0398: return 0xE9; /* Θ */
        case 0x03A3: return 0xE4; /* Σ */
        case 0x03A6: return 0xE8; /* Φ */
        case 0x03A9: return 0xEA; /* Ω */
        case 0x03B1: return 0xE0; /* α */
        case 0x03B2: return 0xE1; /* β */
        case 0x03B4: return 0xEB; /* δ */
        case 0x03B5: return 0xEE; /* ε */
        case 0x03C0: return 0xE3; /* π */
        case 0x03C3: return 0xE5; /* σ */
        case 0x03C4: return 0xE7; /* τ */
        case 0x03C6: return 0xED; /* φ */
        case 0x2022: return 0x07; /* • */
        case 0x2190: return 0x1B; /* ← */
        case 0x2191: return 0x18; /* ↑ */
        case 0x2192: return 0x1A; /* → */
        case 0x2193: return 0x19; /* ↓ */
        case 0x2194: return 0x1D; /* ↔ */
        case 0x2195: return 0x12; /* ↕ */
        case 0x2219: return 0xF9; /* ∙ */
        case 0x221A: return 0xFB; /* √ */
        case 0x221E: return 0xEC; /* ∞ */
        case 0x2248: return 0xF7; /* ≈ */
        case 0x2261: return 0xF0; /* ≡ */
        case 0x2264: return 0xF3; /* ≤ */
        case 0x2265: return 0xF2; /* ≥ */
        case 0x25A0: return 0xFE; /* ■ */
        case 0x25AC: return 0x16; /* ▬ */
        case 0x25B2: return 0x1E; /* ▲ */
        case 0x25BA: return 0x10; /* ► */
        case 0x25BC: return 0x1F; /* ▼ */
        case 0x25C4: return 0x11; /* ◄ */
        case 0x25CB: return 0x09; /* ○ */
        case 0x25CF: return 0x07; /* ● */
        case 0x263A: return 0x01; /* ☺ */
        case 0x263B: return 0x02; /* ☻ */
        case 0x263C: return 0x0F; /* ☼ */
        case 0x2660: return 0x06; /* ♠ */
        case 0x2663: return 0x05; /* ♣ */
        case 0x2665: return 0x03; /* ♥ */
        case 0x2666: return 0x04; /* ♦ */
        case 0x266A: return 0x0D; /* ♪ */
        case 0x266B: return 0x0E; /* ♫ */
        default: return ' ';
    }
}

/* Legacy color conversion tables verbatim from durdraw/durdraw_color_curses.py
   for formatVersion < 7 (v5 / v6 files). */
static const int k_legacy_256_to_256[17] = {
    0,  7,  3,  5,  1,  6,  2,  4, 16,
    12, 10, 14,  9, 13, 11, 15,  8
};
static const int k_legacy_16_to_256[17] = {
    0,  7,  3,  5,  1,  6,  2,  4, 16,
    15, 11, 13,  9, 14, 10, 12,  8
};
static const int k_legacy_16_to_16[17] = {
    0,  8,  4,  6,  2,  7,  3,  5,  1,
    16, 12, 14, 10, 15, 11, 13,  9
};
static const int k_legacy_16_to_16_bg[9] = {
    0,  7,  3,  5,  1,  6,  2,  4,  8
};

static bool is_color_format_16(const std::string& s) {
    return s.size() >= 2 && s[0] == '1' && s[1] == '6';
}

/* Map a Durdraw color pair [rawFg, rawBg] to RetroArtCore palette indices
   (0..15 VGA/TheDraw order, 16..231 xterm 6x6x6 cube, 232..255 greyscale). */
static void map_dur_color(int rawFg, int rawBg, double fver, bool is16Mode,
                          bool hasHighColors, uint16_t& outFg, uint16_t& outBg) {
    int fg = rawFg;
    int bg = rawBg;
    bool effective16 = is16Mode;

    /* Upgrade v5/v6 legacy color indices to v7/v8 representation
       (matches durdraw_ui_curses.py:convertToCurrentFormat). */
    if (fver < 7.0) {
        if (hasHighColors) {
            if (fg >= 1 && fg <= 16) fg = k_legacy_256_to_256[fg];
            effective16 = false;
        } else if (is16Mode) {
            if (fg >= 1 && fg <= 16) fg = k_legacy_16_to_16[fg];
            if (bg >= 1 && bg <= 8)  bg = k_legacy_16_to_16_bg[bg];
            effective16 = true;
        } else {
            if (fg >= 1 && fg <= 16) fg = k_legacy_16_to_256[fg];
            effective16 = false;
        }
    }

    if (effective16) {
        /* Durdraw 16-color mode: fg is 1-based (1=black, 2..16 -> VGA 1..15);
           bg is 0/8=black, 1..7 -> VGA 1..7 (or 9..16 -> bright VGA 8..15). */
        int vfg;
        if (fg <= 1) vfg = 0;
        else if (fg <= 16) vfg = fg - 1;
        else vfg = 7; /* out-of-range fallback matches durdraw_file.py:338 ([8,0]->VGA 7) */

        int vbg;
        if (bg <= 0 || bg == 8) vbg = 0;
        else if (bg <= 7) vbg = bg;
        else if (bg <= 16) vbg = bg - 1;
        else vbg = 0;

        outFg = (uint16_t)vfg;
        outBg = (uint16_t)vbg;
    } else {
        /* Durdraw 256-color mode: fg 0..15 uses VGA/TheDraw order (matching
           reloadLowColorPairs) and 16..255 uses standard xterm-256.
           Background is always stripped to 0 (black/default) per
           durdraw_ui_curses.py:strip_backgrounds & initColorPairs_256color. */
        if (fg < 0) fg = 0;
        if (fg > 255) fg = 255;
        outFg = (uint16_t)fg;
        outBg = 0;
    }
}

bool parse_dur(const uint8_t* data, size_t len, DurMovieData& out) {
    out = DurMovieData();
    if (!data || len < 2) return false;

    /* Support both gzip-compressed (.dur standard) and plain uncompressed JSON. */
    std::string text;
    if (data[0] == 0x1F && data[1] == 0x8B) {
        std::vector<uint8_t> json;
        if (!retro_gzip_inflate(data, len, json)) return false;
        text.assign((const char*)json.data(), json.size());
    } else {
        text.assign((const char*)data, len);
    }

    Json root;
    if (!json_parse(text, root)) return false;
    const Json* movie = root.get("DurMovie");
    if (!movie || !movie->isObj()) return false;

    const Json* fmt = movie->get("colorFormat");
    std::string colorFormat = (fmt && fmt->type == Json::JStr) ? fmt->str : "256";
    const Json* ver = movie->get("formatVersion");
    double fver = ver ? ver->asNum(8.0) : 8.0;
    bool is16Mode = is_color_format_16(colorFormat);

    int cols = 0, rows = 0;
    const Json* cj = movie->get("columns");
    const Json* lj = movie->get("lines");
    if (!cj) cj = movie->get("sizeX");
    if (!lj) lj = movie->get("sizeY");
    if (cj) cols = (int)cj->asNum(80);
    if (lj) rows = (int)lj->asNum(25);
    if (cols < 1) cols = 80;
    if (rows < 1) rows = 25;
    if (cols > 4096) cols = 4096;
    if (rows > 4096) rows = 4096;
    out.cols = cols;
    out.rows = rows;

    const Json* fr = movie->get("framerate");
    if (fr) out.fps = fr->asNum(6.0);
    if (out.fps < 0.1) out.fps = 6.0;

    const Json* frames = movie->get("frames");
    if (!frames || !frames->isArr() || frames->size() == 0) return false;

    /* v5/v6/v7 store colorMap as [column][line]; v8+ stores [line][column]. */
    bool colMajor = fver < 8.0;

    /* For formatVersion < 7, pre-scan all frames for high colors (fg > 16)
       exactly as durdraw_movie.py:contains_high_colors() does. */
    bool hasHighColors = false;
    if (fver < 7.0) {
        for (size_t f = 0; f < frames->size() && !hasHighColors; f++) {
            const Json* cmap = frames->arr[f].get("colorMap");
            if (!cmap || !cmap->isArr()) continue;
            for (size_t a = 0; a < cmap->size() && !hasHighColors; a++) {
                const Json& sub = cmap->arr[a];
                if (!sub.isArr()) continue;
                for (size_t b = 0; b < sub.size(); b++) {
                    const Json& pair = sub.arr[b];
                    if (pair.isArr() && pair.size() >= 1 && (int)pair.arr[0].asNum(0) > 16) {
                        hasHighColors = true;
                        break;
                    }
                }
            }
        }
    }

    for (size_t f = 0; f < frames->size(); f++) {
        const Json* frame = &frames->arr[f];
        const Json* contents = frame->get("contents");
        const Json* cmap = frame->get("colorMap");
        const Json* delay = frame->get("delay");
        if (!contents || !contents->isArr()) continue;

        DurFrameData df;
        df.cells.assign((size_t)cols * rows, RetroCell{32, 7, 0, 0, 0});

        for (int line = 0; line < rows && (size_t)line < contents->size(); line++) {
            const Json& rowj = contents->arr[line];
            const std::string& s = rowj.asStr();
            size_t si = 0;
            for (int col = 0; col < cols; col++) {
                uint32_t cp = (si < s.size()) ? utf8_decode(s.c_str(), s.size(), si) : ' ';
                uint32_t code = retro_unicode_to_cell_code(cp);

                int rawFg = is16Mode ? 8 : 7;
                int rawBg = 0;
                if (cmap && cmap->isArr()) {
                    const Json* cell = nullptr;
                    if (colMajor) {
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
                    if (cell && cell->isArr()) {
                        if (cell->size() >= 1) rawFg = (int)cell->arr[0].asNum(rawFg);
                        if (cell->size() >= 2) rawBg = (int)cell->arr[1].asNum(0);
                    }
                }

                uint16_t mappedFg = 7, mappedBg = 0;
                map_dur_color(rawFg, rawBg, fver, is16Mode, hasHighColors, mappedFg, mappedBg);

                RetroCell& c2 = df.cells[(size_t)line * cols + col];
                c2.code = code;
                c2.fg = mappedFg;
                c2.bg = mappedBg;
            }
        }

        double d = delay ? delay->asNum(0.0) : 0.0;
        df.delay = (d > 0.0) ? d : 0.0;
        out.frames.push_back(std::move(df));
    }
    return !out.frames.empty();
}
