# BEAR.RIP flood-fill leak — root cause investigation

## Status
Baseline preserved: **28/104 files >=90%, BEAR 81.7%**. All experiments reverted; tree clean.
This document captures the evidence package for the Gemini thread (`c_ad359288d0a168f4`).

## Symptom
On `examples/BEAR.RIP`, a cyan flood fill (`F seed=(341,152) border=8 fillcolor=11`) leaks out of
the bear's muzzle and floods the entire background (81684 px = 52.5% of BEAR's total mismatch).
References (RIPtermJS `set1/BEAR.png`, `examples/bear_by_syncterm.jpg`) keep it contained.

## Decisive experiments (all measured, all reverted)

| Hypothesis | Test | Result |
|---|---|---|
| fill connectivity | ported RIPtermJS `_floodfill` (4-conn span) exactly into `ripmodel.cpp` | still leaks |
| fill connectivity | 8-connected + diagonal-seal in engine | BEAR 81.7->52.4 (regress) |
| rounding | `floor` -> `lround` in `drawBezier` | BEAR 0.0; regressed BUTFLY/GARFIELD/BIMBO |
| t-stepping | float accumulate -> integer index `i/cnt` | BEAR 0.0 (neutral) |
| Bernstein drift | barycentric anchor at P1 (`x1 + 3u²t(x2-x1)+...`) | BEAR 0.0 (neutral) |
| Bresenham octant | removed engine `y1<=y2` swap to match RIPtermJS | junction byte-identical, neutral |

## Ground-truth vs mine: fill containment proof
Ran 4-connected flood fill (color-8 as border, seed (341,152)) on each outline:
- **Ground-truth outline: CONTAINED, 369 px.** The GT barrier is closed.
- **My no-fill outline: LEAKS, 19584 px.**

=> The fill algorithm is correct. The leak is purely an **outline shape** difference.

## Escape path (leftmost leaked pixel per row vs my barrier, x=335..345)
```
y=146: leak x=211, my barrier [339]
y=147: leak x=211, my barrier [339]
y=148: leak x=210, my barrier [338,339]
y=149: leak x=210, my barrier [337]    <-- barrier drifts left
y=150: leak x=210, my barrier [338]
y=151: leak x=209, my barrier [338]
y=152: leak x=209, my barrier [338]
```
GT barrier is a clean wall at **x=339** rows 146-151; mine drifts 339->337->338. The 1px
leftward drift + a diagonal step opens the tunnel the fill walks through to x~209 (background).

## Key structural finding
**No `Z` curve draws a pixel at x=339, y=146-151** (scanned all curves). The clean GT wall at
x=339 is the *fill's own left boundary* (edge of the contained cyan region), not a drawn outline.
Only curve `[165] Z cnt=50 (347,135)(344,139)(341,143)(340,147)` draws nearby (its tail reaches
x=340 at y=145). My float Bernstein+Bresenham evaluation of `[165]`'s steep tail places pixels
1-2px left of DOS BGI's fixed-point evaluation, opening the tunnel.

## Curve decoder note (fixed during investigation)
The `Z` command is `x1 y1 x2 y2 x3 y3 x4 y4 cnt` (9 base-36 mega-numerals). An early trace
script had fields shifted by one (read `cnt` first); Gemini caught this. Correct decode:
`[145] (342,196)(342,180)(342,164)(342,146) cnt=50` (vertical), `[165] ... (340,147) cnt=50`.

## Open question for Gemini
How to contain the fill given a provably-correct fill + a barrier only 1-2px off:
- (A) leak-guardrail (area cap / edge-touch detection -> re-fill against dilated barrier), but
  BEAR also has a *legitimate* huge sky flood — need a signal to separate them.
- (B) match BGI's exact integer curve algorithm (may not be Bernstein; could be forward-diff /
  de Casteljau with unknown BGI rounding).

## References cross-checked
- `RIPtermJS/src/BGI.js` — `_drawbezier` (Bernstein+floor), `line_bresenham` (no endpoint swap),
  `_floodfill` (4-conn span + viewport-edge guard + fillpixels mask), `parseRIPpoly` (npoints+flat pairs).
- `sbbs/src/syncterm/ripper.c` — `rip_bezier` (mirrors RIPtermJS loop), `draw_line_to`
  (swaps to y1<=y2, integer `de=2*dy-dx`), `broken_flood_fill` (scanline).
