/* ------------------------------------------------------------------ */
/* RIPscrip rendering backend (adapter over RIPlib).                    */
/*                                                                      */
/* RIPlib is a complete, spec-accurate RIPscrip v1.54-v3.2 rendering    */
/* engine in portable C99 (Bresenham lines, midpoint circles/ellipses,  */
/* arcs, pie slices, scanline polygon fill, patterned flood fill, 11    */
/* 8x8 fill patterns, Borland .CHR stroked fonts, COPY/XOR write        */
/* modes, EGA palette).  Rather than re-implement (and re-introduce     */
/* bugs into) those primitives, we host RIPlib and adapt its output to  */
/* RetroArtCore's unified BGRA framebuffer.                             */
/*                                                                      */
/* ISOLATION (critical): the existing cell-grid rasterizer (used by     */
/* NFO/DIZ/ANS/XB/VT/DUR) is untouched.  RIP is pixel-addressed, not   */
/* cell-based, so parse_rip renders the full 640x400 BGRA raster here   */
/* and sets ctx->pixelsReady.  rasterize() sees that flag and returns   */
/* immediately -- the cell/font path is never engaged for RIP.  RIP is  */
/* also a static image (animated=false), so the animation tick/seek     */
/* machinery is not engaged either.  No other format sets pixelsReady,  */
/* so the two paths can never interfere.                                */
/*                                                                      */
/* RIPlib's framebuffer + draw state are process-global (single-session */
/* by design), so all RIP rendering is serialized through one mutex.    */
/* RetroArtCore renders one document at a time, so this is contention-  */
/* free in practice; the mutex just makes it safe if that ever changes. */
/* ------------------------------------------------------------------ */

#include "retro_core.h"
#include "retro_internal.h"

#include "ripscrip.h"
#include "drawing.h"
#include "riplib_platform.h"

#include <cstdint>
#include <cstring>
#include <memory>
#include <mutex>
#include <vector>

namespace {

/* RIPlib renders into a palette-INDEXED framebuffer: EGA colors 0-15 land
   at RIPLIB_PALETTE_BASE (240) .. 255.  We host the 256-entry RGB565 LUT
   that RIPlib reads/writes through its three required host externs. */
constexpr int kRipWidth = 640;
constexpr int kRipHeight = 400;   /* RIPlib scales RIP's 640x350 -> 640x400 (EGA 4:3) */

uint16_t g_rip_palette[256];
std::mutex g_rip_mutex;           /* serializes RIPlib's global draw state */

} /* namespace */

/* --- RIPlib required host externs (C linkage) --------------------- */
extern "C" {

void palette_write_rgb565(uint8_t index, uint16_t rgb565) {
    g_rip_palette[index] = rgb565;
}

uint16_t palette_read_rgb565(uint8_t index) {
    return g_rip_palette[index];
}

/* BBS transmit sink (RIP_QUERY responses, button hotkeys, etc.).  For a
   standalone image viewer there is no modem to answer, so this is a
   silent no-op.  Interaction hotspots could be surfaced here later; the
   static render never depends on it. */
void riplib_host_tx(const char* /*buf*/, int /*len*/) {
}

} /* extern "C" */

namespace {

/* Expand RGB565 -> RGB888 (from RIPlib's rip2ppm example). */
inline void rgb565_to_rgb888(uint16_t v, uint8_t out[3]) {
    out[0] = (uint8_t)((v >> 8) & 0xF8);
    out[1] = (uint8_t)((v >> 3) & 0xFC);
    out[2] = (uint8_t)((v << 3) & 0xF8);
}

} /* namespace */

/* Render a whole .rip byte stream (data/len) into a 640x400 BGRA raster.
   On success returns 1, sets *outW/*outH and fills outPixels
   (width*height*4 bytes, BGRA, top-down). */
int retro_rip_render(const uint8_t* data, size_t len,
                     std::vector<uint8_t>& outPixels, int* outW, int* outH) {
    if (!data || len == 0) return 0;

    std::lock_guard<std::mutex> lock(g_rip_mutex);

    /* RIPlib requires a zeroed rip_state_t before rip_init_first.  It is a
       large struct (embeds a 1MB PSRAM arena), so keep it on the heap. */
    std::unique_ptr<rip_state_t> s(new (std::nothrow) rip_state_t);
    if (!s) return 0;
    std::memset(s.get(), 0, sizeof(rip_state_t));

    std::memset(g_rip_palette, 0, sizeof(g_rip_palette));

    /* Host-owned indexed framebuffer RIPlib draws into. */
    std::vector<uint8_t> fb((size_t)kRipWidth * kRipHeight, 0);

    comp_context_t cctx;
    std::memset(&cctx, 0, sizeof(cctx));
    cctx.target = fb.data();

    /* Bind RIPlib's (global) framebuffer, then init (sets EGA palette +
       parses the compiled-in Borland .CHR stroked fonts once). */
    draw_init(fb.data(), (uint16_t)kRipWidth,
              (uint16_t)kRipWidth, (uint16_t)kRipHeight);
    rip_init_first(s.get());

    /* Feed the whole stream byte-at-a-time (RIPlib has no bulk API).
       Rendering is incremental; when the loop ends the framebuffer is final. */
    for (size_t i = 0; i < len; ++i)
        rip_process(s.get(), &cctx, data[i]);

    /* Map indexed framebuffer -> BGRA raster. */
    outPixels.assign((size_t)kRipWidth * kRipHeight * 4, 0);
    for (int y = 0; y < kRipHeight; ++y) {
        const uint8_t* srcRow = &fb[(size_t)y * kRipWidth];
        uint8_t* dstRow = &outPixels[(size_t)y * kRipWidth * 4];
        for (int x = 0; x < kRipWidth; ++x) {
            uint8_t rgb[3];
            rgb565_to_rgb888(palette_read_rgb565(srcRow[x]), rgb);
            uint8_t* px = &dstRow[(size_t)x * 4];
            px[0] = rgb[2];           /* B */
            px[1] = rgb[1];           /* G */
            px[2] = rgb[0];           /* R */
            px[3] = 255;              /* A */
        }
    }
    *outW = kRipWidth;
    *outH = kRipHeight;

    /* Release RIPlib's per-session PSRAM arena (optional; frees ~1MB). */
    psram_arena_destroy(&s->psram_arena);
    return 1;
}
