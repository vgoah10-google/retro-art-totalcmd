# Yazi 插件测试框架、发行包管理与跨平台全格式验证报告

- **测试分支**：`feat/yazi-plugin-test-and-cli-help`
- **产品版本**：`1.6.0`（源自单点 `VERSION` 文件）
- **实测双平台**：
  - **Windows AMD64**：MSVC x64 · **Yazi 26.9.1** (`x86_64-pc-windows-msvc`) · Neovim v0.11.5 (LuaJIT 2.1) · Python 3
  - **Linux x86_64**（`lifan@192.168.11.112`）：Debian 12 (`6.1.0-33-amd64`) · `g++ 12.2.0` · **Yazi 25.9.15** · Neovim v0.11.5 · Python 3.11.2
- **测试总览**：
  - Windows AMD64：**82 / 82 全部通过（0 失败）**
  - Linux x86_64：**82 / 82 全部通过（0 失败）** + 真实用户空间（`lifan`）打包、目录缺失提示、安装、状态自检、Yazi 25.9.15 配置加载、反安装全流程验证通过。
  - 覆盖全部 **10 种受支持扩展名**（`.nfo` / `.diz` / `.ans` / `.xb` / `.xbin` / `.rip` / `.cast` / `.vt` / `.dur` / `.large`）及 `examples/` 下全部 20 个艺术文件 + `.xbin` 别名 + asciicast v2 `.cast` 样本。

---

## 1. Yazi 25.x / 26.x 兼容升级与核心修复

| 序号 | 问题现象 / 根因 | 修复方案 | 涉及文件 |
| :--- | :--- | :--- | :--- |
| 1 | Yazi 25.x / 26.x 插件入口已由 `init.lua` 变更为 `main.lua` | 新增 `main.lua`（`--- @since 25.5.28`，同时兼容 Yazi 25.9.15 与 26.9.1），保留 `init.lua` 作为 `return require(".main")` 兼容垫片 | `retrobin/retro-art.yazi/main.lua`, `init.lua` |
| 2 | 旧插件调用已移除 API（`ya.preview_widgets`、`ya.manager_emit`、`cmd:spawn():wait()`）且把函数 `ya.target_os()` 当字符串比较 | 迁移至标准 API：`ya.preview_widget(job, { ... })`、`ya.emit("peek", ...)`、`Command(cmd):arg({...}):output()`、`type(ya.target_os) == "function"`，并补全 `M:preload(job)` | `retrobin/retro-art.yazi/main.lua` |
| 3 | 旧插件把终端列数 `job.area.w` 当像素宽度传给 `--width`，压扁图像至 120px | 按原生分辨率渲染，由 `ya.image_show(cache, job.area)` 按终端图像协议高质量缩放 | `retrobin/retro-art.yazi/main.lua` |
| 4 | 动画格式（`.vt`、`test_anim.ans`）初始帧为全黑空白图 | `retro_render` 新增 `--preview` 智能预览模式，自动选取含可见像素的代表帧 | `retrobin/retro_render.cpp` |
| 5 | 旧版 `retrobin/build.sh` 仅编译 2 个源文件，缺少 `.dur` / `.rip` / `.json` / `.gzip` 支持与版本注入 | 新增 `retrocore/build.sh` 并升级 `retrobin/build.sh`，在 Linux 下以 `g++`/`clang++` 编译完整 `libretrocore.a`、`retro_probe` 与 `retro_render` | `retrocore/build.sh`, `retrobin/build.sh` |
| 6 | **测试暴露的真实缺陷**：`retrocore` 未识别标准 asciicast v2 `{"version": 2, ...}` 头与 `.cast` 扩展名，且 `parse_cast` 未解码 JSON 事件流 | 复用内置 `retro_json` 完整解析 asciicast v2 头部的 `width`/`height` 与 NDJSON `[time, "o", payload]` 事件流，补充 `.cast` 扩展名提示与 JSON 头嗅探 | `retrocore/src/retro_core.cpp` |

---

## 2. 独立发行包与自维护生命周期管理（方案 C）

项目为 Windows 与 Linux 均提供**自包含独立发行包**，解压后无需编译器或 `ya pkg` 网络依赖即可完成安装、状态/版本检测、在线渲染自检与干净反安装。

### 2.1 打包命令与产出物

| 平台 | 打包脚本 | 产出归档 | 实测大小 |
| :--- | :--- | :--- | :---: |
| Windows x64 | `package_yazi.bat` | `dist/retro-art-yazi-1.6.0-win-x64.zip` | 478,413 bytes (~467 KB) |
| Linux x86_64 | `./package_yazi.sh` | `dist/retro-art-yazi-1.6.0-linux-x86_64.tar.gz` | 303,639 bytes (~297 KB) |

### 2.2 发行包内部结构

```text
retro-art-yazi-1.6.0-<platform>/
├── VERSION                         # 发行包版本号（源自根 VERSION）
├── README.txt                      # 离线快速使用指南
├── bin/
│   ├── retro_render(.exe)          # 预编译渲染 CLI（含 --help / --version）
│   └── retro_probe(.exe)           # 预编译元数据诊断 CLI（含 --help / --version）
├── plugin/
│   └── retro-art.yazi/
│       ├── main.lua                # Yazi 25.x / 26.x 主插件
│       ├── init.lua                # 旧版兼容垫片
│       └── VERSION                 # 已安装插件版本标记
├── samples/
│   ├── sample.ans                  # 离线自检静态 ANSI 样本
│   └── sample.cast                 # 离线自检 asciicast v2 动画样本
└── (平台管理脚本)
    ├── Windows: install.bat / status.bat / uninstall.bat / yazi_manage.ps1
    └── Linux  : install.sh  / status.sh  / uninstall.sh  / yazi_manage.sh
```

### 2.3 脚本能力与退出码约定

| 命令 | 功能说明 | 退出码 |
| :--- | :--- | :---: |
| `install.bat` / `./install.sh` | 检查 Yazi 配置目录是否存在；存在则安装 CLI、复制插件并无损合并/升级 `yazi.toml`（写入无 BOM UTF-8 的 `prepend_previewers` 与 `prepend_preloaders`）。若目录不存在则**拒绝静默写入**，给出清晰提示（初始化 Yazi / 使用 `--init` / 使用 `--yazi-dir` 或 `YAZI_CONFIG_HOME`） | `0` 成功；`2` Yazi 配置目录未找到 |
| `install --init` | 若 Yazi 配置目录不存在，自动创建目录及 `yazi.toml` 并完成安装 | `0` 成功 |
| `status.bat` / `./status.sh` | 检测 Yazi CLI 版本、配置目录、已安装 `retro_render`/`retro_probe` 版本、已安装插件版本、`yazi.toml` 语法与规则，并调用已安装 `retro_render` 实时渲染内置 `sample.ans` 与 `sample.cast` 验证 PNG 头合法 | `0` 已安装且健康；`3` 未安装；`1` 部分缺失/异常 |
| `uninstall.bat` / `./uninstall.sh` | 移除 `plugins/retro-art.yazi`、仅清除 `yazi.toml` 中 `run = "retro-art"` 行（保留用户其他配置与插件规则）、移除已安装 CLI 二进制（Windows 同时清理用户 PATH 项）；重复执行幂等 | `0` 成功 |

常用自定义参数：`--yazi-dir <dir>`、`--bin-dir <dir>`、`--init`、`--no-path`（仅 Windows）、`-h`/`--help`。

---

## 3. CLI `--help` / `--version` 增强

两个构建产物 `retro_render(.exe)` 与 `retro_probe(.exe)` 均支持 `-h` / `--help` 与 `-V` / `--version`（版本号在构建时自动从根 `VERSION` 注入）：

- **`retro_render --help`**（3713 字符）：详述程序特性、支持格式、输出选项（`--out` / `--mode text` / `--skip` / `--lines` / `--probe`）、几何裁剪（`--width` / `--crop-y` / `--crop-h`）、动画回放（`--preview` / `--percent` / `--time` / `--advance` / `--baud`）、VT100/DEC 渲染参数及 6 组完整使用示例。
- **`retro_probe --help`**（1075 字符）：详述自动格式探测、元数据字段（修复 `format=%d` 并新增 `frames` / `baud`）、`--text` / `--out <file.ppm>` 参数及 3 组用例。

---

## 4. 跨平台自动化测试框架设计

测试框架位于 `retrobin/`，Windows 与 Linux 共用同一套脚本，零第三方 Python 依赖：

```bash
# 运行全部 5 套测试（82 项用例）
python3 retrobin/test_yazi_plugin.py
```

1. **Suite 1 (`C1.*`, 12 项)** — CLI `--help` / `-h` / `--version` / 无参错误码及 `--width`、`--crop-y/--crop-h`、`--mode text`、`--percent --baud`。
2. **Suite 2 (`I2.*`, 4 项)** — 本地真实 Yazi 安装校验（Yazi CLI、二进制 SHA-256、插件文件 SHA-256、`yazi.toml` 无 BOM + `tomllib` 解析 + 全 10 扩展名覆盖）。
3. **Suite 3 (`L1.*`–`L6.*`, 33 项)** — 通过 `nvim --headless --clean -l retrobin/test_yazi_lua.lua` 在真实 LuaJIT 环境加载 `main.lua` / `init.lua` 并拉起真实 `retro_render`，验证 `preload` / `peek` 缓存命中、`mtime` 缓存失效、`M:seek`、静态裁剪/百分比/帧索引三种滚动策略、不支持扩展名与缺失文件回退。
4. **Suite 4 (`M4.*`, 24 项)** — 覆盖 `examples/` 全部 20 个艺术文件 + `.xbin` 别名 + `sample.cast` 的像素级 PNG 校验（魔数、CRC-32、zlib 解压、尺寸、多色非空检测）。
5. **Suite 5 (`P5.*`, 9 项)** — 独立发行包完整生命周期测试（归档解压校验 → 缺失 Yazi 目录提示 `exit=2` → 安装前 `status` `exit=3` → `install --init` → 含旧规则与其他插件的 `yazi.toml` 无损升级 → `status` 版本与双样本实时渲染自检 → `uninstall` 无损清除 → 卸载后 `status` `exit=3` → 重复卸载幂等）。

---

## 5. 双平台实测结果汇总

### 5.1 分套件通过率对比（Windows AMD64 vs Linux x86_64）

| 测试套件 | 用例数 | Windows AMD64 (Yazi 26.9.1) | Linux x86_64 (Yazi 25.9.15) |
| :--- | :---: | :---: | :---: |
| Suite 1：CLI `--help` / `--version` 与参数 (`C1.*`) | 12 | **12 / 12 PASS** | **12 / 12 PASS** |
| Suite 2：本地 Yazi 安装与配置一致性 (`I2.*`) | 4 | **4 / 4 PASS** | **4 / 4 PASS** |
| Suite 3：LuaJIT 真实插件行为 (`L1.*`–`L6.*`) | 33 | **33 / 33 PASS** | **33 / 33 PASS** |
| Suite 4：全 10 种格式与 `examples/` 像素矩阵 (`M4.*`) | 24 | **24 / 24 PASS** | **24 / 24 PASS** |
| Suite 5：独立发行包完整生命周期 (`P5.*`) | 9 | **9 / 9 PASS** | **9 / 9 PASS** |
| **合计** | **82** | **82 / 82 PASS (0 FAIL)** | **82 / 82 PASS (0 FAIL)** |

### 5.2 Suite 5：发行包生命周期用例明细（9 / 9 PASS，双平台一致）

| 用例 ID | 测试项 | Windows (`win-x64.zip`) | Linux (`linux-x86_64.tar.gz`) | 状态 |
| :--- | :--- | :--- | :--- | :---: |
| `P5.1` | 发行归档存在且解压包含全部必需文件 | 478,413 bytes, 校验通过 | 303,639 bytes, 校验通过 | PASS |
| `P5.2` | Yazi 配置目录缺失时给出清晰提示且不写入杂文件 | `exit=2`, 含 `--init` 提示, `created_dir=False` | `exit=2`, 含 `--init` 提示, `created_dir=False` | PASS |
| `P5.3` | 安装前执行 `status` 报告未安装 | `exit=3`, `NOT INSTALLED` | `exit=3`, `NOT INSTALLED` | PASS |
| `P5.4` | 执行 `install --init` 自动建目录并完成安装 | `exit=0`, `yazi.toml` / 插件 / 二进制就绪 | `exit=0`, `yazi.toml` / 插件 / 二进制就绪 | PASS |
| `P5.5` | 覆盖升级已有 `yazi.toml`（保留 `[mgr]`/`mediainfo`，清理旧 `name=` 规则） | `exit=0`, 原配置保留, 新规则各 1 条 | `exit=0`, 原配置保留, 新规则各 1 条 | PASS |
| `P5.6` | 安装后执行 `status` 校验版本与双样本实时 PNG 渲染 | `exit=0`, `INSTALLED & HEALTHY (v1.6.0)` | `exit=0`, `INSTALLED & HEALTHY (v1.6.0)` | PASS |
| `P5.7` | 执行 `uninstall` 彻底清除插件/二进制/规则并保留用户其余配置 | `exit=0`, 清除彻底, `mediainfo` 与 `[mgr]` 保留 | `exit=0`, 清除彻底, `mediainfo` 与 `[mgr]` 保留 | PASS |
| `P5.8` | 卸载后执行 `status` 报告未安装 | `exit=3`, `NOT INSTALLED` | `exit=3`, `NOT INSTALLED` | PASS |
| `P5.9` | 重复执行 `uninstall` 保持幂等 | `exit=0` | `exit=0` | PASS |

### 5.3 Linux 真机（`lifan@192.168.11.112`）用户空间端到端记录

在 `lifan` 用户空间（初始无 `/home/lifan/.config/yazi`）按真实用户操作顺序验证：
1. `./package_yazi.sh` → `g++ 12.2.0` 零警告编译并生成 `dist/retro-art-yazi-1.6.0-linux-x86_64.tar.gz`（297 KB）。
2. 解压后直接执行 `./install.sh` → 准确检测到 `/home/lifan/.config/yazi` 不存在，输出 `[WARN]` 与 3 条解决指引并退出码 `2`。
3. 执行 `./install.sh --init` → 自动创建 `/home/lifan/.config/yazi`、安装二进制至 `~/.local/bin`、复制插件并生成 `yazi.toml`。
4. 执行 `./status.sh` → 输出 `Yazi 25.9.15`、`retro_render 1.6.0`、`retro_probe 1.6.0`、`Plugin v1.6.0`、`sample.ans`（942,586 bytes PNG）与 `sample.cast`（983,567 bytes PNG）均 `[OK]`，状态 `[STATUS] INSTALLED & HEALTHY`。
5. 执行 `~/.local/bin/yazi --clear-cache` → 退出码 `0`，确认 Yazi 25.9.15 无报错加载 `yazi.toml`。
6. 运行 `python3 retrobin/test_yazi_plugin.py` → **82 PASSED, 0 FAILED**。
7. 执行 `./uninstall.sh` → 移除插件目录、清理 `yazi.toml` 中 2 条 `retro-art` 规则、删除 `~/.local/bin/{retro_render,retro_probe}`；随后 `./status.sh` 返回 `NOT INSTALLED`（退出码 `3`）。

### 5.4 Suite 4：全支持格式与 `examples/` 全文件像素验证矩阵（24 / 24 PASS）

| 序号 | 测试文件 | 扩展名 | 识别格式 | 网格 (Cols×Rows) | 输出像素 (W×H) | 动画 | 帧数 | 采样颜色数 | 非背景占比 | Win 耗时 | Linux 耗时 | 状态 |
| :---: | :--- | :---: | :---: | :---: | :---: | :---: | :---: | :---: | :---: | :---: | :---: | :---: |
| `M4.01` | `examples/aes_and_ret_25a.ans` | `.ans` | ANSI | 80×26 | 640×416 | 否 | 0 | 12 | 58.85% | 23.6 ms | 25.7 ms | PASS |
| `M4.02` | `examples/AYL-SWE.NFO` | `.nfo` | NFO | 80×171 | 640×2736 | 否 | 0 | 2 | 24.84% | 73.6 ms | 121.2 ms | PASS |
| `M4.03` | `examples/bambi.vt` | `.vt` | VT | 80×24 | 640×384 | 是 | 0 | 2 | 0.60% | 17.9 ms | 23.6 ms | PASS |
| `M4.04` | `examples/BEAR.RIP` | `.rip` | RIP | 640×400 | 640×400 | 是 | 336 | 10 | 51.20% | 23.6 ms | 36.0 ms | PASS |
| `M4.05` | `examples/belinda.ans` | `.ans` | ANSI | 80×23 | 640×368 | 否 | 0 | 10 | 95.92% | 17.2 ms | 21.7 ms | PASS |
| `M4.06` | `examples/dont-worry.vt` | `.vt` | VT | 80×25 | 640×400 | 是 | 0 | 3 | 2.99% | 18.5 ms | 23.5 ms | PASS |
| `M4.07` | `examples/firework.vt` | `.vt` | VT | 80×24 | 640×384 | 是 | 0 | 2 | 1.08% | 19.3 ms | 25.2 ms | PASS |
| `M4.08` | `examples/july.4.vt` | `.vt` | VT | 80×24 | 640×384 | 是 | 0 | 2 | 1.25% | 21.1 ms | 22.6 ms | PASS |
| `M4.09` | `examples/Luciano-6-FreedomTrainGameCities.ans` | `.ans` | ANSI | 80×105 | 640×1680 | 否 | 0 | 15 | 98.43% | 52.1 ms | 85.6 ms | PASS |
| `M4.10` | `examples/misfit_LetsGoCrazy.xb` | `.xb` | XBIN | 160×74 | 1280×1184 | 否 | 0 | 11 | 70.70% | 66.7 ms | 104.5 ms | PASS |
| `M4.11` | `examples/SBBS2.RIP` | `.rip` | RIP | 640×400 | 640×400 | 是 | 4252 | 11 | 88.71% | 27.1 ms | 35.8 ms | PASS |
| `M4.12` | `examples/SFTIMEUP.RIP` | `.rip` | RIP | 640×400 | 640×400 | 是 | 17 | 4 | 8.28% | 16.0 ms | 23.4 ms | PASS |
| `M4.13` | `examples/test.dur` | `.dur` | DUR | 10×3 | 80×48 | 是 | 4 | 2 | 1.09% | 6.5 ms | 3.3 ms | PASS |
| `M4.14` | `examples/test1.diz` | `.diz` | ANSI | 45×22 | 360×352 | 否 | 0 | 3 | 36.18% | 13.8 ms | 12.8 ms | PASS |
| `M4.15` | `examples/test16.dur` | `.dur` | DUR | 6×2 | 48×32 | 是 | 2 | 2 | 2.54% | 7.5 ms | 2.9 ms | PASS |
| `M4.16` | `examples/test2.DIZ` | `.diz` | ANSI | 80×12 | 640×192 | 否 | 0 | 2 | 6.35% | 11.3 ms | 12.2 ms | PASS |
| `M4.17` | `examples/test3.diz` | `.diz` | ANSI | 80×25 | 640×400 | 否 | 0 | 12 | 55.77% | 17.6 ms | 23.7 ms | PASS |
| `M4.18` | `examples/test_anim.ans` | `.ans` | ANSI | 128×32 | 1024×512 | 是 | 2 | 3 | 1.73% | 26.8 ms | 45.1 ms | PASS |
| `M4.19` | `examples/xmas.large` | `.large` | ANSI | 80×24 | 640×384 | 是 | 0 | 2 | 0.37% | 21.9 ms | 30.1 ms | PASS |
| `M4.20` | `examples/xmas.vt` | `.vt` | VT | 80×24 | 640×384 | 是 | 0 | 3 | 4.01% | 18.1 ms | 27.6 ms | PASS |
| `M4.21` | `misfit_LetsGoCrazy.xbin`（扩展名别名） | `.xbin` | XBIN | 160×74 | 1280×1184 | 否 | 0 | 11 | 70.70% | 66.4 ms | 111.9 ms | PASS |
| `M4.22` | `retrobin/fixtures/sample.cast`（asciicast v2） | `.cast` | CAST | 80×24 | 640×384 | 是 | 0 | 9 | 3.96% | 16.3 ms | 22.6 ms | PASS |
| `M4.ALL` | 全部 10 种受支持扩展名覆盖率校验 | 10/10 | — | — | — | — | — | — | — | — | — | PASS |
| `M4.CAST` | asciicast v2 格式/动画/多色专项校验 | `.cast` | CAST | 80×24 | 640×384 | 是 | 0 | 9 | 3.96% | — | — | PASS |

> 注：Windows 与 Linux 端 22 份样本的输出分辨率、采样颜色数、非背景像素占比完全一致。
