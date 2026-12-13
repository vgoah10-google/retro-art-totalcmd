# RetroArtView v@VERSION@ — Total Commander Lister (WLX64) 插件使用说明

- **版本 / Release Tag**：`v@VERSION@`（与插件右键 `About RetroArtView` 及 GitHub Tag 一致）
- **适用平台**：Windows 64-bit · Total Commander (≥ 6.5) / Double Commander
- **项目主页**：https://github.com/vgoah10-google/retro-art-totalcmd

---

## 1. 支持的文件格式

| 扩展名 | 类型 | 特性说明 |
| :--- | :--- | :--- |
| `.nfo` / `.diz` | 静态文本艺术 | CP437 8×16 字体，支持 SAUCE 宽度识别与换行 |
| `.ans` | 静态 / 动画 / UTF-8 | 经典 CP437 ANSI、SAUCE `FileType=2` ANSImation、UTF-8 导出 ANSI（自动识别 + 256 色 SGR） |
| `.xb` / `.xbin` | 静态二进制画布 | 自定义调色板、自定义位图字体、RLE 解压 |
| `.rip` | 矢量 + 串口回放 | 内置 RIPscrip v1.54+ 矢量引擎（640×400 EGA、Borland `.CHR` 矢量字体）；打开全速出图，支持 **115.2 kbps** 回放与按指令帧拖动定位 |
| `.vt` / `.large` | 终端动画 | VT100 动画流（G0/G1 `SO`/`SI`、DECSTBM 滚动区、扫描线、固定视口快照定位） |
| `.cast` | 终端录屏 | asciicast v2 NDJSON 录屏回放 |
| `.dur` | 帧动画 | Durdraw 全版本（v5–v8、gzip / 明文 JSON、16/256 色、Unicode 方块/象限/Legacy Computing 六分块与斜切块、逐帧可变延时） |

---

## 2. 安装步骤

### 方法 A：自动安装（推荐）
1. 在 **Total Commander** 中直接双击或按 `Enter` 打开 `RetroArtView-@VERSION@.zip`。
2. Total Commander 会自动识别压缩包内的 `pluginst.inf` 并弹出安装向导。
3. 按提示确认安装到默认目录 `plugins\wlx\RetroArtView\` 即可完成；随后选中任意 `.nfo` / `.ans` / `.xb` / `.rip` / `.vt` / `.cast` / `.dur` 文件按 **`F3`** 或 **`Ctrl+Q`** 预览。

### 方法 B：手动安装
1. 将 `RetroArtView.wlx64`（及可选的 `RetroArtView.ini.example`）复制到 Total Commander 的 `plugins\wlx\RetroArtView\` 目录。
2. 打开 Total Commander：`配置 (Configuration) → 选项 (Options) → 插件 (Plugins) → Lister 插件 (.WLX) → 配置 (Configure) → 添加 (Add)`，选择 `RetroArtView.wlx64` 并确定。
3. 升级旧版时：建议在 Lister 插件列表中先移除旧条目再重新添加，以便 Total Commander 刷新最新的 `ListGetDetectString`（包含 `EXT="DUR"` / `EXT="XBIN"` / `EXT="LARGE"`）。

---

## 3. 操作与快捷键

| 操作 / 按钮 | 功能说明 |
| :--- | :--- |
| 鼠标滚轮 / 方向键 / `PgUp` / `PgDn` / `Home` / `End` | 上下左右平移画布 |
| `Ctrl` + 鼠标滚轮 / `+` / `-` / `0` | 放大 / 缩小 / 恢复 100% (1:1) |
| `F` 或工具栏 `Fit` 按钮 | 切换适应窗口 / 1:1 原始像素 |
| `Space` 或工具栏 `▶` / `⏸` | 播放 / 暂停动画（播完停在终帧；再次点击 `▶` 从头重放） |
| 工具栏速度按钮（`x1` / `115.2k`） | 切换倍速 `x0.5 → x1 → x2 → x4`（VT/ANS/CAST/DUR）或串口速率 `9.6k .. 460.8k`（RIP） |
| 进度条拖动 | 精确跳转到任意时间/命令帧 |
| 右键菜单 → `设置 (S)...` | 打开设置对话框（居中、默认适应窗口、初始倍速、DEC 双倍宽高） |
| 右键菜单 → `About RetroArtView (A)` | 查看当前插件版本（`v@VERSION@`） |
| `Esc` | 关闭预览窗口（即使焦点位于进度条也直接生效） |

---

## 4. 配置文件说明 (`RetroArtView.ini`)

插件首次运行后会在 `RetroArtView.wlx64` 同级目录自动生成 `RetroArtView.ini`（可参考随包附带的 `RetroArtView.ini.example`）：

```ini
[Settings]
Center=1            ; 画面小于窗口时居中显示（1=开，0=关）
Background=         ; 留空使用默认白色窗口背景；也可填 RRGGBB（如 000000）
Text=               ; 留空使用默认黑色文字
FitToWindow=0       ; 默认按 1:1 显示（1=启动即适应窗口）
Speed=1             ; 默认播放倍速（0.5 / 1 / 2 / 4）
DecDouble=0         ; VT100 DEC 双倍宽高行渲染（0=关，1=开）
```

---

## 5. 卸载方法
在 Total Commander 的 `选项 → 插件 → Lister 插件 (.WLX) → 配置` 中选中 `RetroArtView.wlx64` 点击 `删除 (Remove)`，然后删除 `plugins\wlx\RetroArtView\` 目录即可。
