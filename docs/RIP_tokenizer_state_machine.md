# RIPscrip Tokenizer 状态机移植 —— 突破与遗留问题

> 日期：本轮会话。代码基线：`feat/rip-engine`，提交 `a36e3b5`。
> 这是 RIP 语料库**单次最大改进**：`45/104 → 59/104` 文件 ≥90% 相似。

---

## 1. 结论速览

| 指标 | 改进前 (`a36e3b5~1`) | 改进后 (`a36e3b5`) |
|------|----------------------|---------------------|
| 语料库 ≥90% | 45/104 | **59/104** (+14) |
| LD-JIZZ1 | 80.8% | **86.2%** (+5.4) |
| BEAR | 94.6% | 94.6%（不变） |

**根因**：旧 `runRip` 用一条「CR/LF 是否终止」的**启发式**——只有当 CR/LF 后面紧跟
另一个 CR/LF 或 `!` 时才终止命令，否则把 CR/LF **内嵌**进参数。这条启发式是为了保留
按钮 host-command 里的 `"C\r"`，但它**错误地**把正常以裸 `\r\n!` 结尾的多边形/填充命令
的参数也内嵌了 CR/LF，破坏了 base-36 坐标解析。

---

## 2. 参考实现的真实规则（`RIPtermJS/src/ripterm.js`）

移植自 `nextByte` 的 `ST_*` 状态机，关键状态：

| 状态 | 含义 | 关键转移 |
|------|------|----------|
| `ST_START` | 正文扫描 | `!` → `ST_BANG`；CR/LF 停留；其它为 ANSI 文本 |
| `ST_BANG` | 见到 `!` | `\|` → `ST_RIPCMD`（pop 掉 `'!'`，dispatch）；否则回 `ST_START` |
| `ST_RIPCMD` | 读命令字母 | 数字停留；字母 → `ST_RIPARG` |
| `ST_RIPARG` | 读参数 | **CR/LF 永远 dispatch** → `ST_CR`；`\|` dispatch → `ST_RIPCMD`；`!` → `ST_RIPBANG`；`\` → `ST_BSLASH` |
| `ST_RIPBANG` | 参数里出现裸 `!` | `\|` → pop 掉 `'!'` 再 dispatch → `ST_RIPCMD`；否则该 `!` 是普通参数字节 |
| `ST_BSLASH` | 反斜杠转义 | **唯一**能把字面 CR/LF 内嵌进参数的机制；CR/LF 被丢弃（停留），其它字节回 `ST_RIPARG` |
| `ST_CR` | CR 后 | 吞掉配对的 LF，回 `ST_START` |

**核心区别**：参考实现在 `ST_RIPARG` 遇到 CR/LF **总是终止命令**；只有 `\`（`ST_BSLASH`）
才能把字面 CR/LF 内嵌。旧启发式无条件内嵌 CR/LF，方向完全反了。

`sendToRIP` 用**两个缓冲**：`cmdBuf`（`'!'` + 命令字母）和 `argsBuf`（其余），分别作为
`cmd0`/`args` 传给 `runRIPcmd`。我们的 `execCommand` 接收**单个拼接 token**（命令字母 +
参数），所以 dispatch 时把 `cmdBuf[1..]` 与 `argsBuf` 重新拼接。

---

## 3. 遗留问题：4 个文件回退

状态机移植让 14 个文件大幅提升，但引入 4 个回退（对比 `a36e3b5~1`）：

| 文件 | 改进前 | 改进后 | 变化 |
|------|--------|--------|------|
| SKATE | 40.5% | 16.3% | **-24.2** |
| SOCCER | 78.6% | 59.7% | **-18.9** |
| XMAS-94 | 68.7% | 56.1% | **-12.6** |
| LB-MIST | 87.5% | 84.2% | -3.3 |

### 3.1 SKATE 症状（已定位到现象，未修）

SKATE 是 `!|` 分隔，含大量 `Z` 多边形命令 + `S` 填充 + `\`+`\r\n` 续行。我的渲染
（新状态机）**图形/文字正确**，但**背景是黑的**；参考是浅蓝天空 + 白雪。
说明某个**全屏背景填充命令丢失**了。

SKATE 首行命令字母：`* Q c S F L`（`*` 是文本命令）。第 2 行：`Z Z S F c =`。
背景大概由一个大 `Z` 多边形填充或 `F` flood 填充绘制。

### 3.2 已排除与待查方向（下一步）

**已排除**（本轮已核实，不要再走这些弯路）：
- **`ST_BSLASH` 的 CR/LF 续行**：参考在 `ST_BSLASH` 遇到 CR/LF 是**停留并丢弃**
  （非 CR/LF 字节才回 `ST_RIPARG`）。我的移植**完全一致**——`\`+`\r\n` 后命令继续。
  所以 SKATE 的 `Z...\<CR><LF>Z...` 续行**不是**分歧点，别再往这里查。
- **`ST_RIPARG` 的 CR/LF 终止**：参考与我的移植都是「遇 CR/LF 即 dispatch」，一致。

**真正待查**（SKATE 根因仍未定位）：
1. **逐 token 精确对比**：写一个**正确的**参考状态机 Python 移植（上一轮的 `_tokcmp`
   脚本参考侧有 bug，只产出 6 个 token，不可信），与我的 C++ `runRip` 在 SKATE 上逐
   token diff，定位**第一个分歧 token**。这是最可靠的路径。
2. **怀疑点 —— `ST_RIPBANG` 的 `!`**：SKATE 有 37 个 `!`、16 个 `\`。参数里裸 `!`
   应进 `ST_RIPBANG`，仅当后随 `\|` 才 pop+dispatch。逐字节核对与参考是否一致。
3. **怀疑点 —— `*` 文本命令 / `execCommand` 消费**：SKATE 首行 `*` 后跟长参数。
   确认 token 正确后，`execCommand` 的 `'*'` 分支是否与参考 `RIP_TEXT` 一致。
4. **怀疑点 —— 背景 `Z` 多边形 / `F` flood**：我的渲染图形/文字对但背景黑，说明某个
   全屏填充命令丢失或颜色错。定位到分歧 token 后顺藤摸瓜。

**铁律**：不要为了 SKATE 把 CR/LF 改回「无条件内嵌」——那会让 LD-JIZZ1 等 14 个文件
重新回退。目标是让移植 **100% 忠实于参考状态机**，而不是调启发式。

---

## 4. LD-JIZZ1 剩余差距（86.2% vs 改进前基线 90.2%）

状态机移植把 LD-JIZZ1 从 80.8% 修到 86.2%，但仍低于 `88a325c~1` 的 90.2%。
说明 LD-JIZZ1 除了 CR/LF 问题外，还有另一处差异。待查：

- LD-JIZZ1 用到矢量 BOLD 字体（`Y...00000100`）。可能是 `drawRipText` 的基线偏移或
  字符间距在新 tokenizer 下的 token 边界与参考仍有细微差别。
- 建议在 LD-JIZZ1 上也做一次逐 token 对比（复用 SKATE 的对比脚本）。

---

## 5. 复现与验证方法

```bash
# 构建
cd retrocore && cmd //c "build.bat"
cd retrobin  && cmd //c "build.bat"

# 语料库打分（官方）
.venv/Scripts/python.exe cmp_rip_refs.py          # 期望 59/104

# BEAR 打分
./retrobin/build/retro_render.exe examples/BEAR.RIP --out build_out/_b.png
.venv/Scripts/python.exe build_out/_bearscore.py build_out/_b.png   # 期望 94.6%

# 单文件打分（LD-JIZZ1）
.venv/Scripts/python.exe -c "import cmp_rip_refs as C; \
print(C.score('RIPtermJS/rips/bugs/LD-JIZZ1.RIP','RIPtermJS/rips/bugs/LD-JIZZ1.png')[0])"
```

**注意**：官方打分器 `cmp_rip_refs.py` 的 `score()` 会**重新渲染**到固定临时文件
`build_out/_cmp.png` 再读回，是确定性的。直接调用与跑全语料库应一致；若不一致，
先确认 `retro_render.exe` 是从当前 HEAD 干净重建的（本轮曾因陈旧二进制得到假读数）。

---

## 6. 下一步计划（等待指令后执行）

**优先级 1 —— 修 4 个回退（目标：59 → 63/104）**
1. 写一个**正确的**参考状态机 Python 移植 + 我的 C++ 移植的 Python 镜像，在 SKATE 上
   逐 token diff，定位第一个分歧 token。
2. 依分歧点修正 C++ `runRip`（大概率在 `ST_BSLASH` 跨行续行 或 `ST_RIPBANG`）。
3. 每改一步跑全语料库，确认 4 个回退修复且 14 个提升不回退。

**优先级 2 —— LD-JIZZ1 补齐到 ≥90%**
4. 在 LD-JIZZ1 上做逐 token diff，定位 CR/LF 之外的剩余差异。

**优先级 3 —— BEAR 粗体字形（已回退，独立课题）**
5. 见 `docs/RIP_bear_bold_text_problem.md` 的隔离测试路线图。关键约束：
   - 字形必须渲染成**封闭无缝隙**的屏障（黑对黑 flood 才能固化字母）。
   - `floodFill` 的 `fillIdx==borderIdx` 守卫**必须保留**（我们的 flood 是 8-连通）。
   - **不要**按文字色填充字形多边形（会扭曲所有矢量文字，已否决）。

**优先级 4 —— 清理**
6. `floodFill` 守卫注释仍提到已回退的两趟方案，属陈旧文案，需更新。
7. 低分长尾（UKIYOE 30.2%、POSADA 39.1% 等）多为复杂矢量图，待归因。
