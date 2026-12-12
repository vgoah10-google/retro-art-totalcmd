# VT100 渲染与播放深度对比分析：子弹头失真、ASCII 网格校验与历史坑点复盘

> **调试分支**：`feat/vt-render-opt`（与 `main` 隔离）
> **对照基准**：[dont-worry-by-term.jpg](file:///V:/pi-retro-art-totalcmd/examples/dont-worry-by-term.jpg)（真实 Windows Terminal 渲染，1578×837） vs 当前 `retrocore` / `retro_render.exe`
> **关联文档**：[VT100 扫描线平滑原理（pv 子弹轨迹）.md](file:///V:/pi-retro-art-totalcmd/docs/VT100%20%E6%89%AB%E6%8F%8F%E7%BA%BF%E5%B9%B3%E6%BB%91%E5%8E%9F%E7%90%86%EF%BC%88pv%20%E5%AD%90%E5%BC%B9%E8%BD%A8%E8%BF%B9%EF%BC%89.md)、[VT100 控制序列踩坑.md](file:///V:/pi-retro-art-totalcmd/docs/%20VT100%20%E6%8E%A7%E5%88%B6%E5%BA%8F%E5%88%97%E8%B8%A9%E5%9D%91.md)

---

## 1. ASCII 码与字符网格逐格比对（终端模拟 vs 渲染引擎）

将 [dont-worry.vt](file:///V:/pi-retro-art-totalcmd/examples/dont-worry.vt)（15,305 字节）分别送入标准 VT100 模拟器与项目 `retrocore` 引擎（通过 `retro_get_cell` 导出终帧全部单元格），逐格比对结果如下：

1. **流内使用的全部控制指令**：仅包含 5 类转义序列 `CSI(H)`、`CSI(J)`、`CSI(m)`、`ESC(0`、`ESC(B)` 及控制符 `0x07 (BEL)`、`0x0A (LF)`；在 `ESC(0` 下仅用到 9 个 DEC 特殊图形字节：`f j m o p q r s x`（映射为 `° ┘ └ ⎺ ⎻ ─ ⎼ ⎽ │`）。
2. **字符码点逐格比对差异：`0 diffs`（100% 一致）**：
   - `retro_ansi.cpp` 的字符流解析、光标定位和 DEC 特殊图形集映射完全准确，子弹头所在第 6、7 行原始 ASCII 字节与 DEC Unicode 如下：
     ```text
     R06 RAW:          srqpopqrrrrrrr((( 0 0 )))rrrrrrrrrrrrrrrrrrrrrrrrrrrrrrrrrrrrrrrrrrrrrr
     R06 DEC:          ⎽⎼─⎻⎺⎻─⎼⎼⎼⎼⎼⎼⎼((( 0 0 )))⎼⎼⎼⎼⎼⎼⎼⎼⎼⎼⎼⎼⎼⎼⎼⎼⎼⎼⎼⎼⎼⎼⎼⎼⎼⎼⎼⎼⎼⎼⎼⎼⎼⎼⎼⎼⎼⎼⎼⎼⎼⎼⎼⎼⎼⎼
     R07 RAW:          opqrsrqppppppp((( .x. )))pppppppppppppppppppppppppppppppppppppppppppppp
     R07 DEC:          ⎺⎻─⎼⎽⎼─⎻⎻⎻⎻⎻⎻⎻((( .│. )))⎻⎻⎻⎻⎻⎻⎻⎻⎻⎻⎻⎻⎻⎻⎻⎻⎻⎻⎻⎻⎻⎻⎻⎻⎻⎻⎻⎻⎻⎻⎻⎻⎻⎻⎻⎻⎻⎻⎻⎻⎻⎻⎻⎻⎻⎻
     ```
3. **SGR 亮度属性存在 100% 丢失**：
   - 终端模拟统计全图非空字符：`ESC[1m`（Bold）共 **143 格**（正好是**整个小人本体**），`ESC[0m`（Normal）共 **409 格**（所有箭、山坡、子弹、文字）。
   - 项目中 [parse_ans_anim](file:///V:/pi-retro-art-totalcmd/retrocore/src/retro_core.cpp#L545) 与 [retro_seek_percent](file:///V:/pi-retro-art-totalcmd/retrocore/src/retro_core.cpp#L1412) 将默认前景色 `defFg` 写死为 `15`（亮白 `#FFFFFF`），导致 `ESC[1m`（`15 | 8 = 15`）与 `ESC[0m`（`15`）**完全同色**，小人与子弹/箭矢的前后景亮度层次彻底消失。

> **结论**：`dont-worry.vt` 的画面差异**不是 ASCII 解析错误**，而是全部出在 **光栅化几何（尤其是子弹头扫描线）+ 亮度默认色 + 画布扩容 + 播放寻址逻辑**。

---

## 2. 子弹头渲染差异的像素级实测与历史 4 大“坑”复盘

对 [dont-worry-by-term.jpg](file:///V:/pi-retro-art-totalcmd/examples/dont-worry-by-term.jpg) 子弹区域做连通域像素测量，测得终端单元格精确步距为 **`11 × 24 px`**（字形本体 `(` / `0` 占行内 `y=+4..+20`，高 `17px`，上下留有行距留白），第 6 行 `srqpopqrrrrrrr` 每一格的实测像素为：

| 列 | 原始 ASCII | DEC 字符 | 实测 X 坐标 (`x0..x1`) | 实测宽度 / 11px | 实测 Y 坐标（相对 24px 格顶） |
|---|---|---|---|---|---|
| 10 | `s` | `U+23BD` (scan 9) | `108..112` | **`5px` (45.5%)** | `197`（`+17px`, **71%**） |
| 11 | `r` | `U+23BC` (scan 7) | `119..123` | **`5px` (45.5%)** | `193`（`+13px`, **54%**） |
| 12 | `q` | `U+2500` (scan 5) | `130..140` | **`11px` (100%)** | `190..191`（`+10.5px`, **44%**） |
| 13 | `p` | `U+23BB` (scan 3) | `141..145`（与列12无缝相接） | **`5px` (45.5%)** | `189..190`（`+9.5px`, **40%**） |
| 14 | `o` | `U+23BA` (scan 1) | `152..156` | **`5px` (45.5%)** | `185..186`（`+5.5px`, **23%**） |
| 15 | `p` | `U+23BB` (scan 3) | `163..167` | **`5px` (45.5%)** | `189..190`（`+9.5px`, **40%**） |
| 16 | `q` | `U+2500` (scan 5) | `174..184` | **`11px` (100%)** | `190..191`（`+10.5px`, **44%**） |
| 17..23 | `r` × 7 | `U+23BC` (scan 7) | `185..189`, `196..200`... | **`5px` (45.5%)** | `193`（`+13px`, **54%**） |

由此直接暴露出此前文档（[VT100 扫描线平滑原理（pv 子弹轨迹）.md](file:///V:/pi-retro-art-totalcmd/docs/VT100%20%E6%89%AB%E6%8F%8F%E7%BA%BF%E5%B9%B3%E6%BB%91%E5%8E%9F%E7%90%86%EF%BC%88pv%20%E5%AD%90%E5%BC%B9%E8%BD%A8%E8%BF%B9%EF%BC%89.md)）与旧代码优化中的 **4 个严重坑点**：

### 坑 1（文档事实写反）：旧文档把 `o/p` 与 `r/s` 的映射表写反了
- 旧文档第 65–69 行错写为 `p→1, o→3, q→5, s→7, r→9`，导致把 `R06 = srqpopqrrrrrrr` 错算成锯齿状的 `7 9 5 1 3 5 9 9 9`。
- 实际 VT100 规范、`retro_ansi.cpp:86-90` 与终端实测均为 **`o=1, p=3, q=5, r=7, s=9`**，`R06` 是严格单调对称拱线 **`9→7→5→3→1→3→5→7...`**，`R07` 是镜像下拱 **`1→3→5→7→9→7→5→3...`**。

### 坑 2（最致命的代码逻辑坑）：`staircase` 门控被 `q`（`U+2500`）腰斩，在 `dont-worry.vt` 98% 的地方根本没生效！
- 旧代码（[retro_core.cpp:758-770](file:///V:/pi-retro-art-totalcmd/retrocore/src/retro_core.cpp#L758-L770)）统计阶梯连续段时只计 `0x23BA..0x23BD`，遇到中间的 `q` (`0x2500`) 直接 `break`，再要求 `runc >= 3 && distinct >= 2` 才启用虚线：
  - 子弹头 `R06 = [s r] q [p o p] q [r r r r r r r]`：
    - 弹尖 `[s r]`：`runc = 2 < 3` → **`staircase = false` → 被画成 100% 实心满宽块**；
    - 弹尾 `[r×7]`：`distinct = 1 < 2` → **`staircase = false` → 被画成 100% 实心粗白长条**；
    - 全行**只有顶部的 3 格 `p o p`** 触发了 `staircase = true`，而 `p` 靠左对齐紧贴左侧满宽 `q` 又被抖动拉宽，依然粘连成实心块！
  - 帽子 `srqrs`（`2 + q + 2`）和所有山坡 `srqpo`/`opqrs`（`2 + q + 2`）：两侧均 `runc = 2 < 3` → **0% 触发**！
- **真相**：真实终端中**每一个 `U+23BA-23BD`（`o/p/r/s`）都是恒定短虚线（~45% 格宽）**，包括直轨 `rrrrr`/`ppppp` 和小人肩膀；ASCII 普通横线 `-`/`=` 走 CP437 字模分支，`q` (`U+2500`) 独立画 100% 实心，**根本不需要也不应该用 `staircase` 去门控**。

### 坑 3（视觉误判发明伪随机抖动）：终端根本没有 `scanLineJitter`！
- 从上表实测可见：所有 `o/p/r/s` 的宽度严格为 **`5px`**，起始位置严格为 **`x0 = 108 + 11*k`（误差 0 px，零抖动）**。
- 之前看截图误以为“有的短横 5px、有的 11px、有的 16px、像 CRT 随机毛边”，根因仅仅是：当 `q`（`11px` 满格）右侧紧接 `p`（靠左 `5px`，且 Y 只差 `1px`）时，两格在像素上拼成了 `16px` 桥接段，而 `p` 右侧到下一格 `q` 之间留有 `6px` 间隙。
- 引入伪随机 `scanLineJitter = 50` 反而破坏了对称曲线、造成相邻像素异常粘连。

### 坑 4（子弹头变形为“胖洋葱+双细铁丝”的垂直压缩坑，此前完全未察觉！）
- **终端实测**：5 档扫描线落在字形本体区间（格高 **`23%..71%`**），而非贴死单元格 `0%` 和 `100%` 顶底边界：
  - 弹尖 `R06 s`（`y=197`）与 `R07 o`（`y=209.5`）之间有 **`12.5px`（52% 行高）** 的自然开口；
  - 弹尾双轨 `R06 r`（`y=193`）与 `R07 p`（`y=213.5`）间距 **`20.5px`（85% 行高）**；
  - 子弹最大鼓肚高 / 弹身双轨间距 = `35.5 / 20.5` = **`1.73 : 1`**（修长锋利的矛头造型）。
- **项目现状**（[retro_core.cpp:724](file:///V:/pi-retro-art-totalcmd/retrocore/src/retro_core.cpp#L724)，`ch = 16`, `T = 2`）：
  - `o` 贴死 `y = [0..1]`，`s` 贴死 `y = [14..15]`；
  - 弹尖 `R06 s`（`14..15`）与 `R07 o`（`16..17`）**几乎零间隙贴死成粗 `==`**；
  - 弹尾双轨 `R06 r`（`12..13`）与 `R07 p`（`20..21`）被挤成仅 **`7px`（44% 行高）**；
  - 子弹最大鼓肚高 / 弹身双轨间距 = `31 / 7` = **`4.4 : 1`** —— 这就是项目渲染出的子弹头显得“中间鼓成胖菱形洋葱、两边拖着两根紧贴粗白铁丝”的根本数学原因！

---

## 3. 画布尺寸与播放链路的其他 3 项问题

| 问题 | 现状与源码位置 | 影响 |
|---|---|---|
| **1. 画布 2 次幂膨胀黑边** | [fix_anim_canvas](file:///V:/pi-retro-art-totalcmd/retrocore/src/retro_core.cpp#L562-L597) 对非滚动流走 [grid_grow](file:///V:/pi-retro-art-totalcmd/retrocore/src/retro_ansi.cpp#L38-L63) 翻倍扩容 | `dont-worry.vt`（`max 23×75`）变成 **`128×32`**（右侧 37.5% 黑边）；`firework.vt` 暴涨到 **`128×512`（8192px 高）** |
| **2. 拖进度条回弹至 0 Bug** | [retro_core.cpp:1434](file:///V:/pi-retro-art-totalcmd/retrocore/src/retro_core.cpp#L1434) `c->streamPos = sep ? target : 0;` | 非滚动 `.vt` 在 `percent > 0` 时 `sep==NULL`，拖拽后进度被清零、下一 tick 从头重播 |
| **3. VT 速率累加截断** | [retro_core.cpp:1273-1276](file:///V:/pi-retro-art-totalcmd/retrocore/src/retro_core.cpp#L1273-L1276) `(size_t)bytesNow` + `chunk < 1 -> 1` | 未复用 `streamByteFrac`，低速档（`x0.5`）和短间隔下节奏失真；且 `firework.vt` 用到的 `\x1b[?5h`/`?5l` 全屏反显闪光尚未处理 |

---

## 4. 验证过的优化方案（已在 `feat/vt-render-opt` 通过原型出图对比确认）

已用原型脚本按以下参数生成 `8×16` 对比图并放大核验，子弹头形状、弹尖开口、双排虚线尾迹、小人明暗层次与 [dont-worry-by-term.jpg](file:///V:/pi-retro-art-totalcmd/examples/dont-worry-by-term.jpg) 高度一致：

1. **扫描线光栅化重写（[retro_core.cpp:697-849](file:///V:/pi-retro-art-totalcmd/retrocore/src/retro_core.cpp#L697-L849)）**：
   - 删除失效的 `staircase` 门控与伪随机 `scanLineJitter`；
   - `U+2500`（`q`）恒为 **100% 满格宽**；`U+23BA-23BD`（`o/p/r/s`）**全局恒为短虚线**（约 `45%–50%` 格宽；默认居中 `align=0` 更对称，或 `align=1` 1:1 复刻 Windows Terminal 靠左桥接）；
   - 将 5 档扫描线 Y 坐标收敛至字形本体区间（约格高 **`22% / 37% / 47% / 58% / 74%`**，取代贴死 `0%/100%` 边缘的九分位公式），`8×16` 下将默认 `scanLineThickness` 调为 **`1px`**（解决弹尖贴死 `==` 与 `4.4:1` 胖菱形失真）。
2. **恢复 VT 默认前景色与高亮对比（[retro_core.cpp:545,1412](file:///V:/pi-retro-art-totalcmd/retrocore/src/retro_core.cpp#L545)）**：
   - 将 VT 动画默认前景色设为 `7`（或调亮为柔和灰白 `#C4C4C4`），保留 `ESC[1m` 为 `15`（`#FFFFFF`），恢复小人主体与箭矢/子弹的层次分离。
3. **紧凑画布边界 + 滚动保护（[fix_anim_canvas](file:///V:/pi-retro-art-totalcmd/retrocore/src/retro_core.cpp#L562-L597)）**：
   - 非滚动 `.vt` 干跑统计**真实写入非空字符的最大行列**（`cols = max(80, maxUsedCol + 1)`，`rows = max(24, maxUsedRow + 1)`），不再使用 `grid_grow` 翻倍后的 `128×32`；
   - 对 `dont-worry.vt` 精确收口为 **`80×25`（640×400）**，既去掉全部右/下黑边，又保留顶部 `OUCH !!!!!!!` 与底部 `Don't worry...`；对无 `ESC[...r` 但纵向超出正常屏幕阈值（如 `>40` 行，典型如 `firework.vt`）的 `.vt` 启用 `80×24` 固定滚动视口。
4. **修复 VT 拖进度条与小数节流（[retro_core.cpp:1273,1434](file:///V:/pi-retro-art-totalcmd/retrocore/src/retro_core.cpp#L1434)）**：
   - 修复 `percent > 0` 时 `c->streamPos` 被误清零为 `0` 的 Bug；
   - VT 分支接入 `c->streamByteFrac` 小数累加器；同步修正旧文档 [VT100 扫描线平滑原理（pv 子弹轨迹）.md](file:///V:/pi-retro-art-totalcmd/docs/VT100%20%E6%89%AB%E6%8F%8F%E7%BA%BF%E5%B9%B3%E6%BB%91%E5%8E%9F%E7%90%86%EF%BC%88pv%20%E5%AD%90%E5%BC%B9%E8%BD%A8%E8%BF%B9%EF%BC%89.md) 中写反的 `o/p`、`r/s` 映射表与过时的抖动/阶梯论述。
5. **修复 `retrobin/retro_render.cpp` 覆盖黄金默认值问题**：
   - `retro_render.cpp` 此前无条件用 `scanScale=2, scanDash=100, scanAlign=0, scanJitter=0` 覆盖了 `retrocore` 的编译期黄金默认值；改为仅在 CLI 显式传入 `--scan-*` 参数时覆盖，保证 CLI/Yazi 与 TC 插件渲染完全一致。

---

## 5. 落地实现与验证结果（`feat/vt-render-opt`）

- **构建**：`retrocore\build.bat`、`retrobin\build.bat`、`retroview\build.bat` 全部以 exit code 0 通过。
- **全量 `.vt` 尺寸验证**：`bambi.vt`（`80×24`）、`dont-worry.vt`（`80×25`, `640×400`）、`firework.vt`（`80×24`, `640×384`，原 `128×512`）、`july.4.vt`（`80×24`）、`xmas.vt`（`80×24`）。
- **新增测试 `retrocore/test_vt_seek.cpp`**：
  - `dont-worry.vt`：`80×25`、`seek(0.5)=0.5000 -> tick(0.1s)=0.5094`、16ms 播放无缩放、正常像素 `#CCC`=4728 / 高亮 `#FFF`=2914，全部通过；
  - `firework.vt`：`80×24`、`seek(0.5)=0.5000 -> tick(0.1s)=0.5041`、全程稳定不扩容，全部通过。
- **已有测试全量通过**：`test_vt_canvas`（`dont-worry.vt` / `firework.vt` 零高度变化）、`test_tick_end`、`test_dur`、`test_rip_playback`（`BEAR.RIP`）、`test_wlx_host`（`dont-worry.vt` / `BEAR.RIP`）。
- **`regr_render.py` 回归核验**：所有非 VT 格式（`.nfo`/`.diz`/`.ans`/`test_anim.ans`/`.xb`/`.dur`）以及 `bambi.vt`/`xmas.vt` 保持逐字节一致；仅本次有意优化的 `dont-worry.vt`、`firework.vt`、`july.4.vt` 输出更新（`BEAR.RIP`/`SFTIMEUP.RIP` 为既有 RIP 基线待 rebase 项）。

---

## 6. `xmas.vt` / `xmas.large` 字符级比对与乱码根因修复（对照 `xmars-by-terminal1~3.jpg`）

针对 `examples/xmars-by-terminal1.jpg` / `2.jpg` / `3.jpg` 与项目渲染的字符级比对，在 [retro_internal.h](file:///V:/pi-retro-art-totalcmd/retrocore/src/retro_internal.h)、[retro_ansi.cpp](file:///V:/pi-retro-art-totalcmd/retrocore/src/retro_ansi.cpp) 与 [retro_core.cpp](file:///V:/pi-retro-art-totalcmd/retrocore/src/retro_core.cpp) 中定位并修复了 **5 处 VT100 协议与渲染 Bug**：

| # | 根因（源码位置） | 原症状（`xmas.vt` / `xmas.large`） | 修复方案 |
|---|---|---|---|
| **1** | **缺少 G0/G1 字符集槽位，忽略 `SO (0x0E)` / `SI (0x0F)`**（[retro_internal.h:50](file:///V:/pi-retro-art-totalcmd/retrocore/src/retro_internal.h#L50)、[retro_ansi.cpp:375,436](file:///V:/pi-retro-art-totalcmd/retrocore/src/retro_ansi.cpp#L375)） | `xmas.vt` 以 `ESC)0` 指定 `G1=DEC`、`ESC(B`/`ESC(A` 指定 `G0=ASCII`，并用 `0x0E/0x0F` 切换 **1,884 次**；旧代码用单一 `charset` 并丢弃 `0x0E/0x0F`，导致圣诞树礼盒打印成 `lqq@qqk`/`tqqnqqu`，而礼物盒 `Merry Christmas` 与 `Jingle Bells` 反向错映成 `Mo.∞Co`、`J♂┼±┌o Bo┌┌-` 乱码 | 在 `RetroTerm` 中拆分 `g0`/`g1`/`gl`；`ESC(` 设 `g0`、`ESC)` 设 `g1`，`0x0E (SO)` 置 `gl=1`、`0x0F (SI)` 置 `gl=0` |
| **2** | **CSI 私有前缀 `?` 解析在数字之后**（[retro_ansi.cpp:283-289](file:///V:/pi-retro-art-totalcmd/retrocore/src/retro_ansi.cpp#L283-L289)） | `\x1b[?5l`、`\x1b[?4h`、`\x1b[?4l` 均把数字 `5`/`4` 误当终结符，导致尾字节 `'l'`/`'h'` 泄漏到画布左上角与末尾（且 `?6h` DECOM 失效） | 按 ECMA-48 将 `?`/`>`/`=`/`<` 私有前缀解析移至数字参数循环之前，并跳过中间字节 `0x20..0x2F` |
| **3** | **滚动区外 `\n` 误触发上滚**（[retro_ansi.cpp:229-249](file:///V:/pi-retro-art-totalcmd/retrocore/src/retro_ansi.cpp#L229-L249)） | `xmas.vt` 设置 `ESC[1;10r` 后在 12–14 行刷新香槟气泡并输出 `\n`；旧代码 `cy >= bot`（`13 >= 9`）每次都把 1–10 行上滚，把整张玩偶脸滚出屏幕顶部 | 严格按 VT100 规范改为仅在 `cy == bot` 时上滚（`RI` 仅在 `cy == top` 时下滚），滚动区外仅移动光标 |
| **4** | **SGR 4 下划线跳过空格与扫描线字符**（[retro_core.cpp:730-742](file:///V:/pi-retro-art-totalcmd/retrocore/src/retro_core.cpp#L730-L742)） | 香槟杯底 `\x1b[4m rqpo           opqr \x1b[m` 与玩偶眼底 `\x1b[4msOs\x1b[m` 缺失下划线 | 将 `RETRO_ATTR_UNDERLINE` 绘制提前至空格和 `>= 0x100` 扫描线分支之前 |
| **5** | **`dec_graphics` 三个 CP437 码位映射错误**（[retro_ansi.cpp:96-99](file:///V:/pi-retro-art-totalcmd/retrocore/src/retro_ansi.cpp#L96-L99)） | `0x79`/`0x7A`/`0x7C`（`≤`/`≥`/`≠`）原误映为 `0xEC(∞)`/`0xED(φ)`/`0xE2(Γ)`，导致圣诞树下 `xmas.vt` 的铁轨 `\x0e|==|==` 显示成 `Γ==Γ==` | 修正为 `0xF3(≤)`、`0xF2(≥)`、`0xD8(╪)` |

**验证结果**：
- 4 个关键帧（圣诞树 `26%`、礼物盒+香槟 `48%`、玩偶+Jingle Bells `87%`、Merry Christmas - From MIT `99.4%`）逐格字符级对比标准 VT100 模拟器，**全部 0 字符错位/乱码**；实图（`build_out/_xmas_5s.png` / `_xmas_15s.png` / `_xmas_28s.png` / `_xmas_318s.png` / `_xmas_large_30s.png`）与 [xmars-by-terminal1.jpg](file:///V:/pi-retro-art-totalcmd/examples/xmars-by-terminal1.jpg)–[3.jpg](file:///V:/pi-retro-art-totalcmd/examples/xmars-by-terminal3.jpg) 完全对齐。
- `test_vt_seek`（`dont-worry.vt` / `firework.vt` / `xmas.vt`）、`test_vt_canvas`、`test_tick_end`、`test_dur`、`test_rip_playback`、`test_wlx_host`（`xmas.vt` / `dont-worry.vt` / `BEAR.RIP`）全部通过。
