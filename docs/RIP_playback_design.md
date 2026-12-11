# RIPscrip 流式按波特率回放与逐帧拖拽设计文档

> **状态**：已完成实现，单元测试、WLX 宿主测试及全量 RIP 回归测试均已通过。
> **关联文件**：[retro_core.h](file:///V:/pi-retro-art-totalcmd/retrocore/include/retro_core.h)、[retro_internal.h](file:///V:/pi-retro-art-totalcmd/retrocore/src/retro_internal.h)、[retro_core.cpp](file:///V:/pi-retro-art-totalcmd/retrocore/src/retro_core.cpp)、[retro_rip.cpp](file:///V:/pi-retro-art-totalcmd/retrocore/src/retro_rip.cpp)、[retroview.c](file:///V:/pi-retro-art-totalcmd/retroview/retroview.c)、[ripterm.js](file:///V:/pi-retro-art-totalcmd/RIPtermJS/src/ripterm.js)。

---

## 1. 功能需求与交互行为

1. **默认全速加载**：打开 `.rip` 文件时立即全速完成全部指令渲染，直接呈现完整的 640×400 画面（保持静态查看体验零延迟，同时 `retro_render` 批量渲染与 `cmp_rip_refs.py` 基准零影响）。
2. **显示与 VT 一致的播放控制栏**：`retroview` 顶部工具栏右侧显示与 `.vt` 文件相同的三件套控件：
   - 播放 / 暂停按钮（`▶` / `⏸`，`IDC_START`）
   - 速度控制按钮（`IDC_SPEED`，默认显示 **`115.2k`**）
   - 进度条（`TRACKBAR_CLASSW`，`IDC_SEEK`，范围 `0..1000`，初始停在末端 `1000` 即 100%）
3. **点击播放从头按 115.2 kbps 重放**：
   - 当进度处于末尾（`percent >= 1.0`，包括刚打开全速加载完成时，以及上次播放结束停在最后一帧时），点击 `▶` 或按 `Space` 会自动重置画布到字节偏移 `0`（从头重新加载 RIP），并以当前设定的波特率（默认 **115,200 bps = 115.2 kbps**）通过 `WM_TIMER`（16 ms）逐字节推进绘制；
   - 若播放途中手动暂停（`0 < percent < 1.0`），再次点击 `▶` / `Space` 从当前位置继续播放；
   - 播放到达流末尾时 `retro_tick` 返回 `2`，自动停止计时器并把按钮切回 `▶`。
4. **改变播放速度即改变 kbps**：
   - `IDC_SPEED` 在典型调制解调器/串口速率档位间循环：`9.6k → 14.4k → 19.2k → 28.8k → 38.4k → 57.6k → 115.2k → 230.4k → 460.8k`（单位 bps：`9600 .. 460800`）；
   - 切换档位直接调用 `retro_set_baud_rate(core, bps)`，实时改变 `retro_tick()` 的字节消费速率，并更新按钮显示文字（如 `115.2k`、`28.8k`、`460.8k`）。
5. **拖动进度条停在具体帧**：
   - 拖动 `seekbar`（`TB_THUMBTRACK` / `TB_THUMBPOSITION` / 键盘微调）映射到对应进度/命令边界：
     - 若正在播放中拖动滑块（`TB_THUMBTRACK`），自动暂停播放，停在所拖到的具体帧；
     - 支持 `retro_seek_percent(ctx, p)`（按字节流百分比定位到精确命令边界）以及 `retro_seek_frame(ctx, frame)`（按 0-based RIP 命令序号精准停帧）。

---

## 2. 对照 `RIPtermJS` 的串口节流模型

参照 `RIPtermJS/src/ripterm.js`（第 636–784 行 `calculateStreamBufferSize` / `createThrottleTransform` 与第 848–1045 行 `nextByte` / `runRIPcmd`）：

- **波特率换算**：采用标准 8N1 串口帧格式（10 bit/byte）：
  $$\text{bytesPerSec} = \frac{\text{baudRate (bps)}}{10.0}$$
  在默认 **115.2 kbps**（`115200` bps）下，`bytesPerSec = 11520 B/s`；每帧 16 ms 约推进 `184.32` 字节。
- **字节流与命令边界**：`RIPtermJS` 逐字节送入 `nextByte()` 状态机，仅当一条指令收到分隔符（`|`、CR、LF、`!|`）时才立即执行绘制。
- **帧（Frame）的定义**：每条被 `runRip` 状态机完整分派的 RIPscrip 指令记为 1 帧（`retro_get_frame_count()` 返回总指令数 `N`）。拖动进度条或调用 `retro_seek_frame(ctx, f)` 时，执行完第 `0..f` 条指令后的画布状态即为一个确定、无半截脏指令的离散帧。

---

## 3. 核心架构与 C ABI 设计

### 3.1 公共 C ABI 新增（`retrocore/include/retro_core.h`）

```c
/* Query or override the virtual serial baud rate (bits per second) used by
   baud-driven animations (default: 14400 for ANSImation/VT, 115200 for RIP).
   Bytes per second = baud / 10.0 (8N1 framing).  Clamped to >= 300 bps. */
void retro_set_baud_rate(RetroContext* ctx, int bps);
int  retro_get_baud_rate(const RetroContext* ctx);

/* Query the detected/active document format (RETRO_FMT_*). */
RetroFormat retro_get_format(const RetroContext* ctx);
```

### 3.2 `RipPlayer` 增量状态与快照定位（`retro_internal.h` / `retro_rip.cpp`）

```
加载阶段 parse_rip(data, len):
  1. 用现有 runRip 状态机一次性切分全部命令 -> cmds[0..N-1] = { endOffset, tok }
  2. 全速执行 cmds[0..N-1] -> 立即生成完整 640x400 BGRA 像素缓冲
  3. 设置 animated = true, baudRate = 115200, streamPos = len, cmdPos = N, pixelsReady = true
  4. 按固定命令步长 (如每 256 条) 保存轻量 RipEngine 快照供快速回拖

播放推进 retro_tick(ctx, dt):
  1. 累积字节预算: streamByteFrac += (baudRate / 10.0) * dt; chunk = (size_t)streamByteFrac;
  2. streamPos = min(stream.size(), streamPos + chunk)
  3. 仅增量执行满足 cmds[k].endOffset <= streamPos 的新完成命令 (O(Δcmds))
  4. 若有新命令执行，将 640x350 索引缓冲拉伸为 640x400 BGRA 并置 dirty=true
  5. 当 streamPos >= stream.size() 时确保全部命令执行完毕并返回 2

定位停帧 retro_seek_percent(ctx, p) / retro_seek_frame(ctx, frame):
  - 前向定位 (targetCmd >= cmdPos): 直接从当前 RipEngine 增量执行到 targetCmd
  - 后向定位 (targetCmd < cmdPos): 恢复最近 <= targetCmd 的快照后重放尾部命令
  - 仅在 targetCmd == 0 时呈现复位空画布，供“按播放从头加载”使用
```

### 3.3 对已有前端与工具链的兼容性

| 模块 | 行为 | 说明 |
|---|---|---|
| `retroview`（TC WLX64） | 打开 `.rip` 立即全屏显示完稿，进度条在 `1000`，速度钮 `115.2k`，按钮 `▶` | 仅当 `retro_get_percent(core) < 1.0` 时 `ListLoadW` 自动开始播放（不影响 VT/ANS/CAST/DUR） |
| `retrobin/retro_render` | 无 `--time` 参数直接输出完稿 PNG；`--probe` 输出 `animated=1` 与 `frames=N` | `cmp_rip_refs.py` 104 个参考图完全不受影响 |
| 已有静态/VT/DUR 测试 | `test_dur`、`test_tick_end`、`test_vt_canvas` 行为不变 | VT 默认 `baudRate=14400`，`speed` 仍为 `0.5..4` 倍率 |

---

## 4. 测试用例规划（先建测试，再实现）

### 4.1 Core 单元测试（`retrocore/test_rip_playback.cpp`）

1. **默认全速加载与初始状态**：加载 `examples/BEAR.RIP`，校验：
   - `retro_get_format(c) == RETRO_FMT_RIP`
   - `retro_is_animated(c) == 1`
   - `retro_get_baud_rate(c) == 115200`
   - `retro_get_percent(c) == 1.0`
   - `retro_get_frame_count(c) > 10`（`BEAR.RIP` 为 `336` 帧）
   - 初始像素与 `retro_rip_render` 全速完稿逐字节一致。
2. **按 115.2 kbps 从头重放**：
   - 调用 `retro_seek_percent(c, 0.0)` 后 `retro_get_percent(c) == 0.0`，画面回到初始空画布（与完稿不同）；
   - 连续调用 `retro_tick(c, 0.02)`，校验 `percent` 按 `11520 B/s` 比例递增，且 `0 < percent < 1.0` 时产生中间过渡帧（非全黑也非终帧）；
   - 持续推进直到返回 `2`，校验此时 `percent == 1.0` 且像素与初始全速完稿**逐字节完全一致**。
3. **修改 kbps 改变播放速度**：
   - 分别用 `14400` bps 与 `115200` bps 从 0 推进固定时间（`0.08s`，避免小文件在 115.2k 下提前触达 100%），校验 `115200` bps 推进的 `percent` 约为 `14400` bps 的 `8` 倍（受完整 RIP 指令边界对齐微幅量化）；
   - 校验非法低值（如 `0` / `-1`）被安全钳制到 `>= 300` bps，不会除零或卡死。
4. **拖动进度与精确停帧（前后向 Seek 一致性）**：
   - 调用 `retro_seek_frame(c, k)`（例如 `k = 0, 50, 200, N-1`），校验同一帧无论是**从 0 正向推进**还是**从末尾反向拖回**，像素均**逐字节一致**；
   - 校验不同帧 `k1 < k2` 画面确有变化，`retro_seek_frame(c, N-1)` 与终帧像素完全一致。

### 4.2 WLX 插件宿主测试（`retroview/test_wlx_host.cpp` 扩展）

对 `examples/BEAR.RIP` 运行 `test_wlx_host.exe`：
1. `ListLoadW` 后检测到播放按钮（`IDC_START`）、速度按钮（`IDC_SPEED`，文字为 `115.2k`）和进度条（`IDC_SEEK`，初始位置为 `1000`），且初始处于暂停态（按钮显示 `▶`）；
2. 点击 `IDC_SPEED` 后文字切换为下一档 kbps（`230.4k`）；
3. 拖动 `IDC_SEEK` 到中间位置（如 `500`）停留在中间帧且保持暂停；
4. 点击 `IDC_START` 从 0（或当前位置）开始播放，若拖动至末尾/从头播放，流结束后自动停止并恢复 `▶`。

### 4.3 回归验证

- 全量跑 `cmp_rip_refs.py`：保持 **101/104 ≥90%** 无任何回退；
- `retrocore/test_dur`、`test_tick_end`、`test_vt_canvas` 全部通过；
- `retrocore/build.bat`、`retrobin/build.bat`、`retroview/build.bat` 全部零错误编译通过。

---

## 5. 实测验证结果

| 验证项 | 目标/样本 | 实测结果 |
|---|---|---|
| 构建 | `retrocore/build.bat`、`retrobin/build.bat`、`retroview/build.bat` | 均编译通过，生成 `retrocore.lib`、`retro_probe.exe`、`retro_render.exe`、`RetroArtView.wlx64` |
| `test_rip_playback.exe` | `examples/BEAR.RIP` | 336 帧，默认 115200 bps，pct=1.000；18 ticks (0.36s) 重放完稿精确匹配；115.2k/14.4k 速率比 `8.01x`；正/反向帧寻址 `84/336` 一致 |
| `test_rip_playback.exe` | `RIPtermJS/rips/set1/SKATE.RIP` | 263 帧，16 ticks (0.32s) 重放一致；速率比 `8.01x`；帧 `65/263` 正反向一致 |
| `test_rip_playback.exe` | `examples/SBBS2.RIP` | 4252 帧，181 ticks (3.62s) 重放一致；速率比 `8.01x`；帧 `1063/4252` 正反向一致 |
| `test_wlx_host.exe` | `examples/BEAR.RIP` | 6 按钮 + 1 进度条；点击速度钮切换至 `230.4k`；拖动 seek 后点击播放可播放并在末尾自动恢复 `▶`（`seekPos=1000`）；末尾再点播放可从头重放 |
| `test_wlx_host.exe` | `examples/dont-worry.vt` | 原有 VT 播放（`x2` 倍速、拖动 seek、自动停止、末尾重放）行为保持正常 |
| 已有核心测试 | `test_dur` / `test_tick_end` / `test_vt_canvas` | 全部通过 |
| CLI & 批量 RIP 回归 | `retro_render --probe`、`examples/BEAR.RIP`、`cmp_rip_refs.py` | `BEAR` 95.2%（`_bearscore.py`）、`BEAR.RIP` 98.7%、`101/104 files >= 90% similar` |
