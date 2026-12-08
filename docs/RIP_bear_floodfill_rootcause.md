# BEAR.RIP 洪水填充泄漏 — 决定性突破（headless RIPtermJS harness）

**状态**：基线保持 **28/104 ≥90%，BEAR 81.7%**，工作树干净。本次**未改引擎代码**，但构建了一个
决定性诊断工具并取得重大发现。

## 里程碑：可用的 headless RIPtermJS harness
按 Gemini 建议搭建了 `dump_riptermjs.js`：在 Node 里用 mock canvas context 直接驱动仓库内的
**参考实现 `RIPtermJS/src/BGI.js`**（无需 DOM/浏览器），重放 `examples/BEAR.RIP`，并可：
- 在 `_floodfill` 命中 `F(341,152) border=8` 的瞬间冻结，导出**参考侧 pre-fill 完整帧缓冲**
  （`build_out/ref_prefill.fbidx`，640x350 indexed）。
- 通过 `_putpixel_abs` 钩子记录**每个 color-8 像素由哪条 RIP 指令写入**（owner map）。

运行：`node dump_riptermjs.js`。此工具让"白盒逐指令对照"第一次真正可行。

## 决定性发现（三条硬证据）
1. **参考曲线像素列表与我的 C++ 完全一致**：对曲线 `[165] Z`（锚点 347,135→344,139→341,143→340,147,
   cnt=50），Node 参考 BGI 与我的 C++ `floor`-Bernstein 产生**逐字节相同**的点列表（含 (340,146)）。
   ⇒ 再次确认**不是 Bézier 数学差异**。
2. **屏障环几何几乎相同**：把参考 pre-fill 帧与我的引擎 pre-fill 帧（`RIP_FBDUMP` 导出）的
   color-8 掩码 diff，整个口鼻环**只有 4 个 ref-only / 11 个 mine-only 像素**。⇒ 环几何基本正确。
3. **参考实现在 headless 下自己也会泄漏**：用参考自己的 `_floodfill` 算法跑参考 pre-fill 帧，
   填充 **215,568 px（全屏泄漏）**；完整重放参考 BGI.js 也得到 **213,926 个青色像素**。
   而**浏览器 ground truth 只有 462 个青色像素**（被封闭在口鼻内）。

## 关键矛盾（指向真正的根因）
同样的 BGI.js 代码、同样的 pre-fill 状态（都是 3309 个 color-8 屏障像素）、同样的 viewport
（0,0,639,349, clip=false）、同样的 fill.color=11 / writeMode=0：
- **浏览器**：填充封闭在 462 px。
- **Node headless 重放**：泄漏到 213,926 px。

⇒ 差异**不在**填充算法、**不在** Bézier、**不在**屏障环总数，而在**某些 color-8 屏障像素的
位置**：ground truth 在口鼻**顶部 y=144..146** 有一条横向封闭盖，而 headless 重放（以及我的
C++ 引擎）没有画出它。

### 缺失的顶部封闭盖（精确像素）
diff 参考重放 vs ground truth，ground truth 多出、而重放没有的 color-8 像素（共 14 个）：
```
y=144: x=328..335   (8 px 横向)
y=145: x=336..339   (4 px)
y=146: x=341        (1 px)
y=152: x=338        (1 px)
```
正是这条 **y=144 的横向盖**封住了口鼻顶部，让浏览器填充无法向上/向左逃逸。
**但没有任何 `Z`/`L` 描边指令命中这些像素**（已扫描全部曲线/线）。

## 这意味着什么
浏览器渲染出的 y=144 横向 color-8 盖，**既不来自我的 C++ 引擎，也不来自 headless BGI.js 重放**。
可能来源：
- 某条 headless 重放未正确执行/我未重放的指令（`|p` 填充多边形扫描线边缘、`@` 文本、图标、
  或某条被 skip 的 Level-N 指令）。
- 或浏览器与 headless 在某图元（如 `fillpoly` 扫描线、`drawpoly` 自动闭合边）上存在差异。

## 下一步（需在真实浏览器跑 RIPtermJS）
headless 分析已到极限（参考自己在 headless 下也泄漏）。决定性一步是**在真实浏览器里跑
RIPtermJS**（Puppeteer 加载 ripterm.html），在 `F(341,152)` 前冻结，导出浏览器 pre-fill 的
color-8 掩码 + owner map，与 headless 重放 diff，直接看出**是哪条指令在浏览器里画出了 y=144
横向盖**、而 headless/C++ 没画。`dump_riptermjs.js` 的钩子逻辑可几乎原样搬到浏览器 console。

## 已确认排除的方向（勿再重复）
- Bézier 浮点/定点/舍入/t 步进/Bernstein 形式（6 组实验 + 本次逐字节点列表对比）。
- 填充连通性（4/8 连通都试过）。
- Bresenham 象限/端点交换。
- 屏障环总体几何（仅差 4 像素，不足以解释 462 vs 213,926）。

## 工具
- `dump_riptermjs.js`（仓库根）：headless RIPtermJS 重放 + pre-fill 冻结 + owner map。
- `build_out/ref_prefill.fbidx` / `my_prefill.fbidx`：参考/引擎 pre-fill indexed 帧缓冲（可 diff）。
