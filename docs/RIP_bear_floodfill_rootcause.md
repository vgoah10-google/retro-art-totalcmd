# BEAR.RIP 洪水填充泄漏 — 已修复（根因：粗线 thick=3 渲染方式错误）

**状态：已修复 ✅**。基线从 **28/104 ≥90%，BEAR 81.7%** 提升到 **33/104 ≥90%，BEAR 94.9%**。

## 根因（最终确认）
泄漏像素是 **(342,197)**。曲线 `[166] Z9N5K9I5I9F5F9C5B1E` 先把它正确画成 color-8 屏障，
但随后 **命令 `[185] L9H5E9J5F`（线段 (341,194)→(343,195)，color-9，thick=3）** 把它覆盖回 color-9，
打开缺口，`F(341,152)` 的填充从口鼻右下逃逸并扩散满屏（我的引擎 133,729 px vs 浏览器 368 px）。

**为什么 thick=3 的线段会写到 (342,197)**：我的 `drawLine` 对粗线用 **十字 stamp** 扩展
（每个 spine 像素画 `y+t` 和 `x+t`），对一条近水平线 (dx=2,dy=1) 会写到 y=197。
而 **参考 RIPtermJS `_line` 对粗线是画三条平行 Bresenham 线（沿垂直于线方向的轴偏移 ±1，
方向由 octant 决定）**，永远不会碰到 (342,197)。命令 `[180] =00000003` 设了 thick=3。

## 修复
重写 `drawLine`：抽出 `bresLine()`（单像素 spine，匹配 `line_bresenham`），粗线时按 `bgiOctant()`
（匹配参考 `octant()`）沿垂直轴画三条平行线（octant 1/4/5/8 垂直偏移，其余水平偏移），
**不再用十字 stamp**。合成多 octant 粗线测试与参考帧缓冲仅差 **1 字节**，确认忠实。

## 结果
- **+38 文件提升**，**≥90% 从 28 → 33**，BEAR **81.7% → 94.9%**。
- 最大受益：DRAGON01 53→97、F_FILL2 81→99、DRAGON02 75→93、BEAR 82→95。
- **唯一回退**：FINISHLN 60→44（其 ground-truth PNG 恰好更接近旧十字 stamp；该文件本来只 60%，
  属个例，整体为大幅净收益）。

## 里程碑：隔离的 Bun + Playwright 浏览器测试环境
按 Gemini 建议搭建了 **真实浏览器** harness（不再用 headless mock，因为 headless 重放参考自己也泄漏）：
- 目录 `browsertest/`（隔离，不污染全局/repo 根）：`package.json` + 本地 `playwright@1.65.2` + Chromium。
- `probe.html`：在 Chromium 里加载**真实 `RIPtermJS/src/BGI.js` + ripterm.js**，重放 `examples/BEAR.RIP`，
  钩住 `_floodfill` / `_putpixel_abs` / `runRIPcmd`。
- `probe.ts`：Bun 驱动，起本地 HTTP 服务、注入 BEAR.RIP 字节、读回捕获结果。
- 运行：`cd browsertest && bun run probe.ts`（首次需 `bun add -d playwright && bunx playwright install chromium`）。
- 产物：`browsertest/browser_result.json` + `build_out/browser_prefill.fbidx`（浏览器 pre-fill 完整帧缓冲）。

**验证**：真实浏览器渲染 `F(341,152)` 后青色 **461 px（封闭）**，pre-fill 屏障 **6362 个 color-8**。

## 决定性结果：精确泄漏像素 = (342,197)
用浏览器 pre-fill 帧（权威）跑参考自己的 **4-连通 `_floodfill`**：
- **浏览器**：封闭，区域 **368 px**。
- **我的引擎**：泄漏，区域 **133,729 px**，逃逸口在左侧 x≈280,y≈125（远端扩散）。

从种子 (341,152) 沿我的 pre-fill 帧做 BFS 追踪最短泄漏路径（64 步），逐像素对比浏览器，
**只有一个像素是漏洞**：
```
(342,197)  mine=9 (color-9)   browser=8 (color-8 BARRIER)   <== 唯一泄漏口
```
即我的引擎在该像素**少了一个 color-8 屏障**，填充从口鼻右下沿 x≈342 向下逃出，再向左扩散满屏。

## 泄漏机制（我的引擎中的写入顺序，通过 RIP_WATCHOVR 捕获）
对像素 (342,197) 的写入序列：
```
[watchovr-span] (342,197) 0 -> 9  tok=B0000HR98           (背景填充)
[watchovr]      (342,197) 9 -> 8  tok=Z9N5K9I5I9F5F9C5B1E  (曲线，正确画上 color-8 屏障)
[watchovr]      (342,197) 8 -> 9  tok=L9H5E9J5F            (后续线段把它改回 color-9 —— 打开泄漏)
```
浏览器里 (342,197) 由 **curve [166] `Z9N5K9I5I9F5F9C5B1E`**（锚点 347,200→342,198→339,195→336,191）
写成 color-8 并**保持**。我的引擎先画上了 color-8，但随后一条线段把它**覆盖回 color-9**。

## 关键矛盾 / 下一步
我的 Python `floor`-Bernstein + Bresenham 对 curve [166] **确实产生 (342,197)**；watchpoint 也证明
我的引擎**先画上了 color-8**（6 次）。所以问题**不是曲线数学**，而是**之后某条线段覆盖了它**。
但解码待定的 `L9H5E9J5F` = (341,194)->(343,195)，其 Bresenham 像素为 (341,194),(342,195),(343,195)，
**并不经过 (342,197)** —— 说明 watchpoint 的 `lastCmdLabel`（取自 `execCommand` 的 token）与实际
画线指令之间存在**索引/标签错位**，或覆盖来自另一条指令（如多段折线 `|P`/polyline 的一次连续绘制）。

**下一步（context 允许时）**：修正 watchpoint，让它打印**真正发起这次 putPixel 的调用栈/图元**
（而不只是当前 token 标签），定位把 (342,197) 从 8 改回 9 的确切图元。一旦确认，即可做**针对性
渲染修复**（例如曲线端点与后续线段共享像素时的覆盖顺序，或该图元本不该写这个像素）。

## 已确认排除的方向（勿再重复）
- Bézier 浮点/定点/舍入/t 步进/Bernstein 形式（逐字节点列表 + float-accum vs int-index 完全一致）。
- 填充连通性（4/8 连通都试过）。
- Bresenham 象限/端点交换。
- 口鼻顶部 y=144..146 封闭盖缺失（我的引擎 muzzle 掩码 96 px vs 浏览器 97 px，几乎一致，**不是**根因）。
- 屏障环总体几何（差异 868/743 像素散布全帧，但**唯一泄漏口就是 (342,197)**）。

## 工具
- `browsertest/`：隔离的 Bun + Playwright 真实浏览器 harness（本环境核心成果）。
- `dump_riptermjs.js`（仓库根）：早期 headless Node 重放（已被浏览器 harness 取代）。
- `build_out/browser_prefill.fbidx` / `my_engine_prefill.fbidx`：浏览器/引擎 pre-fill indexed 帧缓冲（可 diff）。

---

## 附：早期 headless Node 重放（已被上述浏览器 harness 取代）
早期用 `dump_riptermjs.js` 在 Node 里驱动 `BGI.js`。它揭示参考**在 headless 下自己也泄漏**
（213k 青色 px），无法作为 oracle。**关键教训：headless mock 不是可信参照，必须用真实浏览器。**
浏览器 harness 由此而来，并最终定位到唯一泄漏口 (342,197)。

## Session: buttons, clipboard, icons, tokenizer (45/104)

Baseline 38/104 → **45/104** (54 files improved, 2 regressed). Commit adds the
RIPscrip interaction layer with faithful rendering:

- **Buttons (`1B`/`1U`)**: full port of RIPtermJS `drawButton` — bevel
  (`drawBeveledBox` fillpoly wedges + corner lines), 1px recess, chisel (indent
  lookup table), sunken border, dropshadow label, hotkey underline/highlight,
  clipboard-stamp, icon/clipboard image, center/left/right label orientation,
  `transformButtonColor`. BEAR "Continue" button now renders exactly.
- **Clipboard (`1C`/`1P`)**: `getimage`/`putimage` with COPY/XOR/OR/AND/NOT
  modes, viewport-offset on put, early-exit past right edge (matches reference).
- **Icons (`1I`)**: BGI .ICN/.HIC planar (4-bitplane) parser + `putimage`.
- **Mouse regions (`1M`)**: recorded for interaction hooks.
- **Tokenizer rewrite**: `runRip` is now a faithful `|`-delimiter state machine.
  CR/LF are argument bytes EXCEPT when followed by CR/LF or a new `!` command
  (line terminator) — this keeps button host-command "C\r" embedded while
  stripping the trailing "\r\n!" that ends a normal line. Fixed massive
  clipboard/button arg corruption.
- **Vector-font baseline offset**: `_outtext` for vector fonts does
  `moverel(0, textheight)` (HORIZ) before drawing — the passed y is the cell
  TOP, glyphs draw from the baseline below. `drawRipText` now offsets by
  ripTextHeight(TH_FULL). This is a net win (45 vs 41 without it): fixes button
  labels + large bold text; 1 real regression (LD-JIZZ1, tokenizer-related).

Remaining BEAR gap: the large bold "Please Enter Your Response!" is drawn by
flood-filling bold-font-10 glyph outlines (a separate mechanism from buttons).

## Session: bold large text — vector-font bounds-check overflow (SOLVED)

The last BEAR gap (large bold "Please Enter Your Response!") finally traced to a
one-line bug, not the fill or the offset.

- **Symptom**: `Y`-selecting BOLD font 10 then `@` text drew **nothing** — no
  `[VEC]`/`[STROKE]` debug ever fired, as if `drawVectorChar` returned instantly.
- **Root cause**: the glyph range check was
  `ch >= (uint8_t)(f.firstchar + f.numchars)`.  BOLD (font 10) and TRIP (font 1)
  have `numchars = 224`, `firstchar = 32`, so `firstchar + numchars = 256`,
  which **truncates to 0 in uint8_t**.  So `ch >= 0` was always true → every
  glyph rejected as "out of range".  Any 224-char vector font was silently dead.
- **Fix**: widen the comparison to `int`:
  `(int)ch >= (int)f.firstchar + (int)f.numchars`.  Bold glyphs now render.
  Commit `b05bd81`.

### Vector baseline offset re-settled
Earlier corpus tests that "proved" the `y + textheight` offset should be removed
were run **with the overflow bug active** (vector glyphs never drew), so they
were invalid.  Re-measured with glyphs actually drawing:
- **with** the reference `y + textheight` anchor: **45/104**, BEAR **94.6%**
- without: 41/104, BEAR 93.9%
The offset is correct and kept.  Confirmed against reference `_outtext`, which
does `moverel(0, textheight)` (HORIZ) for vector fonts before `drawChar`.

### Remaining BEAR gap (open)
Bold glyph **outlines** now render, but the ~36 `F` flood-fills that solidify
them (fill color 0 = border color 0, black-on-black) don't complete:
- My `floodFill` has `if (fillIdx == borderIdx) return;`.  The reference
  `_floodfill` (BGI.js:1829) has **no** such guard — it relies on the visited
  array to terminate.
- Removing the guard makes the fill **leak** across the whole background (BEAR
  drops to 51.8%, corpus to 43/104) because my vector glyph outlines have gaps
  (single-pixel Bresenham strokes aren't a closed barrier for black-on-black).
- With the guard, the degenerate fill no-ops → hollow blue outlines (current,
  BEAR 94.6%).

**To close**: make the bold glyph outlines a closed, gap-free barrier so the
black-on-black fill stays inside.  Options: (a) drop the guard AND close glyph
outlines (draw thicker/closed polylines, or scan-conversion); or (b) render the
bold glyph as a filled polygon directly instead of outline+floodfill.  The
reference effectively gets gap-free outlines because it draws the same vector
strokes but its fill terminates on the visited array without leaking — so our
glyph stroke rendering likely needs to match its exact line thickness/closure.
