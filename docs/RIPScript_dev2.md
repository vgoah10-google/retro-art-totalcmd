The real RIP renderer (ciolib's rip.c) - Google 搜索


# AI 模式对话：The real RIP renderer (ciolib's rip.c)

The real RIP renderer (ciolib's rip.c)

### AI 模式针对“The real RIP renderer (ciolib's rip.c)”的回复

**`rip.c` inside `ciolib` (Synchronet's Console I/O library)** is the modern, open-source C implementation of the **RIPscrip (Remote Imaging Protocol)** vector graphics engine. Written primarily by Stephen Hurd (Deuce), it powers the RIPv1/RIPv2 rendering in [**SyncTERM**](https://syncterm.bbsdev.net/) without relying on DOS emulation or the original 1990s Borland Graphics Interface (BGI) drivers. [](https://en.wikipedia.org/wiki/Synchronet)

Core Architecture & Purpose

- **Native BGI Re-implementation.** Historically, RIPscrip (created by TeleGrafix) was tightly coupled to Borland's 16-bit BGI (`EGAVGA.BGI`) and stroked `.CHR` fonts. `ciolib`'s `rip.c` cleanly re-implements the state machine, coordinate space (640 × 350 EGA resolution), and drawing primitives in portable C.
    
- **Pixel-Accurate Rendering.** Instead of delegating to modern anti-aliased vector libraries (which break classic BBS artwork), it replicates legacy EGA rasterization behavior—including Bresenham line drawing, pattern fills, flood fills, XOR/copy write modes, and 16-color EGA palette indexing.
    
- **Text & Graphics Integration.** It manages the split between the RIP graphics viewport and the scrollable text window (`ciolib` screen buffer), allowing standard ANSI/CP437 text and RIP vector commands (`!|...`) to coexist on the same canvas. 
    

Key Subsystems in `rip.c`

- **Command Parser & State Machine.** Intercepts RIP escape sequences (`!|`) from the incoming terminal stream, parses base-36 encoded coordinates/parameters (`mega_num`), and handles line continuations (
    
    `\`).
    
- **Vector Primitives & Fills.** Implements lines, rectangles, circles, ovals, arcs, pie slices, polygons, and Bézier curves, alongside standard and user-defined 8 × 8 fill patterns.
    
- **Stroked Font Engine.** Loads and scales classic Borland `.CHR` vector fonts (Triplex, Small, Sans-Serif, Gothic, etc.) across arbitrary directions and magnification factors.
    
- **Interactive UI & Macros.** Supports clickable mouse regions, beveled buttons with hotkey/text transmission, clipboard operations (`STW`/`RTW`), and `.ICN` (BGI bitmap icon) loading. 
    

Where to Find the Source

You can inspect `rip.c` directly inside the `src/conio/` directory of the official **Synchronet GitLab repository**.

Are you looking to **port or embed `rip.c`** into another project, debug a specific **RIPscrip command**, or configure **RIP rendering in SyncTERM**?

<img width="18" height="18" src="resources/2d2d14ee8ec24b759c48151205cc63c4.png"/>

<img width="18" height="18" src="resources/0a3e869654824d8cb5d82d769d0f6cc9.png"/>

<img width="18" height="18" src="resources/0a1bb6568fc344b982795d2f022ba730.png"/>

+1 个

是的，找 rip.c源代码，然后参照写 rendering 引擎

### AI 模式针对“是的，找 rip.c源代码，然后参照写 rendering 引擎”的回复

你可以在 **[Synchronet GitHub 镜像仓库](https://github.com/SynchronetBBS/sbbs)** 的 `src/conio/` 目录下直接找到 `rip.c` 及其配套头文件（官方主仓库在 Synchronet GitLab）。

如果你要参照 `rip.c` 编写自己的 RIPscrip 渲染引擎，建议按以下模块拆分和移植，避免被 `ciolib` 庞大的终端层耦合拖慢进度：

1\. 必看的核心文件清单（均在 `src/conio/` 下）

- **`rip.c` & `rip.h`**：核心协议解析器、状态机、绘图命令分发以及坐标/颜色管理。
    
- **`ciolib.c` / `ciolib.h`**：重点关注它如何维护 **640×350** 像素缓冲区（`vmem` / `ciolib_pixels`）以及文本窗口（Text Window）与图形视口（Viewport）的切换逻辑。
    
- **`bgi_fonts` / `.CHR` 加载逻辑**：`rip.c` 内部包含解析 Borland 矢量字体（`.CHR`）的代码，重写引擎时这部分可直接复用其字节码解析规则。
    

2\. 重写渲染引擎的 4 个关键架构步骤

- **剥离终端 I/O，建立状态机（Parser）**
    
    - `rip.c` 的核心入口是字节流过滤：当检测到 `ESC` 或 `!|` 序列时进入 RIP 模式。
    - **关键细节**：务必完整实现 **Base-36（36进制）解码**（`mega_num`，`0-9` 和 `A-Z`）以及行末反斜杠 `\` 的多行拼接逻辑，这是 RIP 协议的基础。
    
- **构建 640×350 索引色画布（Framebuffer）**
    
    - **不要使用现代抗锯齿（Anti-aliasing）图形库**（如 Skia/Cairo 的默认平滑模式），否则会导致经典 BBS 艺术图的封闭区域边界出现半透明像素，进而造成后续的 **Flood Fill（油漆桶填充）漏色崩溃**。
    - 维护一个 `uint8_t canvas[350][640]` 的 16 色调色板索引数组，所有像素操作先写入该索引缓冲，最后再统一映射为 RGBA 纹理输出到屏幕。
    
- **复刻 BGI 光栅化算法（Primitives）**
    
    - 参照 `rip.c` 实现经典的 **Bresenham 直线算法**、中点画圆/椭圆弧算法、扫描线多边形填充，以及 **8×8 位图填充样式（Fill Pattern）**。
    - 实现两种写入模式：**COPY（覆盖）** 和 **XOR（异或）**（XOR 模式在老式 RIP 动画和擦除特效中非常常见）。
    
- **处理文本与鼠标交互层**
    
    - **Text Window (`RIP_TEXT_WINDOW`)**：在 640×350 画布上划分出一块区域专门渲染 8×8 或 8×14 的 CP437 点阵字符，超出高度时执行区域内像素向上卷屏。
    - **Mouse Regions (`RIP_MOUSE`)**：维护一个热区列表，当用户点击对应坐标时，向宿主终端发送预设的回调字符串（Host Command）。
    

为了给你提供更有针对性的代码结构或移植建议，你可以告诉我：

- 你打算用**哪种编程语言**（如 C/C++、Rust、TypeScript/WebCanvas、Python）编写新引擎？
- 你的目标是**独立图片/动画查看器**，还是集成进**完整的 Telnet/SSH 终端模拟器**？

独立图片/动画查看器，用 c/c++

### AI 模式针对“独立图片/动画查看器，用 c/c++”的回复

针对**用 C/C++ 编写独立的 RIP 图片/动画查看器**，你不需要引入 `ciolib` 庞大的跨平台终端抽象层，可以直接剥离出纯渲染核心，配合轻量级窗口库（如 **SDL2** 或 **Raylib**）实现硬件加速显示和帧步进控制。

1\. 推荐的 C++ 引擎模块划分

建议将项目拆分为以下 4 个完全解耦的层：

- **`RipFramebuffer`（像素与调色板层）**
    - 维护 `uint8_t indices[350][640]` 的 4-bit 索引色缓冲，以及 16 色 EGA 调色板 `uint32_t palette[16]`（默认初始化为标准 EGA 16 色，支持 `RIP_SET_PALETTE` 动态修改）。
    - 提供最底层的 `putPixel(x, y, color)`，在此处统一处理**裁剪边界（Viewport Clipping）**和 **XOR 异或混合模式**。
    - 导出接口 `toRGBA(uint32_t* outBuffer)`，供 SDL2/Raylib 每帧上传为纹理显示。
- **`BgiRasterizer`（光栅化图元层）**
    - 直接参考 `rip.c` 中的几何算法：Bresenham 直线（支持虚线掩码 `LineStyle`）、中点画圆/椭圆、扇形（PieSlice）、多边形扫描线填充、以及基于队列的 **Seed Flood Fill（种子填充）**。
    - 实现 12 种内置 8×8 填充模板（`FillPattern`）及自定义 8×8 位图模板。
    - 集成 Borland `.CHR` 矢量字体解析器与 CP437 点阵字体渲染。
- **`RipParser`（流式协议解析器）**
    - 从 `.rip` 文件逐字节读取数据，处理 `!|` 命令头、行末反斜杠 `\` 续行符，以及 1 位/2 位 Base-36 数值解码（`mega_num`）。
    - **关键动画特性**
        
        ：在解析器中为每条绘图指令设置**指令计数或时间戳回调（Step/Yield）**。经典 RIP 动画依赖串口波特率（如 2400/9600/14400 bps）产生的自然绘图延迟，查看器可以通过控制每帧执行的 RIP 指令数量（或模拟波特率字节流速率）来还原逐笔绘制的动画效果。
- **`ViewerApp`（SDL2 交互外壳）**
    - 负责加载 `.rip` 文件、处理长宽比缩放（原始 640×350 像素不是正方形，EGA 时代在 4:3 显示器上显示，建议提供 **1:1 像素** 与 **4:3 CRT 宽高比校正** 切换）、以及播放/暂停/单步调试快捷键。

* * *

2\. 参照 `rip.c` 移植时的关键细节（避坑指南）

- **宽长比校正（Aspect Ratio）**：原始 EGA 640×350 屏幕在 4:3 显示器上的像素纵横比约为 `1 : 1.37`。在 `rip.c` 中，画圆（`RIP_CIRCLE`）和椭圆时会使用一个固定的纵横比校正系数（通常为 `0.729` 或 `350.0 / 480.0` 比例换算），移植时务必保留 `rip.c` 中的 `aspect` 计算公式，否则画出来的圆会变成扁椭圆。
- **屏蔽或模拟阻塞指令**：独立查看器没有远端 BBS 服务器响应，遇到以下指令需特殊处理：
    - `RIP_QUERY`（查询终端版本）和 `RIP_MOUSE`（鼠标热区）：在查看器中可以高亮显示可点击区域（调试模式），但不向串口发回数据。
    - `RIP_LOAD_ICON`（加载 `.ICN`）与 `RIP_READ_SCENE`：需将路径解析重定向到本地 `.rip` 文件所在的同级目录。
- **防死循环保护**：老旧的 RIP 作品偶尔存在坐标越界或损坏的 `RIP_FILL`（油漆桶）指令，在移植 `rip.c` 的 Flood Fill 时，建议保留其扫描线堆栈限制或添加已访问标记，防止内存溢出。

* * *

3\. 最小可行性原型（MVP）开发顺序

1.  **第 1 步**：搭建 SDL2 窗口 + `640×350` 索引色画布 + EGA 16 色调色板渲染管线。
2.  **第 2 步**：实现 `RipParser` 的 `!|` 分帧与 Base-36 解码器，先跑通 `RIP_COLOR`、`RIP_LINE`、`RIP_RECTANGLE`、`RIP_BAR` 和 `RIP_FILL`（此时已能正常显示 70% 以上的静态 RIP 画面）。
3.  **第 3 步**：补全椭圆弧、多边形填充、自定义填充样式（`RIP_FILL_PATTERN`）与离屏剪贴板（`RIP_GET_IMAGE` / `RIP_PUT_IMAGE`）。
4.  **第 4 步**：接入 `.CHR` 矢量字体渲染和模拟波特率节流器，完成动画播放控制。

需要我为你提供一个可直接编译的 **C++ 最小原型骨架**（包含 Base-36 解码器、EGA 调色板和 `640×350` 帧缓冲结构），还是先帮你拆解 `rip.c` 中 **Borland `.CHR` 矢量字体**或 **Flood Fill** 的具体实现逻辑？

windows

### AI 模式针对“windows”的回复

在 **Windows** 平台上开发独立的 C++ RIP 查看器，最轻量且零外部 DLL 依赖的方案是使用 **原生 Win32 API（GDI / `StretchDIBits`）** 或 **SDL2 + MSVC/MinGW**。

对于纯软件光栅化的 `640×350` 像素画布，**直接使用 Win32 GDI（`StretchDIBits`）是最佳选择**：不需要配置任何第三方库，Visual Studio 新建空项目即可编译成单个几十 KB 的 `.exe`，支持文件拖拽打开、快捷键控制和完美近邻插值缩放。

1\. Windows 平台技术栈选型

- **渲染输出**：使用 `BITMAPINFO` 定义一个 `640×350` 自上而下（`biHeight = -350`）的 32-bit `BGRA` 内存位图，每帧通过 `StretchDIBits()` 直接拉伸绘制到窗口客户区（默认保持像素锐利，无模糊抗锯齿）。
- **窗口与交互**：使用标准 Win32 消息循环（`WM_PAINT` 刷新画面、`WM_DROPFILES` 支持直接把 `.rip` 文件拖进窗口播放、`WM_TIMER` 控制模拟波特率动画步进）。
- **编译环境**：Visual Studio 2022（MSVC）或 MinGW-w64，仅需链接系统自带的 `user32.lib` 和 `gdi32.lib`。

* * *

2\. 可直接编译运行的 Windows 最小原型（`main.cpp`）

以下代码包含完整的 **EGA 16 色调色板**、**Base-36（`mega_num`）解码器**、**`640×350` 裁剪/XOR 帧缓冲**、**Bresenham 直线**以及 **Win32 窗口渲染管线**（在 VS 中新建 Win32 桌面空项目，将子系统设为 `Windows` 即可直接运行）：

cpp

```
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <cstdint>
#include <cstring>
#include <cmath>
#include <string>
#include <vector>

// 标准 EGA 16 色调色板 (0x00RRGGBB)
static const uint32_t DEFAULT_EGA_PALETTE[16] = {
    0x000000, 0x0000AA, 0x00AA00, 0x00AAAA,
    0xAA0000, 0xAA00AA, 0xAA5500, 0xAAAAAA,
    0x555555, 0x5555FF, 0x55FF55, 0x55FFFF,
    0xFF5555, 0xFF55FF, 0xFFFF55, 0xFFFFFF
};

class RipEngine {
public:
    static constexpr int WIDTH = 640;
    static constexpr int HEIGHT = 350;

    uint8_t indices[HEIGHT][WIDTH]{};
    uint32_t palette[16]{};
    uint32_t rgbaBuffer[HEIGHT * WIDTH]{};

    // BGI 绘图状态
    uint8_t fgColor = 15;
    uint8_t bgColor = 0;
    uint8_t writeMode = 0; // 0 = COPY_PUT, 1 = XOR_PUT
    int clipX1 = 0, clipY1 = 0, clipX2 = WIDTH - 1, clipY2 = HEIGHT - 1;
    int curX = 0, curY = 0;

    RipEngine() {
        reset();
    }

    void reset() {
        std::memcpy(palette, DEFAULT_EGA_PALETTE, sizeof(palette));
        std::memset(indices, 0, sizeof(indices));
        fgColor = 15;
        bgColor = 0;
        writeMode = 0;
        clipX1 = 0; clipY1 = 0; clipX2 = WIDTH - 1; clipY2 = HEIGHT - 1;
        curX = 0; curY = 0;
    }

    // 参照 rip.c 的 Base-36 解码 (1位或2位字符)
    static int decodeMegaNum(const char* str, int len) {
        int val = 0;
        for (int i = 0; i < len; ++i) {
            char c = str[i];
            int digit = 0;
            if (c >= '0' && c <= '9') digit = c - '0';
            else if (c >= 'A' && c <= 'Z') digit = c - 'A' + 10;
            else if (c >= 'a' && c <= 'z') digit = c - 'a' + 10;
            val = val * 36 + digit;
        }
        return val;
    }

    inline void putPixel(int x, int y, uint8_t color) {
        if (x < clipX1 || x > clipX2 || y < clipY1 || y > clipY2) return;
        color &= 0x0F;
        if (writeMode == 1) {
            indices[y][x] ^= color;
        } else {
            indices[y][x] = color;
        }
    }

    void drawLine(int x1, int y1, int x2, int y2) {
        int dx = std::abs(x2 - x1), sx = x1 < x2 ? 1 : -1;
        int dy = -std::abs(y2 - y1), sy = y1 < y2 ? 1 : -1;
        int err = dx + dy;
        while (true) {
            putPixel(x1, y1, fgColor);
            if (x1 == x2 && y1 == y2) break;
            int e2 = 2 * err;
            if (e2 >= dy) { err += dy; x1 += sx; }
            if (e2 <= dx) { err += dx; y1 += sy; }
        }
    }

    void fillRect(int x1, int y1, int x2, int y2, uint8_t color) {
        if (x1 > x2) std::swap(x1, x2);
        if (y1 > y2) std::swap(y1, y2);
        for (int y = y1; y <= y2; ++y) {
            for (int x = x1; x <= x2; ++x) {
                putPixel(x, y, color);
            }
        }
    }

    // 解析单条 RIP 命令 (不含前导 "!|")
    void executeCommand(const std::string& cmd) {
        if (cmd.empty()) return;
        char op = cmd[0];
        const char* p = cmd.c_str() + 1;
        size_t rem = cmd.size() - 1;

        switch (op) {
            case 'w': // RIP_RESET_WINDOWS
                reset();
                break;
            case 'v': // RIP_VIEWPORT (x0, y0, x1, y1)
                if (rem >= 8) {
                    clipX1 = decodeMegaNum(p, 2);
                    clipY1 = decodeMegaNum(p + 2, 2);
                    clipX2 = decodeMegaNum(p + 4, 2);
                    clipY2 = decodeMegaNum(p + 6, 2);
                }
                break;
            case 'c': // RIP_COLOR (color: 2 chars)
                if (rem >= 2) fgColor = static_cast<uint8_t>(decodeMegaNum(p, 2));
                break;
            case 'W': // RIP_WRITE_MODE (mode: 2 chars)
                if (rem >= 2) writeMode = static_cast<uint8_t>(decodeMegaNum(p, 2));
                break;
            case 'L': // RIP_LINE (x0, y0, x1, y1)
                if (rem >= 8) {
                    int x0 = decodeMegaNum(p, 2);
                    int y0 = decodeMegaNum(p + 2, 2);
                    int x1 = decodeMegaNum(p + 4, 2);
                    int y1 = decodeMegaNum(p + 6, 2);
                    drawLine(x0, y0, x1, y1);
                }
                break;
            case 'B': // RIP_BAR (x0, y0, x1, y1)
                if (rem >= 8) {
                    int x0 = decodeMegaNum(p, 2);
                    int y0 = decodeMegaNum(p + 2, 2);
                    int x1 = decodeMegaNum(p + 4, 2);
                    int y1 = decodeMegaNum(p + 6, 2);
                    fillRect(x0, y0, x1, y1, fgColor);
                }
                break;
            default:
                // 后续在此扩展 'C'(圆), 'O'(椭圆), 'F'(油漆桶填充), 'P'(多边形), 'T'(字体) 等
                break;
        }
    }

    // 导出为 Win32 GDI 可直接渲染的 32-bit BGRA 缓冲
    void presentToBGRA() {
        for (int y = 0; y < HEIGHT; ++y) {
            for (int x = 0; x < WIDTH; ++x) {
                rgbaBuffer[y * WIDTH + x] = palette[indices[y][x] & 0x0F];
            }
        }
    }
};

static RipEngine g_rip;

LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hwnd, &ps);

            RECT rc;
            GetClientRect(hwnd, &rc);
            int winW = rc.right - rc.left;
            int winH = rc.bottom - rc.top;

            g_rip.presentToBGRA();

            BITMAPINFO bmi{};
            bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
            bmi.bmiHeader.biWidth = RipEngine::WIDTH;
            bmi.bmiHeader.biHeight = -RipEngine::HEIGHT; // 负值表示自上而下扫描
            bmi.bmiHeader.biPlanes = 1;
            bmi.bmiHeader.biBitCount = 32;
            bmi.bmiHeader.biCompression = BI_RGB;

            SetStretchBltMode(hdc, COLORONCOLOR); // 保持硬边缘像素不模糊
            StretchDIBits(hdc, 0, 0, winW, winH,
                          0, 0, RipEngine::WIDTH, RipEngine::HEIGHT,
                          g_rip.rgbaBuffer, &bmi, DIB_RGB_COLORS, SRCCOPY);

            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE, PWSTR, int nCmdShow) {
    // 测试命令：设置亮青色(11)并画交叉线与填充块
    g_rip.executeCommand("c0B");
    g_rip.executeCommand("L0000HS9Q"); // (0,0) -> (640, 350)
    g_rip.executeCommand("c0E");
    g_rip.executeCommand("B2S2S5K5K");

    WNDCLASSW wc{};
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInst;
    wc.lpszClassName = L"RipViewerWnd";
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    RegisterClassW(&wc);

    // 默认按 4:3 CRT 比例 (960x720) 创建窗口
    HWND hwnd = CreateWindowExW(0, L"RipViewerWnd", L"RIPscrip Viewer (Win32)",
                                WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT,
                                960, 720, nullptr, nullptr, hInst, nullptr);

    ShowWindow(hwnd, nCmdShow);

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return 0;
}
```

请谨慎使用此类代码。

3\. 接下来对照 `rip.c` 补全引擎的 3 个重点

1.  **文件流与续行解析器（`RipStreamParser`）**：
    - 在 Windows 上读取 `.rip` 文件时，逐行扫描 `!|` 标记。
    - 注意：`rip.c` 中如果一行以单个反斜杠 `\` 结尾（紧跟 `\r\n` 或 `\n`），必须将下一行的内容拼接到当前命令流中再按 `|` 切分单条指令；同时处理 RIPv2 的层级命令（如 `!|1...`）。
2.  **BGI 填充与油漆桶（`RIP_FILL` & `RIP_FILL_PATTERN`）**：
    - `rip.c` 中的 Flood Fill 是边界填充（`floodfill(x, y, border_color)`），即从 `(x, y)` 向四周扩散，直到遇到指定的 `border_color` 或裁剪边界为止，**而不是现代画图软件的同色替换**。移植时务必使用显式 `std::vector<POINT>` 队列实现扫描线边界填充，避免递归爆栈。

4.  **动画播放器控制（`WM_TIMER`）**：
    - 将解析出的所有 RIP 指令存入 `std::vector<std::string> commands`。
    - 利用 `SetTimer(hwnd, 1, 16, nullptr)`（约 60 FPS），每帧执行 `N` 条指令（例如模拟 9600 bps 时每帧执行 3~5 条指令）并调用 `InvalidateRect(hwnd, nullptr, FALSE)` 触发重绘，即可完美还原当年拨号上网时代的逐帧绘图动画。

你希望下一步先扩展哪一部分的代码？

**`.rip` 文件完整流式解析器**（处理 `!|`、多行续行 `\`、RIPv1/v2 命令切分与模拟波特率播放）

**核心 BGI 图元算法**（边界 Flood Fill、8×8 填充样式掩码、中点画圆/椭圆弧）

**Borland `.CHR` 矢量字体解析与渲染**

这三部分都详细展开说说

### AI 模式针对“这三部分都详细展开说说”的回复

以下为你详细拆解这三个核心模块的底层原理与 C++ 实现参考（全部对齐 `ciolib/rip.c` 的处理规范）：

* * *

一、 `.rip` 文件完整流式解析器（协议解包与动画节流）

RIPscrip 本质上是混杂在普通 ANSI/ASCII 文本流中的转义序列。解析器必须像 `rip.c` 一样，按字符状态机逐行读取文件，准确提取出每一条独立的绘图命令。

1\. 核心解析规则（对齐 `rip.c`）

- **触发前缀**：一行中遇到 `!|`（或在行首、`ESC` 之后出现 `!|`）即进入 RIP 命令模式，直到遇到换行符 `\r` / `\n`。
- **命令分隔符**：同一行内由单个竖线 `|` 分隔多条命令（例如 `!|c0E|L00001122|B33445566`）。
- **多行续行符（`\`）**：如果一行的**最后一个有效字符（忽略 `\r\n`）是 `\`**，并且它前面没有另一个 `\` 转义，则丢弃该 `\` 和换行符，将下一行的内容无缝拼接到当前命令末尾（常用于长多边形 `RIP_POLYGON` 或文本指令 `RIP_TEXT_XY`）。
- **转义字符**：在带文本参数的指令中（如按钮标签或字符串），`\!` 代表字面量 `!`，`\|` 代表字面量 `|`，`\\` 代表字面量 `\`。
- **命令层级（Level）**：如果 `!|` 紧跟数字 `1`~`9`（如 `!|1K`），表示 RIPv2 扩展指令，需要连同数字作为命令前缀一起分发（例如操作码为 `"1K"`）。

2\. C++ 流式解析与动画队列实现

cpp

```
#include <fstream>
#include <string>
#include <vector>

struct RipCommand {
    std::string opcode; // 例如 "c", "L", "1K"
    std::string args;   // 原始 Base-36 参数及后续文本
    size_t byteCost;    // 原始字节长度，用于精确模拟串口波特率耗时
};

class RipStreamParser {
public:
    static std::vector<RipCommand> parseFile(const std::wstring& path) {
        std::ifstream file(path, std::ios::binary);
        std::vector<RipCommand> result;
        if (!file.is_open()) return result;

        std::string rawLine, logicalLine;
        bool continuing = false;

        while (std::getline(file, rawLine)) {
            // 去除末尾的 \r
            if (!rawLine.empty() && rawLine.back() == '\r') {
                rawLine.pop_back();
            }

            if (!continuing) {
                // 查找 "!|" 起始标记
                size_t pos = rawLine.find("!|");
                if (pos == std::string::npos) continue; // 纯 ANSI 文本行，独立看图器可直接跳过
                logicalLine = rawLine.substr(pos + 2);
            } else {
                logicalLine += rawLine;
            }

            // 检查行尾是否有未转义的续行符 '\'
            if (!logicalLine.empty() && logicalLine.back() == '\\') {
                size_t slashCount = 0;
                for (int i = (int)logicalLine.size() - 1; i >= 0 && logicalLine[i] == '\\'; --i) {
                    slashCount++;
                }
                if (slashCount % 2 == 1) {
                    logicalLine.pop_back(); // 移除续行符
                    continuing = true;
                    continue;
                }
            }

            continuing = false;
            splitCommands(logicalLine, result);
            logicalLine.clear();
        }
        return result;
    }

private:
    static void splitCommands(const std::string& line, std::vector<RipCommand>& out) {
        std::string token;
        bool escaped = false;

        auto flushToken = [&]() {
            if (token.empty()) return;
            RipCommand cmd;
            cmd.byteCost = token.size() + 1;
            // 判断是否为 RIPv2 带层级数字的指令 (如 '1'..'9' + 字母)
            if (token.size() >= 2 && token[0] >= '1' && token[0] <= '9') {
                cmd.opcode = token.substr(0, 2);
                cmd.args = token.substr(2);
            } else {
                cmd.opcode = token.substr(0, 1);
                cmd.args = token.substr(1);
            }
            out.push_back(std::move(cmd));
            token.clear();
        };

        for (char c : line) {
            if (escaped) {
                token.push_back(c);
                escaped = false;
            } else if (c == '\\') {
                escaped = true;
            } else if (c == '|') {
                flushToken();
            } else {
                token.push_back(c);
            }
        }
        flushToken();
    }
};
```

请谨慎使用此类代码。

- **波特率动画节流算法**：在 `WM_TIMER`（每 `16ms` 触发一次）中，如果用户选择 **9600 bps**（约 `960 字节/秒`，即每 `16ms` 接收 `15.36` 字节），只需累加 `byteBudget += (baudRate / 10.0) * 0.016`，然后循环消耗 `cmd.byteCost` 执行指令，直到 `byteBudget <= 0`。这样无论是密集小指令还是长多边形指令，动画节奏都与当年拨号调制解调器完全一致。

* * *

二、 核心 BGI 图元算法（光栅化、8×8 样式与边界填充）

Borland BGI 与现代图形 API 最大的不同在于：**样式掩码（Pattern）** 和 **边界油漆桶（Border Flood Fill）**。

1\. 8×8 填充样式掩码（`RIP_FILL_STYLE` & `RIP_FILL_PATTERN`）

BGI 内置了 12 种 8×8 点阵填充图案（如实心、横线、斜线、网格、点阵等），以及通过 `RIP_FILL_PATTERN` 自定义的 8 字节位图。  
在绘制任何实心区域（`RIP_BAR`、`RIP_FILL`、多边形填充）时，像素颜色由当前坐标 `(x, y)` 对 8 取模决定：

cpp

```
// BGI 标准 12 种内置填充样式 (每行 8 bits)
static const uint8_t BGI_FILL_PATTERNS[12][8] = {
    {0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00}, // 0: EMPTY_FILL (用背景色填充)
    {0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF}, // 1: SOLID_FILL (纯前景色)
    {0xFF,0xFF,0x00,0x00,0xFF,0xFF,0x00,0x00}, // 2: LINE_FILL (水平粗线)
    {0x01,0x02,0x04,0x08,0x10,0x20,0x40,0x80}, // 3: LTSLASH_FILL (细斜线)
    {0xE0,0xC1,0x83,0x07,0x0E,0x1C,0x38,0x70}, // 4: SLASH_FILL (粗斜线)
    {0xF0,0x78,0x3C,0x1E,0x0F,0x87,0xC3,0xE1}, // 5: BKSLASH_FILL (反粗斜线)
    {0x80,0x40,0x20,0x10,0x08,0x04,0x02,0x01}, // 6: LTBKSLASH_FILL (反细斜线)
    {0xFF,0x88,0x88,0x88,0xFF,0x88,0x88,0x88}, // 7: HATCH_FILL (细网格)
    {0x81,0x42,0x24,0x18,0x18,0x24,0x42,0x81}, // 8: XHATCH_FILL (斜交叉网格)
    {0xCC,0x33,0xCC,0x33,0xCC,0x33,0xCC,0x33}, // 9: INTERLEAVE_FILL (交错砖块)
    {0x80,0x00,0x08,0x00,0x80,0x00,0x08,0x00}, // 10: WIDE_DOT_FILL (稀疏点)
    {0x88,0x00,0x22,0x00,0x88,0x00,0x22,0x00}  // 11: CLOSE_DOT_FILL (密集点)
};

void putPatternPixel(int x, int y, uint8_t fillColor, uint8_t bgColor, const uint8_t pattern[8]) {
    uint8_t row = pattern[y & 7];
    bool isSet = (row & (0x80 >> (x & 7))) != 0;
    putPixel(x, y, isSet ? fillColor : bgColor);
}
```

请谨慎使用此类代码。

2\. 边界种子填充（`RIP_FILL` — Border Flood Fill）

**核心注意**：`RIP_FILL` 参数是 `(x, y, borderColor)`。它的停止条件是**遇到 `borderColor` 或裁剪视口边界**，即使种子点周围原本有多种颜色杂色，只要不是 `borderColor`，就会全部被覆盖！  
为了防止带有图案的填充在遍历时死循环，必须维护一个独立的 `visited[350][640]` 位图：

cpp

```
void floodFillBorder(int startX, int startY, uint8_t borderColor, uint8_t fillColor, uint8_t bgColor, const uint8_t pattern[8]) {
    if (startX < clipX1 || startX > clipX2 || startY < clipY1 || startY > clipY2) return;
    if (indices[startY][startX] == borderColor) return;

    static bool visited[350][640];
    std::memset(visited, 0, sizeof(visited));

    std::vector<POINT> stack;
    stack.reserve(4096);
    stack.push_back({startX, startY});
    visited[startY][startX] = true;

    while (!stack.empty()) {
        POINT p = stack.back();
        stack.pop_back();

        // 向左扫描整条水平线段
        int xLeft = p.x;
        while (xLeft > clipX1 && indices[p.y][xLeft - 1] != borderColor && !visited[p.y][xLeft - 1]) {
            xLeft--;
        }
        // 向右扫描整条水平线段
        int xRight = p.x;
        while (xRight < clipX2 && indices[p.y][xRight + 1] != borderColor && !visited[p.y][xRight + 1]) {
            xRight++;
        }

        // 绘制整条扫描线，并上下探测新种子
        for (int x = xLeft; x <= xRight; ++x) {
            visited[p.y][x] = true;
            putPatternPixel(x, p.y, fillColor, bgColor, pattern);

            if (p.y > clipY1 && indices[p.y - 1][x] != borderColor && !visited[p.y - 1][x]) {
                visited[p.y - 1][x] = true;
                stack.push_back({x, p.y - 1});
            }
            if (p.y < clipY2 && indices[p.y + 1][x] != borderColor && !visited[p.y + 1][x]) {
                visited[p.y + 1][x] = true;
                stack.push_back({x, p.y + 1});
            }
        }
    }
}
```

请谨慎使用此类代码。

3\. EGA 纵横比校正的圆与椭圆（`RIP_CIRCLE` & `RIP_OVAL`）

在 EGA 640×350 模式下，像素高度大于宽度。在 `rip.c` 中，画圆 `circle(xc, yc, r)` 时会将垂直半径乘以纵横比因子 `aspect = 0.7291667`（即 `350.0 / 480.0`，使 640×350 在 4:3 屏幕上看起来是正圆）：

- 水平半径 `rx = r`
- 垂直半径 `ry = static_cast<int>(std::round(r * 0.7291667))`
- 随后统一调用椭圆光栅化算法 `drawEllipse(xc, yc, rx, ry)` 即可。

* * *

三、 Borland `.CHR` 矢量字体解析与渲染

BBS 时代的 RIP 标题艺术字全部依赖 Borland BGI 的 `.CHR` 矢量笔画字体（如 `TRIP.CHR` 衬线体、`GOTH.CHR` 哥特体、`SANS.CHR` 无衬线体、`LITT.CHR` 小字体）。`rip.c` 直接内置了对 `.CHR` 二进制格式的解析器。

1\. `.CHR` 二进制文件结构

1.  **版权文本头**：以 ASCII 文本 `"PK\x08\x08BGI "` 开头，直到遇到字节 `0x1A`（EOF 标记）结束。
2.  **文件头信息（紧跟 `0x1A` 之后）**：
    - `uint16_t headerSize`：字体数据区起始偏移（通常为 `0x80`）。
    - `char fontName[4]`：4 字节字体代号。
    - `uint16_t fontSize`：字节码总长度。
    - `uint8_t majorVer, minorVer`：版本号。
3.  **字体度量与偏移表（从 `headerSize` 处开始）**：
    - `char signature`：固定为 `'+'`（`0x2B`）。
    - `uint16_t numChars`：包含的字符总数（通常为 96~224 个）。
    - `uint8_t firstChar`：起始 ASCII 码（通常为 `0x20` 空格）。
    - `uint16_t strokeOffset`：所有字符笔画指令池的相对偏移。
    - `int8_t orgToCap`：基线到字符顶部的高度（正值）。
    - `int8_t orgToBase`：基线偏移（通常为 0）。
    - `int8_t orgToDec`：基线到底部下沉部分（如 `g`, `y`）的偏移（负值）。
    - 紧接着是 `numChars` 个 `uint16_t` 偏移数组，以及 `numChars` 个 `uint8_t` 字符宽度数组。

2\. 笔画指令（Stroke Opcodes）解码规则

每个字符的笔画由一串 **2 字节（16-bit）指令** 组成，每次读取两个字节 `(b0, b1)`：

- **操作码提取**：取 `b0` 的第 7 位（`b0 & 0x80`）和 `b1` 的第 7 位（`b1 & 0x80`）组成 2-bit 操作码：
    - `op == 0`（`00`）：**结束（END）**，当前字符绘制完成。
    - `op == 1`（`01`）：**扫描线标志（DO_SCAN）**，高级填充用，常规线框渲染可忽略。
    - `op == 2`（`10`）：**抬笔移动（MOVE_TO）**，将画笔移动到 `(x, y)`，不画线。
    - `op == 3`（`11`）：**落笔划线（DRAW_TO）**，从当前画笔位置画直线到 `(x, y)`。
- **7-bit 有符号坐标提取**：
    - `int x = b0 & 0x7F; if (x & 0x40) x -= 128;`（将 7 位二进制补码转为 `-64 ~ +63`）。
    - `int y = b1 & 0x7F; if (y & 0x40) y -= 128;`（注意：`.CHR` 坐标系 **Y 轴向上为正**，映射到屏幕坐标时需取 `-y`）。

3\. C++ `.CHR` 渲染核心函数

cpp

```
struct BgiFont {
    uint8_t firstChar = 0x20;
    uint16_t numChars = 0;
    int8_t capHeight = 0;
    int8_t decHeight = 0;
    std::vector<uint16_t> offsets;
    std::vector<uint8_t> widths;
    std::vector<uint8_t> strokes;
    bool loaded = false;

    bool loadFromFile(const std::wstring& path) {
        std::ifstream f(path, std::ios::binary);
        if (!f) return false;
        std::vector<uint8_t> buf((std::istreambuf_iterator<char>(f)), {});
        
        // 查找 0x1A 结束符
        size_t pos = 0;
        while (pos < buf.size() && buf[pos] != 0x1A) pos++;
        if (pos + 8 >= buf.size()) return false;
        pos++; // 跳过 0x1A

        uint16_t headerSize = *reinterpret_cast<uint16_t*>(&buf[pos]);
        if (headerSize + 16 >= buf.size() || buf[headerSize] != '+') return false;

        numChars = *reinterpret_cast<uint16_t*>(&buf[headerSize + 1]);
        firstChar = buf[headerSize + 4];
        uint16_t strokeBase = *reinterpret_cast<uint16_t*>(&buf[headerSize + 5]);
        capHeight = static_cast<int8_t>(buf[headerSize + 8]);
        decHeight = static_cast<int8_t>(buf[headerSize + 10]);

        size_t tableStart = headerSize + 16;
        offsets.resize(numChars);
        widths.resize(numChars);
        std::memcpy(offsets.data(), &buf[tableStart], numChars * 2);
        std::memcpy(widths.data(), &buf[tableStart + numChars * 2], numChars);

        size_t strokeStart = headerSize + strokeBase;
        strokes.assign(buf.begin() + strokeStart, buf.end());
        loaded = true;
        return true;
    }
};

// 将单个 .CHR 字符光栅化到 RipEngine (支持水平/垂直方向与缩放比例)
void drawChrChar(RipEngine& engine, const BgiFont& font, char ch, int& penX, int& penY,
                 double scaleX, double scaleY, bool vertical) {
    uint8_t idx = static_cast<uint8_t>(ch);
    if (!font.loaded || idx < font.firstChar || idx >= font.firstChar + font.numChars) return;

    int charIdx = idx - font.firstChar;
    size_t p = font.offsets[charIdx];
    int curX = 0, curY = 0;

    while (p + 1 < font.strokes.size()) {
        uint8_t b0 = font.strokes[p];
        uint8_t b1 = font.strokes[p + 1];
        p += 2;

        int op = ((b0 & 0x80) >> 6) | ((b1 & 0x80) >> 7);
        if (op == 0) break; // END

        int sx = b0 & 0x7F; if (sx & 0x40) sx -= 128;
        int sy = b1 & 0x7F; if (sy & 0x40) sy -= 128;

        // 坐标变换（垂直方向逆时针旋转 90 度）
        int dx = vertical ? static_cast<int>(-sy * scaleY) : static_cast<int>(sx * scaleX);
        int dy = vertical ? static_cast<int>(-sx * scaleX) : static_cast<int>(-sy * scaleY);

        if (op == 2) { // MOVE_TO
            curX = dx;
            curY = dy;
        } else if (op == 3) { // DRAW_TO
            engine.drawLine(penX + curX, penY + curY, penX + dx, penY + dy);
            curX = dx;
            curY = dy;
        }
    }

    // 推进画笔坐标到下一个字符位置
    int advance = font.widths[charIdx];
    if (vertical) penY -= static_cast<int>(advance * scaleX);
    else          penX += static_cast<int>(advance * scaleX);
}
```

请谨慎使用此类代码。

- **获取 `.CHR` 字体文件**：你可以直接从 Synchronet 仓库的 `src/conio/`（部分字体已内嵌为 C 数组）或经典开源包（如 `libXbgi` / FreeDOS BGI 字体包）中获取 `TRIP.CHR`、`LITT.CHR`、`SANS.CHR`、`GOTH.CHR` 等共 10 个标准字体文件，与 `.exe` 放在同一目录下加载即可。

需要我帮你把这三部分整合进一个**完整的单文件/多文件 Visual Studio 工程结构**（包含 `.rip` 拖拽打开、快捷键控制波特率播放、内嵌 CP437 8×8 点阵字体），还是继续讲解 **离屏位图剪贴板（`RIP_GET_IMAGE` / `RIP_PUT_IMAGE`）与 `.ICN` 图标加载** 的实现？

必须要这些字体文件吗？内嵌可能吗？有什么问题吗

### AI 模式针对“必须要这些字体文件吗？内嵌可能吗？有什么问题吗”的回复

**不需要外部字体文件，完全可以内嵌进 `.exe` 中**——而且 Synchronet 官方的 `ciolib`（SyncTERM）正是这样做的。

1\. 内嵌的可行性与体积

Borland BGI 的整套 10 个标准 `.CHR` 矢量字体（`TRIP`、`LITT`、`SANS`、`GOTH`、`SCRI`、`SIMP`、`TSCR`、`LCOM`、`EURO`、`BOLD`）加上默认 8×8 点阵字体，全部加起来原始大小只有 **约 60 KB ～ 80 KB**。

- 在 C++ 中，只需用脚本（或 `xxd -i`）把这几个文件转成 `static const unsigned char font_trip_chr[] = { ... };` 常量数组，就能做到**单文件零依赖运行**，完全不需要分发外部文件夹。
- **获取途径**：在 Synchronet 仓库的 `src/conio/` 目录下（如 `bgi_fonts.c` 或相关头文件中），作者已经把这批字体转换成了 C 语言静态字节数组，你可以直接参考或提取。

* * *

2\. 内嵌字体可能遇到的 3 个实际问题与对策

- **版权与开源协议问题（最需注意）**
    - **问题**：当年 Borland Turbo C / Borland Pascal 自带的原始 `.CHR` 字体属于商业软件资产（虽然已过去 30 多年，严格意义上仍受旧版权保护）。
    - **对策**：如果你的项目计划开源（MIT / GPL），**不要直接打包原版 Borland 商业磁盘里的 `.CHR`**，而是使用开源社区重制的兼容替代字体（例如 **Synchronet `ciolib` 自带的开源重制版 BGI 字体数组**，或 **FreeDOS / `libXbgi`** 里的公共领域/开源 `.CHR` 字体），它们的字形度量（宽度、基线高度）与原版一致，不会导致排版错位。
- **找不到对应字体号时的降级（Fallback）问题**
    - **问题**：RIPscrip 的 `RIP_FONT_STYLE` 命令支持 `0`～`10` 共 11 种字体（其中 `0` 是 8×8 点阵默认字体，`1`～`10` 是 `.CHR` 矢量字体），部分老旧 BBS 作品甚至会请求自定义编号。如果某款字体未内嵌或加载失败，直接跳过渲染会导致画面上的按钮文字或标题完全消失。
    - **对策**：在引擎中实现**两级降级策略**：
        1.  优先匹配对应的内嵌 `.CHR` 数组；
        2.  若编号越界或未内嵌，自动回退到内嵌的 
            
            **8×8 CP437 点阵字体** 按缩放倍数放大绘制（这也是原版 BGI 找不到 `.CHR` 文件时的标准降级行为）。
- **缩放与粗细比例（`UserCharSize`）差异**
    - **问题**：RIPscrip 允许通过 `RIP_FONT_STYLE` 指定任意倍数，某些作者会用极高的放大倍数绘制超大艺术字，而纯单像素直线（1px 宽）在放大 6～8 倍后会显得过细。
    - **对策**：这是原版 BGI 的原生特性（`rip.c` 也是严格按 1px 直线绘制），**保持原样即可，千万不要自作主张加粗线条**，否则会遮挡作者精心设计的重叠阴影特效。

* * *

3\. 代码改造极简方式

只需把上一节 `BgiFont` 的加载入口从 `std::ifstream` 改为接收内存指针和长度即可同时兼容“**默认内嵌**”与“**外部覆盖**”：

cpp

```
bool BgiFont::loadFromMemory(const uint8_t* data, size_t size) {
    // 逻辑与 loadFromFile 完全一致，直接从 data[0..size-1] 解析 0x1A 和 '+' 头即可
}
```

请谨慎使用此类代码。

这样启动时直接指向内嵌常量数组，零 I/O 开销、零外部依赖；如果用户同级目录下放了自定义的 `.CHR` 文件，也可以优先加载外部文件覆盖默认字体。

需要我帮你整理一份

**完整的工程文件清单与模块接口设计**，还是继续讲解 

**离屏位图剪贴板（`RIP_GET_IMAGE` / `RIP_PUT_IMAGE`）与 `.ICN` 图标加载** 的实现？

离屏位图剪贴板（RIP_GET_IMAGE / RIP_PUT_IMAGE）与 .ICN 图标加载

### AI 模式针对“离屏位图剪贴板（RIP_GET_IMAGE / RIP_PUT_IMAGE）与 .ICN 图标加载”的回复

离屏位图剪贴板（`RIP_GET_IMAGE` / `RIP_PUT_IMAGE`）与 `.ICN` 图标加载在 RIPscrip 动画和交互界面中极其常用（例如：弹窗背景保存与恢复、精灵移动擦除、按钮图标贴图）。

这两者本质上使用的是完全相同的 **BGI 内存位图格式**。下面为你详细拆解它们的底层数据结构与 C++ 实现逻辑（对齐 `ciolib/rip.c`）。

* * *

一、 离屏位图剪贴板（`RIP_GET_IMAGE` & `RIP_PUT_IMAGE`）

1\. 核心协议与参数（Base-36 编码）

- **截取区域存入剪贴板（`RIP_GET_IMAGE` — 指令码 `1C`）**：
    - 格式：`!|1C<x0:2><y0:2><x1:2><y1:2><res:1>`
    - 作用：将屏幕上矩形区域 `(x0, y0)` 到 `(x1, y1)`（包含边界）的 4-bit 索引色像素拷贝到**全局唯一内部剪贴板**中（覆盖上一次保存的内容）。`res` 为保留位（通常为 `0`）。
- **从剪贴板贴回屏幕（`RIP_PUT_IMAGE` — 指令码 `1P`）**：
    - 格式：`!|1P<x:2><y:2><mode:2><res:1>`
    - 作用：以 `(x, y)` 为左上角，将剪贴板中的位图按指定光栅操作模式（`mode`）贴到画布上。

2\. `PUT_IMAGE` 的 5 种光栅混合模式（`mode`）

`rip.c` 完整复刻了 Borland BGI `putimage()` 的 5 种布尔位运算模式，其中 **XOR 模式** 是实现无损光标移动和动画擦除的灵魂：

- `0` (**`COPY_PUT`**)：直接覆盖目标像素 (`dst = src`)
- `1` (**`XOR_PUT`**)：按位异或 (`dst ^= src`) —— 连续在同一位置贴两次即可完美还原背景
- `2` (**`OR_PUT`**)：按位或 (`dst |= src`)
- `3` (**`AND_PUT`**)：按位与 (`dst &= src`)
- `4` (
    
    **`NOT_PUT`**)：取反覆盖 (`dst = (~src) & 0x0F`)

3\. C++ 剪贴板实现

cpp

```
struct RipBitmap {
    int width = 0;
    int height = 0;
    std::vector<uint8_t> pixels; // 存储 0..15 的 EGA 调色板索引
};

// 全局内部剪贴板
RipBitmap g_clipboard;

// 1C: RIP_GET_IMAGE
void getImage(int x0, int y0, int x1, int y1) {
    if (x0 > x1) std::swap(x0, x1);
    if (y0 > y1) std::swap(y0, y1);

    // 限制在 640x350 物理边界内
    x0 = std::max(0, std::min(639, x0));
    x1 = std::max(0, std::min(639, x1));
    y0 = std::max(0, std::min(349, y0));
    y1 = std::max(0, std::min(349, y1));

    g_clipboard.width = x1 - x0 + 1;
    g_clipboard.height = y1 - y0 + 1;
    g_clipboard.pixels.resize(g_clipboard.width * g_clipboard.height);

    for (int y = 0; y < g_clipboard.height; ++y) {
        for (int x = 0; x < g_clipboard.width; ++x) {
            g_clipboard.pixels[y * g_clipboard.width + x] = indices[y0 + y][x0 + x] & 0x0F;
        }
    }
}

// 1P: RIP_PUT_IMAGE (注意：受当前 Viewport 裁剪边界限制，但不受全局 writeMode 影响)
void putBitmap(const RipBitmap& bmp, int dstX, int dstY, int mode) {
    if (bmp.width <= 0 || bmp.height <= 0 || bmp.pixels.empty()) return;

    for (int y = 0; y < bmp.height; ++y) {
        int py = dstY + y;
        if (py < clipY1 || py > clipY2) continue;

        for (int x = 0; x < bmp.width; ++x) {
            int px = dstX + x;
            if (px < clipX1 || px > clipX2) continue;

            uint8_t src = bmp.pixels[y * bmp.width + x] & 0x0F;
            uint8_t dst = indices[py][px] & 0x0F;

            switch (mode) {
                case 0: dst = src; break;               // COPY_PUT
                case 1: dst ^= src; break;              // XOR_PUT
                case 2: dst |= src; break;              // OR_PUT
                case 3: dst &= src; break;              // AND_PUT
                case 4: dst = (~src) & 0x0F; break;     // NOT_PUT
                default: dst = src; break;
            }
            indices[py][px] = dst;
        }
    }
}
```

请谨慎使用此类代码。

* * *

二、 `.ICN` 图标文件加载与解码（`RIP_LOAD_ICON`）

1\. 指令格式（`RIP_LOAD_ICON` — 指令码 `1I`）

- 格式：`!|1I<x:2><y:2><mode:2><clipboard:1><res:2><filename>`
- 参数含义：
    - `(x, y)`：图标在屏幕上的绘制起点坐标。
    - `mode`：贴图混合模式（同 `PUT_IMAGE` 的 `0`~`4`）。
    - `clipboard`：是否为 `1`。若为 `1`，加载图标的同时**也将其存入全局内部剪贴板**（供后续 `RIP_PUT_IMAGE` 重复使用，非常常见！）。
    - `res`：2 位保留字符。
    - `filename`：图标文件名（例如 `ARROW.ICN`），不带路径时默认在当前 `.rip` 文件同级目录下查找（需做大小写不敏感匹配）。

2\. `.ICN` 二进制文件结构（EGA 4 位平面格式）

`.ICN` 是 Borland BGI `getimage()` 直接 fwrite 到磁盘的原始内存转储，采用 **EGA 4 颜色位平面（4 Bit-Planes）按行交错存储**：

- **文件头（4 字节）**：
    - `uint16_t widthMinus1`：图标宽度减 1（实际宽度 `W = widthMinus1 + 1`）。
    - `uint16_t heightMinus1`：图标高度减 1（实际高度 `H = heightMinus1 + 1`）。
- **像素数据区（从偏移 `4` 开始）**：
    - 每行每个位平面占用的字节数：`bytesPerPlane = (W + 7) / 8`（按 8 像素字节对齐，高位 `0x80` 在左）。
    - 对于每一行 `y`（从 `0` 到 `H - 1`），依次连续存储 **4 个位平面**（共 `4 * bytesPerPlane` 字节）：
        - Plane 0：Bit 0（蓝色分量）
        - Plane 1：Bit 1（绿色分量）
        - Plane 2：Bit 2（红色分量）
        - Plane 3：Bit 3（高亮分量）
        - *(注：部分早期 BGI 版本平面顺序为 Plane 3 -> 2 -> 1 -> 0，即 `0x08 >> p`，`rip.c` 中使用的是从高位平面到低位平面 `0x08 >> p`)*。

3\. C++ `.ICN` 文件解析器

cpp

```
bool loadBgiIcon(const std::wstring& path, RipBitmap& outBmp) {
    std::ifstream f(path, std::ios::binary);
    if (!f.is_open()) return false;

    uint16_t wMinus1 = 0, hMinus1 = 0;
    f.read(reinterpret_cast<char*>(&wMinus1), 2);
    f.read(reinterpret_cast<char*>(&hMinus1), 2);
    if (!f) return false;

    int w = static_cast<int>(wMinus1) + 1;
    int h = static_cast<int>(hMinus1) + 1;
    if (w <= 0 || w > 640 || h <= 0 || h > 350) return false;

    int bytesPerPlane = (w + 7) / 8;
    std::vector<uint8_t> rowBuf(bytesPerPlane * 4);

    outBmp.width = w;
    outBmp.height = h;
    outBmp.pixels.assign(w * h, 0);

    for (int y = 0; y < h; ++y) {
        f.read(reinterpret_cast<char*>(rowBuf.data()), rowBuf.size());
        if (!f) return false;

        // 合并 4 个位平面还原 0..15 索引色
        for (int p = 0; p < 4; ++p) {
            const uint8_t* planePtr = &rowBuf[p * bytesPerPlane];
            uint8_t bitMask = 1 << (3 - p); // rip.c 标准顺序: Plane 0 对应最高位 Bit 3
            for (int x = 0; x < w; ++x) {
                uint8_t byteVal = planePtr[x >> 3];
                if (byteVal & (0x80 >> (x & 7))) {
                    outBmp.pixels[y * w + x] |= bitMask;
                }
            }
        }
    }
    return true;
}
```

请谨慎使用此类代码。

* * *

三、 独立查看器处理 `.ICN` 的 2 个实用细节

1.  **路径安全与大小写兼容**：DOS 时代的 `.rip` 文件经常写 `!|1I...button.icn`，而实际磁盘上的文件名可能是 `BUTTON.ICN`（或反过来）。在 Windows 上虽然 NTFS 默认大小写不敏感，但仍建议将 `filename` 中的 `/` 与 `\` 统一规范化，并**禁止 `..` 跨目录遍历**。
2.  **`RIP_SAVE_ICON`（`1S`）的拦截**：部分 RIP 文件包含将屏幕区域保存为 `.ICN` 文件的指令（`!|1S...`）。在独立看图器中应**直接忽略写盘操作**，避免查看恶意或老旧文件时在本地硬盘生成垃圾文件。

至此，RIP 渲染引擎的所有核心子系统已全部拆解完毕。需要我帮你把它们整合成一份**完整的 Visual Studio 多文件工程结构（头文件与模块接口划分）**，还是针对某个具体命令（如**多边形扫描线填充**或**椭圆弧 `RIP_OVAL_ARC`**）补充细节代码？

把这些加入到已经存在的 retro art 渲染框架如渲染 vt100 ，ans动画时需要注意的

### AI 模式针对“把这些加入到已经存在的 retro art 渲染框架如渲染 vt100 ，ans动画时需要注意的”的回复

将 RIPscrip 渲染引擎集成到现有的 **Retro Art（VT100 / ANSI 动画）渲染框架**中，最大的挑战不在于画图本身，而在于**“双引擎共存时的流调度、视口抢占与屏幕状态同步”**。

参考 Synchronet `ciolib` 的架构设计，整合时必须重点处理以下 **5 个核心衔接点**：

* * *

1\. 字节流分发器（Stream Multiplexer）的优先级与切换

在 BBS 艺术作品中，ANSI 转义序列（`ESC[...`）和 RIP 命令（`!|...`）经常在同一个文件中交替出现（例如：先用 RIP 画背景边框，再用 ANSI 在中间打印彩色文字）。

- **行首 / `ESC` 触发判定**：
    - RIP 命令不是在任意位置都能触发的！按照 `rip.c` 规范，只有当 `!|` 出现在**行首（前一字节是 `\n` 或文件开头）**，或者**紧跟在 `ESC`（`0x1B`）控制序列结束之后**，才会被识别为 RIP 命令模式；否则 `!|` 只是普通文本字符（比如代码或颜文字里的 `|`）。
- **互斥状态机**：
    - 当字符流进入 RIP 模式后，所有字节必须**拦截并喂给 `RipParser`**，绝不能漏进 VT100/ANSI 解析器（否则屏幕上会印出一堆乱码 Base-36 字母）。
    - 直到遇到未转义的换行符 `\n`（且前一个字符不是续行符 `\`），字节流控制权才交还给 ANSI 解析器。

* * *

2\. 分辨率与字体栅格的统一（640×350 vs 80×25）

现有的 VT100/ANSI 框架通常是基于 **80×25 字符网格**（例如 `8×16` 字体对应 `640×400` VGA 分辨率，或 `8×14` 字体对应 `640×350` EGA 分辨率）。

- **分辨率对齐**：
    - RIPscrip 强制工作在 **`640×350`（EGA）** 坐标系下。如果你的 ANSI 引擎默认是 `640×400`（VGA `8×16` 字体），在检测到首个有效 RIP 命令（或 `RIP_RESET_WINDOWS` `!|w`）时，画布必须自动切换到 `640×350` 模式（同时将 ANSI 字符点阵切换为 
        
        **`8×14` CP437 字体**，这样 `80×25` 刚好等于 `640×350`）。
- **共享同一块 `640×350` 像素帧缓冲**：
    - 不要维护两张独立的屏幕纹理再做 Alpha 叠加，那样会破坏 XOR 异或特效。
    - 正确做法是：**ANSI 字符渲染器和 RIP 矢量光栅器直接写入同一个 `640×350` 的 4-bit 索引色缓冲**。这样 RIP 画的线条可以被后续的 ANSI 字符覆盖，反之亦然。

* * *

3\. Text Window（文本窗口）与 Viewport（图形视口）的隔离

这是集成时最容易出 Bug 的地方：RIP 协议允许把屏幕切成两半——上半部分画图，下半部分作为滚动的 ANSI 终端窗口（比如对话栏）。

- **`RIP_TEXT_WINDOW` (`!|T<x0><y0><x1><y1><wrap><size>`)**：
    - 该指令定义了 **VT100/ANSI 解析器的活动边界**（以字符行列为单位，例如第 18 行到第 24 行，第 2 列到第 78 列）。
    - 一旦设置了 `RIP_TEXT_WINDOW`，你的 ANSI 引擎在执行换行（`\n`）、清屏（`ESC[2J`）、光标定位（`ESC[H`）和滚屏时，**绝对不能越出这个子矩形区域**，更不能把外部 RIP 画好的边框清空！
- **默认隐藏光标**：
    - 在纯 ANSI 模式下通常有闪烁的下划线光标；但当 RIP 模式下发 `RIP_HOME` 或进入图形绘制时，应默认隐藏文本光标（除非显式激活 `RIP_TEXT_WINDOW` 且收到文本输出），防止光标闪烁破坏矢量画面。

* * *

4\. 调色板同步与状态重置（`ESC[0m` 与 `!|w`）

- **共享 16 色调色板**：
    - ANSI 的 16 色（标准 8 色 + 高亮 8 色）与 RIP 的 EGA 16 色在底层索引上是完全一致的（`0=黑, 1=蓝, 2=绿, 3=青, 4=红, 5=品红, 6=棕/黄, 7=浅灰...`）。
    - 如果 RIP 指令执行了 `RIP_SET_PALETTE`（`!|Q`）或 `RIP_ONE_PALETTE`（`!|a`）修改了某个颜色槽的 RGB 值，**ANSI 渲染出的对应颜色文字也必须同步变色**（如果共享索引色缓冲，这一步自动生效）。
- **清屏行为差异**：
    - ANSI 的 `ESC[2J` 只清空当前的 `RIP_TEXT_WINDOW` 区域；
    - RIP 的 `RIP_ERASE_WINDOW` (`!|E`) 只清空当前的图形 `Viewport`；
    - RIP 的 `RIP_ERASE_VIEW` (`!|e`) 或 `RIP_RESET_WINDOWS` (`!|w`) 才会重置全屏并恢复默认 80×25 文本窗口。

* * *

5\. 统一时间轴与波特率节流（Animation Timing）

Retro Art 框架通常自带**“模拟波特率（Baud Rate）”**或**“SAUCE 速率控制”**。

- **按原始字节数统一计费**：
    - 不要按“每帧画 1 个 ANSI 字符”或“每帧执行 1 条 RIP 指令”来控制动画速度。
    - 最还原的做法是**在字节流入口处做统一节流**：假设当前模拟 `14400 bps`（约 `1440 字节/秒`），每帧从文件中读取固定字节数送入“流分发器”。一条长长的 RIP 多边形指令（占 80 字节）自然比一条短指令（占 10 字节）消耗更多帧时间，ANSI 文本与 RIP 矢量动画的播放节奏就能完美同步。
- **识别 SAUCE 元数据**：
    - 很多 `.rip` 和 `.ans` 文件末尾带有 **128 字节的 `SAUCE` 记录**（以 `"SAUCE00"` 开头）。
    - 字节流读到 `0x1A`（EOF 标记）或 `"SAUCE00"` 时必须立即停止解析，否则会把 SAUCE 元数据当成乱码画出来；同时还可以读取 SAUCE 里的 `TInfo4`（波特率/速度提示）作为默认播放速度。

你现有的 Retro Art 框架底层是用 

**字符网格缓冲（Cell Grid）** 还是 

**直接像素帧缓冲（Pixel Framebuffer）** 渲染的？我可以针对你的架构给出具体的类接口对接建议。

retro art 框架只是显示文件，现实中存在 ans和 rip混合文件吗？这种情况应该很少吧

### AI 模式针对“retro art 框架只是显示文件，现实中存在 ans和 rip混合文件吗？这种情况应该很少吧”的回复

你说得非常准确：**在纯粹的 Retro Art 艺术作品文件中，`.ans` 和 `.rip` 混合的情况确实极少，绝大多数艺术文件都是纯粹的 `.rip` 或纯粹的 `.ans`。**

但之所以 `rip.c` 做了那么多复杂的混合设计，是因为现实中存在以下 **3 种历史真实场景**（了解它们能帮你决定在自己的查看器里做多大程度的兼容，避免过度设计）：

* * *

1\. 现实中到底有没有混合文件？

- **纯艺术画作（.rip 文件）—— 90% 以上情况**：
    - 当年艺术组织（如 ACiD、iCE）发布的 `.rip` 作品，通常**通篇都是 `!|...` 矢量指令**，甚至连文字都是用 RIP 自带的 `RIP_TEXT_XY` 或 `.CHR` 矢量字体画出来的，完全不涉及 VT100/ANSI 文本渲染。
- **BBS 欢迎屏 / 菜单模板（真实存在混合）—— 约 5%～10%**：
    - 当年支持 RIP 的 BBS 系统（如 Renegade、Telegard、Synchronet），站长经常会制作“**上图形、下文字**”的菜单文件：文件开头用 `!|w|T00144W1800|...` 画一个漂亮的矢量顶部 Banner，并在屏幕下半部分开辟一个 `Text Window`，紧接着在同一个文件末尾直接跟一段标准 **ANSI 彩色字符列表**（显示版块名称、站长留言等）。如果你用纯 RIP 引擎打开这种文件，下半部分会是全黑的。
- **防乱码降级提示（非常常见，几乎每个 `.rip` 文件都有）**：
    - 很多 `.rip` 文件的**第一行**会放一句纯文本或带颜色的 ANSI 提示，例如：`ESC[2JESC[1;31mThis file requires a RIPscrip compatible terminal!`，紧接着第二行才开始 `!|w|...`。
    - 如果查看器完全不处理或没过滤这第一行，在纯 RIP 解析器里直接跳过非 `!|` 行即可；但在混合框架里，如果不注意执行顺序，第一行的 `ESC[2J` 可能会受影响（当然它在最开头执行完就被后面的 RIP 覆盖了，所以无伤大雅）。

* * *

2\. 给纯文件查看器的“极简务实”集成建议

既然你的框架定位是**文件查看器**（而不是实时互动的 Telnet/SSH 终端），**完全不需要把 VT100 和 RIP 揉成一个复杂的状态机**，用下面这种“**零侵入挂接方案**”即可用最少的代码覆盖 99% 的文件（包括上述 BBS 混合菜单）：

1.  **自动识别入口（路由分发）**
    
    ：
    - 打开文件时扫描前几 KB（跳过开头的 ANSI 提示行或 SAUCE 头），只要发现有效的 `!|` 序列，就判定为 **RIP 模式**；否则走你原有的 **ANSI/VT100 引擎**。
2.  **共享底层画布（`640×350`）**：
    - 进入 RIP 模式时，把你的渲染目标切换为 `640×350` 像素缓冲。
    - 如果文件里混有普通 ANSI 字符（非 `!|` 行），直接把它们交给现有的 ANSI 解析器渲染到同一张 `640×350` 画布上（只需限制 ANSI 解析器的打印边界在 `RIP_TEXT_WINDOW` 指定的行列范围内即可）。
3.  **直接砍掉交互协议**：
    - `RIP_MOUSE`（鼠标热区）、`RIP_BUTTON`（按钮点击回传）、`RIP_QUERY`（终端版本查询）、`RIP_BEGIN_TEXT`（远端文本块模式）在纯文件查看器中**全部直接忽略（No-op）**即可，不会影响任何画面显示。

这样你既保留了现有 Retro Art 框架的完整能力，又不用为了极少见的复杂混合交互去重构整个终端底层。

需要我帮你梳理一下如何从文件头快速准确地区分 

**`.rip`、`.ans`、`.xb`（XBin）、`.idf` 等常见 Retro Art 格式**，还是你已经准备好直接动手编码了？

如果保留交互协议的实现，对架构有什么印象

### AI 模式针对“如果保留交互协议的实现，对架构有什么印象”的回复

在纯文件查看器中保留**完整交互协议（鼠标热区、3D 按钮、查询回传、剪贴板宏等）**， ==\[突显文字开始\] 会让软件架构从单一的**“无状态单向渲染管线”**，演变为一个**“双向事件驱动的微型状态机（Mini-Terminal / GUI Runtime）”** \[突显文字结束\]== 。

对架构的具体影响主要体现在以下 **5 个核心模块的新增与耦合**：

* * *

1\. 渲染与解析解耦：从“一次性解码”变成“常驻会话（Session）”

- **之前（纯查看器）**：文件读取完、指令跑完，解析器就可以销毁了，屏幕只剩一张静态图片。
- **保留交互后**：解析器和画布必须绑定为一个**常驻的 `RipSession` 对象**。当鼠标点击屏幕上的按钮时，引擎需要根据当前屏幕上注册的交互控件列表，动态触发回调、重绘按钮按下状态，甚至在本地模拟执行下一段脚本。

* * *

2\. 新增 UI 控件树与命中检测（Hit-Testing）层

RIP 协议自带一套完整的 GUI 控件系统（虽然简陋，但麻雀俱全），你需要在引擎中维护一个**动态控件列表**：

- **鼠标热区（`RIP_MOUSE` — `1M`）**：记录矩形坐标 `(x0, y0, x1, y1)`、是否点击后清除屏幕（`clk` 标志）、以及触发时发送的宿主命令字符串（`text`，如 `"G\r"` 或 `"1\r"`）。
- **3D 立体按钮（`RIP_BUTTON` — `1U` / `RIP_BUTTON_STYLE` — `1B`）**：
    - 除了渲染带立体倒角（Bevel）、阴影、快捷键下划线和 `.ICN` 图标的按钮外观外，还必须将其注册为可点击对象。
    - **视觉反馈状态机**：点击按钮时，渲染器需要支持**“按下凹陷效果（Invert/Sunken Bevel）”**（将亮边与暗边颜色对调重绘），并在松开鼠标后恢复或执行清屏。
- **坐标系反向映射（Window -> `640×350`）**：
    - 你的 Windows 窗口支持任意拉伸缩放（如 `960×720` 或全屏黑边居中），输入层必须实现 `screenToRipCoords(winX, winY)`，把窗口鼠标坐标精确还原为 `0..639 × 0..349` 坐标去遍历命中列表（按注册倒序检测，后画的控件优先响应）。

* * *

3\. 新增“上行回传通道（Host Callback / Output Sink）”

在真实的 BBS 中，点击按钮或收到终端查询（`RIP_QUERY` — `1$`）时，终端会把字符串通过串口/Telnet 发给服务器。  
在本地架构中，你需要设计一个抽象的 **输出回调接口（

`OnHostCommandCallback`）**：

- **用于远程连接**：如果你未来打算给查看器加上 Telnet/SSH 联机功能，这个回调直接绑定 `socket.send(cmd)` 即可无缝升级为完整 BBS 客户端。
- **用于本地多文件联动（Door/Menu 预览）**：很多复古 BBS 艺术包是一套相互跳转的 `.rip` 菜单集合（例如主菜单 `MAIN.RIP` 点击按钮发送 `"F"`，对应跳转到文件菜单 `FILES.RIP`）。通过这个回调，你可以在查看器状态栏显示\*“发送命令: `[F]`”\*，甚至允许用户配置本地目录自动加载同名 `.rip` 文件，实现离线体验当年 BBS 逛站点的完整流程！

* * *

4\. 键盘快捷键与文本输入焦点管理

RIP 按钮除了鼠标点击，还支持**键盘热键（Hotkey）**：

- 每个 `RIP_BUTTON` 参数里都带有一个热键字符（如 `'A'` 或 `'\r'`）。
- 架构的输入模块需要拦截键盘 `WM_CHAR` / `WM_KEYDOWN` 事件，优先匹配当前屏幕激活按钮的热键列表；命中后模拟触发该按钮的按下动画与回传命令（注意：如果存在多个按钮，需处理焦点切换与高亮框绘制）。

* * *

5\. 全局生命周期与内存清理钩子

因为按钮和热区是动态生成的，如果不严格管理生命周期，切换页面后旧按钮的“幽灵热区”还会残留拦截鼠标点击：

- 必须在 `RIP_KILL_MOUSE_FIELDS`（`1K`）、`RIP_RESET_WINDOWS`（`w`）以及**加载新文件**时，强制清空所有热区与按钮列表；
- 如果按钮自带 `clearScreen` 标志，点击瞬间也要自动清空控件列表并重置画布。

* * *

架构演进建议（如何优雅预留）

哪怕你现在只做本地看图，在设计类结构时只需花 **10 分钟预留两个接口**，就能兼顾“极简启动”与“未来完整交互”：

1.  在 `RipEngine` 中保留 `std::vector<RipHotspot> hotspots;`（解析 `1M` 和 `1U` 时顺手把矩形和命令存进去，画图照常画）。
2.  暴露一个可选回调 `std::function<void(const std::string& hostCmd)> onCommandTriggered;`。
    - 纯看图模式下不绑定它，或者绑定到状态栏提示栏（让用户看艺术图时也能看到作者埋的隐藏按钮和热区提示，这是非常棒的鉴赏功能！）；
    - 未来一旦需要做联机客户端或本地多页面漫游，直接接入该回调即可，渲染核心零改动。

你更倾向于

**先按极简纯看图模式快速跑通**（顺带在调试模式高亮显示按钮热区），还是计划未来扩展成

**支持联机或本地多文件跳转的完整 RIP 浏览器**？

支持联机或本地多文件跳转的完整 RIP 浏览器

### AI 模式针对“支持联机或本地多文件跳转的完整 RIP 浏览器”的回复

如果你的目标是打造一个**既能本地漫游多文件菜单、又能随时接入 Telnet/SSH 联机的完整 RIP 浏览器（RIP Browser）**，那么从第一天起就需要 ==\[突显文字开始\] 采用**“前后端分离 + 统一 I/O 抽象”**的架构设计 \[突显文字结束\]== 。

这样无论是“从本地文件夹跳转 `.rip` 菜单”，还是“连接真实的远程 BBS 服务器”，底层渲染与交互引擎完全复用同一套代码。

* * *

一、 总体架构设计（4 层分层模型）

text

```
+-------------------------------------------------------------------+

|  4. 表现与窗口层 (Win32 / Direct2D / SDL2)                         |
|     - 640x350 近邻/CRT缩放显示 + 状态栏(显示悬停热区命令/波特率)     |
|     - 鼠标/键盘输入采集 -> 坐标反向映射 -> 转发给 InteractionEngine |
+-------------------------------------------------------------------+
                                 ^
                                 | (帧缓冲纹理 + 控件状态 + 音频/蜂鸣)
                                 v
+-------------------------------------------------------------------+

|  3. 双引擎核心会话层 (TerminalSession) —— 参照 ciolib 设计          |
|     +--------------------+     +-------------------------------+  |
|     | StreamMultiplexer  | --> | RipEngine (BGI光栅 + 控件树)   |  |
|     | (字节流路由分发器)   | --> | AnsiEngine (VT100 + TextWin)  |  |
|     +--------------------+     +-------------------------------+  |
|     - 统一 640x350 4-bit 索引色帧缓冲 & 共享 16 色 EGA 调色板       |
|     - 交互管理器 (Hotspot / 3D Button 状态机 / 文本宏展开)          |
+-------------------------------------------------------------------+
                                 ^
                                 | onBytesReceived() / sendHostCommand()
                                 v
+-------------------------------------------------------------------+

|  2. 传输后端抽象层 (ITransportBackend)                             |
|     +-------------------------+     +--------------------------+  |
|     | LocalBbsSimulator       |     | NetworkTransport         |  |
|     | (本地多文件目录/菜单路由)  |     | (WinSock2 Telnet / SSH)  |  |
|     +-------------------------+     +--------------------------+  |
+-------------------------------------------------------------------+
```

请谨慎使用此类代码。

* * *

二、 核心模块设计细节

1\. 传输后端抽象接口（`ITransportBackend`）

这是实现“本地多文件跳转”与“远程联机”无缝切换的关键抽象：

cpp

```
class ITransportBackend {
public:
    virtual ~ITransportBackend() = default;

    // 后端向浏览器推送字节流（模拟波特率定时投喂，或网络异步接收）
    std::function<void(const uint8_t* data, size_t len)> onDataReceived;

    // 浏览器向后端回传指令（用户点击按钮、按下热键、或终端响应 RIP_QUERY）
    virtual void sendCommand(const std::string& hostCmd) = 0;

    // 每帧驱动（用于本地波特率节流推流或非阻塞 Socket 轮询）
    virtual void poll(double deltaSeconds) = 0;
};
```

请谨慎使用此类代码。

2\. 本地多文件漫游引擎（`LocalBbsSimulator`）

当年 BBS 站长发布的 RIP 菜单包通常是一组关联文件（例如 `MAIN.RIP`、`FILES.RIP`、`GAMES.RIP`、`GOODBYE.RIP`）。`LocalBbsSimulator` 在本地模拟一个虚拟 BBS 主机：

- **指令路由映射（Menu Routing）**：
    - 维护一张路由表（可自动扫描同目录文件名，也支持外部 `ripbrowser.json` 映射配置）。
    - 当用户点击按钮触发 `sendCommand("F\r")` 时，模拟器清洗字符串（去除 `\r\n` 和前后空格得到 `"F"`），按以下优先级在当前目录查找目标文件：
        1.  查找配置文件中显式指定的映射（如 `"F": "FILEMENU.RIP"`）；
        2.  自动匹配同前缀文件（如 `F*.RIP`、`FILES.RIP`）；
        3.  若匹配成功，清空当前屏幕（或模拟 BBS 翻页），开始以设定波特率向 `TerminalSession` 流式推送新文件内容；
        4.  支持浏览器级别的 **“后退（Back）”历史栈**（记录访问过的 `.rip` 路径，按 `Backspace` 或鼠标侧键返回上一页，极大提升本地艺术包浏览体验）。

3\. 远程联机后端（`NetworkTransport`）

- 使用 Windows 原生 **WinSock2**（异步非阻塞 Socket 或独立网络线程 + 线程安全环形缓冲区 `RingBuffer`）。
- **Telnet IAC 协议剥离**：在将字节喂给 `StreamMultiplexer` 之前，过滤 Telnet 控制序列（`0xFF IAC` 协商，如 `WILL/DO BINARY`、`NAWS` 窗口大小通告、`TERMINAL-TYPE` 回复 `"RIPTERM"` 或 `"ANSI"`），避免 `0xFF` 控制字节污染 RIP Base-36 解码器。
    
- **自动响应终端能力查询（`RIP_QUERY` — `1$`）**：当远端 BBS 发送 `!|1$...` 探测客户端是否支持 RIPscrip 及版本号时，`RipEngine` 自动调用 `sendCommand("RIPSCRIP015400\r\n")`（参照 `rip.c` 标准应答格式），BBS 服务器收到后才会正式下发彩色 RIP 界面。

* * *

三、 完整交互控件与宏观指令（Macros）实现要点

要在浏览器中完整还原当年 RIP 交互体验，除了基础绘图，还需在 `RipEngine` 中补全这 3 个核心交互机制：

1\. 3D 立体按钮状态机（`RIP_BUTTON_STYLE` `1B` + `RIP_BUTTON` `1U`）

RIP 按钮不是简单的矩形框，它支持丰富的自定义样式（保存为全局 `ButtonStyle` 状态）：

- **视觉属性**：立体边框厚度（Bevel Size）、亮面色（Bright）、暗面色（Dark）、表面填充色（Surface）、文字色、下划线热键高亮色、内嵌 `.ICN` 图标、甚至自动根据文字居中/左对齐计算尺寸。
- **交互生命周期**：
    - 鼠标悬停（Hover）：可选在浏览器底部状态栏预览该按钮将发送的命令（例如：`[Hotkey: F] -> Send: "F\r"`）。
    - 鼠标按下（MouseDown）：在画布上将按钮边框亮暗面反转重绘，呈现物理“按下”效果。
    - 鼠标松开（MouseUp）：如果鼠标仍在按钮内，恢复凸起外观；若按钮设置了 `resetScreen` 标志则清屏，最后调用 `backend->sendCommand(btn.hostCommand)`。

2\. 宏变量展开（RIP Text Variables / Macros）

在高级 RIP 菜单中，按钮或 `RIP_TEXT_XY` 文本里经常包含 `$DATE$`、`$TIME$`、`$BAUD$`、`$COORDS$` 等动态宏变量（`rip.c` 中有完整的变量替换表）。

- 在浏览器中维护一个 `std::unordered_map<std::string, std::string> ripVars`，在渲染文本或发送 `hostCommand` 前执行一次 `$VAR$` 替换（例如点击带坐标回传的地图热区时，自动把 `$X$`、`$Y$` 替换为实际点击的坐标值发回给主机）。

3\. 文本窗口（`RIP_TEXT_WINDOW`）与双光标协调

在完整的 RIP 浏览器中，经常出现“上方是可点击的 RIP 图形按钮，下方是滚动的 ANSI 聊天/列表窗口”：

- **键盘输入分流**：当用户按下按键时，如果按键匹配某个激活按钮的**显式热键**，优先触发按钮；否则作为普通键盘输入直接透传给 `backend->sendCommand(keyStr)`，让用户在下方 ANSI 文本窗口正常输入账号密码或聊天文字。

* * *

四、 推荐的 C++ 工程目录结构

![ASCII diagram](data:image/svg+xml;base64,PHN2ZyBjbGFzcz0ibGlnaHQiIHhtbG5zPSJodHRwOi8vd3d3LnczLm9yZy8yMDAwL3N2ZyIgdmlld0JveD0iMCAwIDczMC45IDQ5MCIgd2lkdGg9IjczMC45IiBoZWlnaHQ9IjQ5MCIgaWQ9Im1iZTc0MmFfX3Jvb3QiIGRhdGEtZGlhZ3JhbS10eXBlPSJhc2NpaSI+CiAgPHN0eWxlIGRhdGEtbWVyY2F0LXN0eWxlPSJ1bml2ZXJzYWwiPi5tZXJjYXQgdGV4dHtmb250LWZhbWlseTonR29vZ2xlIFNhbnMnLFJvYm90byxBcmlhbCxzYW5zLXNlcmlmO2ZpbGw6dmFyKC0tbS10ZXh0KTtkb21pbmFudC1iYXNlbGluZTpjZW50cmFsfS5tZXJjYXQgLm0tZWRnZSAubS1wYXRoe2ZpbGw6bm9uZTtzdHJva2U6dmFyKC0tbS1saW5lKTtzdHJva2Utd2lkdGg6MS41cHh9Lm1lcmNhdCAubS1ub3RlIC5tLWxhYmVse2ZpbGw6dmFyKC0tbS1ub3RlLXRleHQpfS5tZXJjYXQgLnQtbGFiZWx7Zm9udC1zaXplOjEzcHg7Zm9udC13ZWlnaHQ6NTAwfTwvc3R5bGU+CiAgPHN0eWxlIGRhdGEtbWVyY2F0LXN0eWxlPSJ0aGVtZS1saWdodCI+I21iZTc0MmFfX3Jvb3R7LS1tLXRleHQ6IzFmMWYxZjstLW0tbGluZTojNTQ1NDU0Oy0tbS1ub3RlLXRleHQ6IzFmMWYxZn08L3N0eWxlPgogIDxzdHlsZSBkYXRhLW1lcmNhdC1zdHlsZT0idGhlbWUtZGFyayI+I21iZTc0MmFfX3Jvb3QuZGFya3stLW0tdGV4dDojZTNlM2UzOy0tbS1saW5lOiNiZmJmYmY7LS1tLW5vdGUtdGV4dDojZTNlM2UzfTwvc3R5bGU+CiAgPHN0eWxlIGRhdGEtbWVyY2F0LXN0eWxlPSJ0eXBlIj4jbWJlNzQyYV9fcm9vdCAuYnVzLWxpbmV7ZmlsbDpub25lO3N0cm9rZTp2YXIoLS1tLWxpbmUpO3N0cm9rZS13aWR0aDoxLjVweDtzdHJva2UtbGluZWNhcDpyb3VuZDtzdHJva2UtbGluZWpvaW46cm91bmR9I21iZTc0MmFfX3Jvb3QgLmFubm90YXRpb24tdGV4dHtmaWxsOnZhcigtLW0tdGV4dCk7Zm9udC1zaXplOjEzcHg7Zm9udC13ZWlnaHQ6NTAwO3doaXRlLXNwYWNlOnByZX08L3N0eWxlPgogIDxzdHlsZSBkYXRhLW1lcmNhdC1zdHlsZT0iZGlhZ3JhbSI+I21iZTc0MmFfX3Jvb3QgdGV4dHtmb250LWZhbWlseTpHb29nbGUgU2FucyBNb25vLCBSb2JvdG8gTW9ubywgbW9ub3NwYWNlfTwvc3R5bGU+CiAgPGcgY2xhc3M9Im1lcmNhdCBtZXJjYXQtYXNjaWkiPgogICAgPGcgY2xhc3M9Im0tZWRnZSIgaWQ9Im1iZTc0MmFfX2VkZ2VfX3B0X19hMV9fMCIgZGF0YS1yb2xlPSJjb25uZWN0b3IiPgogICAgICA8bGluZSB4MT0iMTkuMjUiIHkxPSI0NyIgeDI9IjM2LjI1IiB5Mj0iNDciIGNsYXNzPSJtLXBhdGggYnVzLWxpbmUiLz4KICAgIDwvZz4KICAgIDxnIGNsYXNzPSJtLWVkZ2UiIGlkPSJtYmU3NDJhX19lZGdlX19wdF9fYTJfXzAiIGRhdGEtcm9sZT0iY29ubmVjdG9yIj4KICAgICAgPGxpbmUgeDE9IjE5LjI1IiB5MT0iNjkiIHgyPSIzNi4yNSIgeTI9IjY5IiBjbGFzcz0ibS1wYXRoIGJ1cy1saW5lIi8+CiAgICA8L2c+CiAgICA8ZyBjbGFzcz0ibS1lZGdlIiBpZD0ibWJlNzQyYV9fZWRnZV9fcHRfX2EzX18wIiBkYXRhLXJvbGU9ImNvbm5lY3RvciI+CiAgICAgIDxsaW5lIHgxPSI1My4yNSIgeTE9IjkxIiB4Mj0iNzAuMjUiIHkyPSI5MSIgY2xhc3M9Im0tcGF0aCBidXMtbGluZSIvPgogICAgPC9nPgogICAgPGcgY2xhc3M9Im0tZWRnZSIgaWQ9Im1iZTc0MmFfX2VkZ2VfX3B0X19hNV9fMCIgZGF0YS1yb2xlPSJjb25uZWN0b3IiPgogICAgICA8bGluZSB4MT0iNTMuMjUiIHkxPSIxMTMiIHgyPSI3MC4yNSIgeTI9IjExMyIgY2xhc3M9Im0tcGF0aCBidXMtbGluZSIvPgogICAgPC9nPgogICAgPGcgY2xhc3M9Im0tZWRnZSIgaWQ9Im1iZTc0MmFfX2VkZ2VfX3B0X19hNl9fMCIgZGF0YS1yb2xlPSJjb25uZWN0b3IiPgogICAgICA8bGluZSB4MT0iODcuMjUiIHkxPSIxMzUiIHgyPSIxMDQuMjUiIHkyPSIxMzUiIGNsYXNzPSJtLXBhdGggYnVzLWxpbmUiLz4KICAgIDwvZz4KICAgIDxnIGNsYXNzPSJtLWVkZ2UiIGlkPSJtYmU3NDJhX19lZGdlX19wdF9fYThfXzAiIGRhdGEtcm9sZT0iY29ubmVjdG9yIj4KICAgICAgPGxpbmUgeDE9Ijg3LjI1IiB5MT0iMTU3IiB4Mj0iMTA0LjI1IiB5Mj0iMTU3IiBjbGFzcz0ibS1wYXRoIGJ1cy1saW5lIi8+CiAgICA8L2c+CiAgICA8ZyBjbGFzcz0ibS1lZGdlIiBpZD0ibWJlNzQyYV9fZWRnZV9fcHRfX2ExMF9fMCIgZGF0YS1yb2xlPSJjb25uZWN0b3IiPgogICAgICA8bGluZSB4MT0iODcuMjUiIHkxPSIxNzkiIHgyPSIxMDQuMjUiIHkyPSIxNzkiIGNsYXNzPSJtLXBhdGggYnVzLWxpbmUiLz4KICAgIDwvZz4KICAgIDxnIGNsYXNzPSJtLWVkZ2UiIGlkPSJtYmU3NDJhX19lZGdlX19wdF9fYTEyX18wIiBkYXRhLXJvbGU9ImNvbm5lY3RvciI+CiAgICAgIDxsaW5lIHgxPSI1My4yNSIgeTE9IjIwMSIgeDI9IjcwLjI1IiB5Mj0iMjAxIiBjbGFzcz0ibS1wYXRoIGJ1cy1saW5lIi8+CiAgICA8L2c+CiAgICA8ZyBjbGFzcz0ibS1lZGdlIiBpZD0ibWJlNzQyYV9fZWRnZV9fcHRfX2ExM19fMCIgZGF0YS1yb2xlPSJjb25uZWN0b3IiPgogICAgICA8bGluZSB4MT0iODcuMjUiIHkxPSIyMjMiIHgyPSIxMDQuMjUiIHkyPSIyMjMiIGNsYXNzPSJtLXBhdGggYnVzLWxpbmUiLz4KICAgIDwvZz4KICAgIDxnIGNsYXNzPSJtLWVkZ2UiIGlkPSJtYmU3NDJhX19lZGdlX19wdF9fYTE1X18wIiBkYXRhLXJvbGU9ImNvbm5lY3RvciI+CiAgICAgIDxsaW5lIHgxPSI4Ny4yNSIgeTE9IjI0NSIgeDI9IjEwNC4yNSIgeTI9IjI0NSIgY2xhc3M9Im0tcGF0aCBidXMtbGluZSIvPgogICAgPC9nPgogICAgPGcgY2xhc3M9Im0tZWRnZSIgaWQ9Im1iZTc0MmFfX2VkZ2VfX3B0X19hMTdfXzAiIGRhdGEtcm9sZT0iY29ubmVjdG9yIj4KICAgICAgPGxpbmUgeDE9Ijg3LjI1IiB5MT0iMjY3IiB4Mj0iMTA0LjI1IiB5Mj0iMjY3IiBjbGFzcz0ibS1wYXRoIGJ1cy1saW5lIi8+CiAgICA8L2c+CiAgICA8ZyBjbGFzcz0ibS1lZGdlIiBpZD0ibWJlNzQyYV9fZWRnZV9fcHRfX2EyMV9fMCIgZGF0YS1yb2xlPSJjb25uZWN0b3IiPgogICAgICA8bGluZSB4MT0iODcuMjUiIHkxPSIyODkiIHgyPSIxMDQuMjUiIHkyPSIyODkiIGNsYXNzPSJtLXBhdGggYnVzLWxpbmUiLz4KICAgIDwvZz4KICAgIDxnIGNsYXNzPSJtLWVkZ2UiIGlkPSJtYmU3NDJhX19lZGdlX19wdF9fYTI2X18wIiBkYXRhLXJvbGU9ImNvbm5lY3RvciI+CiAgICAgIDxsaW5lIHgxPSI4Ny4yNSIgeTE9IjMxMSIgeDI9IjEwNC4yNSIgeTI9IjMxMSIgY2xhc3M9Im0tcGF0aCBidXMtbGluZSIvPgogICAgPC9nPgogICAgPGcgY2xhc3M9Im0tZWRnZSIgaWQ9Im1iZTc0MmFfX2VkZ2VfX3B0X19hMzBfXzAiIGRhdGEtcm9sZT0iY29ubmVjdG9yIj4KICAgICAgPGxpbmUgeDE9IjUzLjI1IiB5MT0iMzMzIiB4Mj0iNzAuMjUiIHkyPSIzMzMiIGNsYXNzPSJtLXBhdGggYnVzLWxpbmUiLz4KICAgIDwvZz4KICAgIDxnIGNsYXNzPSJtLWVkZ2UiIGlkPSJtYmU3NDJhX19lZGdlX19wdF9fYTMxX18wIiBkYXRhLXJvbGU9ImNvbm5lY3RvciI+CiAgICAgIDxsaW5lIHgxPSI4Ny4yNSIgeTE9IjM1NSIgeDI9IjEwNC4yNSIgeTI9IjM1NSIgY2xhc3M9Im0tcGF0aCBidXMtbGluZSIvPgogICAgPC9nPgogICAgPGcgY2xhc3M9Im0tZWRnZSIgaWQ9Im1iZTc0MmFfX2VkZ2VfX3B0X19hMzZfXzAiIGRhdGEtcm9sZT0iY29ubmVjdG9yIj4KICAgICAgPGxpbmUgeDE9IjUzLjI1IiB5MT0iMzc3IiB4Mj0iNzAuMjUiIHkyPSIzNzciIGNsYXNzPSJtLXBhdGggYnVzLWxpbmUiLz4KICAgIDwvZz4KICAgIDxnIGNsYXNzPSJtLWVkZ2UiIGlkPSJtYmU3NDJhX19lZGdlX19wdF9fYTM3X18wIiBkYXRhLXJvbGU9ImNvbm5lY3RvciI+CiAgICAgIDxsaW5lIHgxPSI4Ny4yNSIgeTE9IjM5OSIgeDI9IjEwNC4yNSIgeTI9IjM5OSIgY2xhc3M9Im0tcGF0aCBidXMtbGluZSIvPgogICAgPC9nPgogICAgPGcgY2xhc3M9Im0tZWRnZSIgaWQ9Im1iZTc0MmFfX2VkZ2VfX3B0X19hMzhfXzAiIGRhdGEtcm9sZT0iY29ubmVjdG9yIj4KICAgICAgPGxpbmUgeDE9Ijg3LjI1IiB5MT0iNDIxIiB4Mj0iMTA0LjI1IiB5Mj0iNDIxIiBjbGFzcz0ibS1wYXRoIGJ1cy1saW5lIi8+CiAgICA8L2c+CiAgICA8ZyBjbGFzcz0ibS1lZGdlIiBpZD0ibWJlNzQyYV9fZWRnZV9fcHRfX2E0MV9fMCIgZGF0YS1yb2xlPSJjb25uZWN0b3IiPgogICAgICA8bGluZSB4MT0iMTkuMjUiIHkxPSI0NDMiIHgyPSIzNi4yNSIgeTI9IjQ0MyIgY2xhc3M9Im0tcGF0aCBidXMtbGluZSIvPgogICAgPC9nPgogICAgPGcgY2xhc3M9Im0tZWRnZSIgaWQ9Im1iZTc0MmFfX2VkZ2VfX3B0X19hNDJfXzAiIGRhdGEtcm9sZT0iY29ubmVjdG9yIj4KICAgICAgPGxpbmUgeDE9IjUzLjI1IiB5MT0iNDY1IiB4Mj0iNzAuMjUiIHkyPSI0NjUiIGNsYXNzPSJtLXBhdGggYnVzLWxpbmUiLz4KICAgIDwvZz4KICAgIDxnIGNsYXNzPSJtLWVkZ2UiIGlkPSJtYmU3NDJhX19lZGdlX19wdF9fcHRfXzAiIGRhdGEtcm9sZT0iY29ubmVjdG9yIj4KICAgICAgPGxpbmUgeDE9IjE5LjI1IiB5MT0iNDciIHgyPSIxOS4yNSIgeTI9IjQ0MyIgY2xhc3M9Im0tcGF0aCBidXMtbGluZSIvPgogICAgPC9nPgogICAgPGcgY2xhc3M9Im0tZWRnZSIgaWQ9Im1iZTc0MmFfX2VkZ2VfX3B0X19wdF9fMSIgZGF0YS1yb2xlPSJjb25uZWN0b3IiPgogICAgICA8bGluZSB4MT0iNTMuMjUiIHkxPSI5MSIgeDI9IjUzLjI1IiB5Mj0iMzc3IiBjbGFzcz0ibS1wYXRoIGJ1cy1saW5lIi8+CiAgICA8L2c+CiAgICA8ZyBjbGFzcz0ibS1lZGdlIiBpZD0ibWJlNzQyYV9fZWRnZV9fcHRfX3B0X18yIiBkYXRhLXJvbGU9ImNvbm5lY3RvciI+CiAgICAgIDxsaW5lIHgxPSI4Ny4yNSIgeTE9IjEzNSIgeDI9Ijg3LjI1IiB5Mj0iMTc5IiBjbGFzcz0ibS1wYXRoIGJ1cy1saW5lIi8+CiAgICA8L2c+CiAgICA8ZyBjbGFzcz0ibS1lZGdlIiBpZD0ibWJlNzQyYV9fZWRnZV9fcHRfX3B0X18zIiBkYXRhLXJvbGU9ImNvbm5lY3RvciI+CiAgICAgIDxsaW5lIHgxPSI4Ny4yNSIgeTE9IjIyMyIgeDI9Ijg3LjI1IiB5Mj0iMzExIiBjbGFzcz0ibS1wYXRoIGJ1cy1saW5lIi8+CiAgICA8L2c+CiAgICA8ZyBjbGFzcz0ibS1lZGdlIiBpZD0ibWJlNzQyYV9fZWRnZV9fcHRfX3B0X180IiBkYXRhLXJvbGU9ImNvbm5lY3RvciI+CiAgICAgIDxsaW5lIHgxPSI4Ny4yNSIgeTE9IjM5OSIgeDI9Ijg3LjI1IiB5Mj0iNDIxIiBjbGFzcz0ibS1wYXRoIGJ1cy1saW5lIi8+CiAgICA8L2c+CiAgICA8ZyBjbGFzcz0ibS1lZGdlIiBpZD0ibWJlNzQyYV9fZWRnZV9fYTdfX2E4X18wIiBkYXRhLXJvbGU9ImNvbm5lY3RvciI+CiAgICAgIDxsaW5lIHgxPSI0OTUuMjUiIHkxPSIxNDYiIHgyPSI0OTUuMjUiIHkyPSIxNjgiIGNsYXNzPSJtLXBhdGggYnVzLWxpbmUiLz4KICAgIDwvZz4KICAgIDxnIGNsYXNzPSJtLW5vZGUgbS1ub3RlIiBpZD0ibWJlNzQyYV9fbm90ZV9fYTAiIGRhdGEtcm9sZT0iYW5ub3RhdGlvbiI+CiAgICAgIDx0ZXh0IHg9IjE1IiB5PSIyNSIgY2xhc3M9Im0tbGFiZWwgdC1sYWJlbCBhbm5vdGF0aW9uLXRleHQiIHRleHQtYW5jaG9yPSJzdGFydCI+UmlwQnJvd3Nlci88L3RleHQ+CiAgICA8L2c+CiAgICA8ZyBjbGFzcz0ibS1ub2RlIG0tbm90ZSIgaWQ9Im1iZTc0MmFfX25vdGVfX2ExIiBkYXRhLXJvbGU9ImFubm90YXRpb24iPgogICAgICA8dGV4dCB4PSI0OSIgeT0iNDciIGNsYXNzPSJtLWxhYmVsIHQtbGFiZWwgYW5ub3RhdGlvbi10ZXh0IiB0ZXh0LWFuY2hvcj0ic3RhcnQiPkNNYWtlTGlzdHMudHh0PC90ZXh0PgogICAgPC9nPgogICAgPGcgY2xhc3M9Im0tbm9kZSBtLW5vdGUiIGlkPSJtYmU3NDJhX19ub3RlX19hMiIgZGF0YS1yb2xlPSJhbm5vdGF0aW9uIj4KICAgICAgPHRleHQgeD0iNDkiIHk9IjY5IiBjbGFzcz0ibS1sYWJlbCB0LWxhYmVsIGFubm90YXRpb24tdGV4dCIgdGV4dC1hbmNob3I9InN0YXJ0Ij5zcmMvPC90ZXh0PgogICAgPC9nPgogICAgPGcgY2xhc3M9Im0tbm9kZSBtLW5vdGUiIGlkPSJtYmU3NDJhX19ub3RlX19hMyIgZGF0YS1yb2xlPSJhbm5vdGF0aW9uIj4KICAgICAgPHRleHQgeD0iODMiIHk9IjkxIiBjbGFzcz0ibS1sYWJlbCB0LWxhYmVsIGFubm90YXRpb24tdGV4dCIgdGV4dC1hbmNob3I9InN0YXJ0Ij5tYWluLmNwcDwvdGV4dD4KICAgIDwvZz4KICAgIDxnIGNsYXNzPSJtLW5vZGUgbS1ub3RlIiBpZD0ibWJlNzQyYV9fbm90ZV9fYTQiIGRhdGEtcm9sZT0iYW5ub3RhdGlvbiI+CiAgICAgIDx0ZXh0IHg9IjMyMSIgeT0iOTEiIGNsYXNzPSJtLWxhYmVsIHQtbGFiZWwgYW5ub3RhdGlvbi10ZXh0IiB0ZXh0LWFuY2hvcj0ic3RhcnQiPiMgV2luMzIg56qX5Y+j5raI5oGv5b6q546vIOOAgeaLluaLvSDjgIHoj5zljZXmoI8g44CBQ1JU57yp5pS+5riy5p+TPC90ZXh0PgogICAgPC9nPgogICAgPGcgY2xhc3M9Im0tbm9kZSBtLW5vdGUiIGlkPSJtYmU3NDJhX19ub3RlX19hNSIgZGF0YS1yb2xlPSJhbm5vdGF0aW9uIj4KICAgICAgPHRleHQgeD0iODMiIHk9IjExMyIgY2xhc3M9Im0tbGFiZWwgdC1sYWJlbCBhbm5vdGF0aW9uLXRleHQiIHRleHQtYW5jaG9yPSJzdGFydCI+Y29yZS88L3RleHQ+CiAgICA8L2c+CiAgICA8ZyBjbGFzcz0ibS1ub2RlIG0tbm90ZSIgaWQ9Im1iZTc0MmFfX25vdGVfX2E2IiBkYXRhLXJvbGU9ImFubm90YXRpb24iPgogICAgICA8dGV4dCB4PSIxMTciIHk9IjEzNSIgY2xhc3M9Im0tbGFiZWwgdC1sYWJlbCBhbm5vdGF0aW9uLXRleHQiIHRleHQtYW5jaG9yPSJzdGFydCI+VGVybWluYWxTZXNzaW9uLmgvLmNwcDwvdGV4dD4KICAgIDwvZz4KICAgIDxnIGNsYXNzPSJtLW5vZGUgbS1ub3RlIiBpZD0ibWJlNzQyYV9fbm90ZV9fYTciIGRhdGEtcm9sZT0iYW5ub3RhdGlvbiI+CiAgICAgIDx0ZXh0IHg9IjMyMSIgeT0iMTM1IiBjbGFzcz0ibS1sYWJlbCB0LWxhYmVsIGFubm90YXRpb24tdGV4dCIgdGV4dC1hbmNob3I9InN0YXJ0Ij4jIOWPjOW8leaTjuWNj+iwg+WZqCDjgIE2NDB4MzUw5bin57yT5YayIOOAgeWOhuWPsuagiOeuoeeQhjwvdGV4dD4KICAgIDwvZz4KICAgIDxnIGNsYXNzPSJtLW5vZGUgbS1ub3RlIiBpZD0ibWJlNzQyYV9fbm90ZV9fYTgiIGRhdGEtcm9sZT0iYW5ub3RhdGlvbiI+CiAgICAgIDx0ZXh0IHg9IjExNyIgeT0iMTU3IiBjbGFzcz0ibS1sYWJlbCB0LWxhYmVsIGFubm90YXRpb24tdGV4dCIgdGV4dC1hbmNob3I9InN0YXJ0Ij5TdHJlYW1NdWx0aXBsZXhlci5oLy5jcHAjIOihjOmmliAvRVND6Kem5Y+R5qOA5rWLIOOAgSE8L3RleHQ+CiAgICA8L2c+CiAgICA8ZyBjbGFzcz0ibS1ub2RlIG0tbm90ZSIgaWQ9Im1iZTc0MmFfX25vdGVfX2E5IiBkYXRhLXJvbGU9ImFubm90YXRpb24iPgogICAgICA8dGV4dCB4PSI1MDgiIHk9IjE1NyIgY2xhc3M9Im0tbGFiZWwgdC1sYWJlbCBhbm5vdGF0aW9uLXRleHQiIHRleHQtYW5jaG9yPSJzdGFydCI+5ouG5YyFIOOAgee7reihjOespuS4jiBTQVVDReaIquaWrTwvdGV4dD4KICAgIDwvZz4KICAgIDxnIGNsYXNzPSJtLW5vZGUgbS1ub3RlIiBpZD0ibWJlNzQyYV9fbm90ZV9fYTEwIiBkYXRhLXJvbGU9ImFubm90YXRpb24iPgogICAgICA8dGV4dCB4PSIxMTciIHk9IjE3OSIgY2xhc3M9Im0tbGFiZWwgdC1sYWJlbCBhbm5vdGF0aW9uLXRleHQiIHRleHQtYW5jaG9yPSJzdGFydCI+SVRyYW5zcG9ydEJhY2tlbmQuaDwvdGV4dD4KICAgIDwvZz4KICAgIDxnIGNsYXNzPSJtLW5vZGUgbS1ub3RlIiBpZD0ibWJlNzQyYV9fbm90ZV9fYTExIiBkYXRhLXJvbGU9ImFubm90YXRpb24iPgogICAgICA8dGV4dCB4PSIzMjEiIHk9IjE3OSIgY2xhc3M9Im0tbGFiZWwgdC1sYWJlbCBhbm5vdGF0aW9uLXRleHQiIHRleHQtYW5jaG9yPSJzdGFydCI+IyDkvKDovpPlkI7nq6/nu5/kuIDmir3osaHmjqXlj6M8L3RleHQ+CiAgICA8L2c+CiAgICA8ZyBjbGFzcz0ibS1ub2RlIG0tbm90ZSIgaWQ9Im1iZTc0MmFfX25vdGVfX2ExMiIgZGF0YS1yb2xlPSJhbm5vdGF0aW9uIj4KICAgICAgPHRleHQgeD0iODMiIHk9IjIwMSIgY2xhc3M9Im0tbGFiZWwgdC1sYWJlbCBhbm5vdGF0aW9uLXRleHQiIHRleHQtYW5jaG9yPSJzdGFydCI+cmlwLzwvdGV4dD4KICAgIDwvZz4KICAgIDxnIGNsYXNzPSJtLW5vZGUgbS1ub3RlIiBpZD0ibWJlNzQyYV9fbm90ZV9fYTEzIiBkYXRhLXJvbGU9ImFubm90YXRpb24iPgogICAgICA8dGV4dCB4PSIxMTciIHk9IjIyMyIgY2xhc3M9Im0tbGFiZWwgdC1sYWJlbCBhbm5vdGF0aW9uLXRleHQiIHRleHQtYW5jaG9yPSJzdGFydCI+UmlwRW5naW5lLmgvLmNwcDwvdGV4dD4KICAgIDwvZz4KICAgIDxnIGNsYXNzPSJtLW5vZGUgbS1ub3RlIiBpZD0ibWJlNzQyYV9fbm90ZV9fYTE0IiBkYXRhLXJvbGU9ImFubm90YXRpb24iPgogICAgICA8dGV4dCB4PSIzMjEiIHk9IjIyMyIgY2xhc3M9Im0tbGFiZWwgdC1sYWJlbCBhbm5vdGF0aW9uLXRleHQiIHRleHQtYW5jaG9yPSJzdGFydCI+IyBSSVB2MS92MiDmjIfku6TliIblj5Eg44CB54q25oCB5py6IOOAgeWuj+WPmOmHj+abv+aNojwvdGV4dD4KICAgIDwvZz4KICAgIDxnIGNsYXNzPSJtLW5vZGUgbS1ub3RlIiBpZD0ibWJlNzQyYV9fbm90ZV9fYTE1IiBkYXRhLXJvbGU9ImFubm90YXRpb24iPgogICAgICA8dGV4dCB4PSIxMTciIHk9IjI0NSIgY2xhc3M9Im0tbGFiZWwgdC1sYWJlbCBhbm5vdGF0aW9uLXRleHQiIHRleHQtYW5jaG9yPSJzdGFydCI+QmdpUmFzdGVyaXplci5oLy5jcHA8L3RleHQ+CiAgICA8L2c+CiAgICA8ZyBjbGFzcz0ibS1ub2RlIG0tbm90ZSIgaWQ9Im1iZTc0MmFfX25vdGVfX2ExNiIgZGF0YS1yb2xlPSJhbm5vdGF0aW9uIj4KICAgICAgPHRleHQgeD0iMzIxIiB5PSIyNDUiIGNsYXNzPSJtLWxhYmVsIHQtbGFiZWwgYW5ub3RhdGlvbi10ZXh0IiB0ZXh0LWFuY2hvcj0ic3RhcnQiPiMg55u057q/IOOAgeakreWchuW8pyDjgIHlpJrovrnlvaIg44CB6L6555WMIEZsb29kRmlsbOOAgTh4OOagt+W8jzwvdGV4dD4KICAgIDwvZz4KICAgIDxnIGNsYXNzPSJtLW5vZGUgbS1ub3RlIiBpZD0ibWJlNzQyYV9fbm90ZV9fYTE3IiBkYXRhLXJvbGU9ImFubm90YXRpb24iPgogICAgICA8dGV4dCB4PSIxMTciIHk9IjI2NyIgY2xhc3M9Im0tbGFiZWwgdC1sYWJlbCBhbm5vdGF0aW9uLXRleHQiIHRleHQtYW5jaG9yPSJzdGFydCI+QmdpRm9udC5oLy5jcHA8L3RleHQ+CiAgICA8L2c+CiAgICA8ZyBjbGFzcz0ibS1ub2RlIG0tbm90ZSIgaWQ9Im1iZTc0MmFfX25vdGVfX2ExOCIgZGF0YS1yb2xlPSJhbm5vdGF0aW9uIj4KICAgICAgPHRleHQgeD0iMzIxIiB5PSIyNjciIGNsYXNzPSJtLWxhYmVsIHQtbGFiZWwgYW5ub3RhdGlvbi10ZXh0IiB0ZXh0LWFuY2hvcj0ic3RhcnQiPiMg5YaF5bWMPC90ZXh0PgogICAgPC9nPgogICAgPGcgY2xhc3M9Im0tbm9kZSBtLW5vdGUiIGlkPSJtYmU3NDJhX19ub3RlX19hMTkiIGRhdGEtcm9sZT0iYW5ub3RhdGlvbiI+CiAgICAgIDx0ZXh0IHg9IjM4MC41IiB5PSIyNjciIGNsYXNzPSJtLWxhYmVsIHQtbGFiZWwgYW5ub3RhdGlvbi10ZXh0IiB0ZXh0LWFuY2hvcj0ic3RhcnQiPi5DSFIg55+i6YeP5a2X5L2T5LiOPC90ZXh0PgogICAgPC9nPgogICAgPGcgY2xhc3M9Im0tbm9kZSBtLW5vdGUiIGlkPSJtYmU3NDJhX19ub3RlX19hMjAiIGRhdGEtcm9sZT0iYW5ub3RhdGlvbiI+CiAgICAgIDx0ZXh0IHg9IjUxNi41IiB5PSIyNjciIGNsYXNzPSJtLWxhYmVsIHQtbGFiZWwgYW5ub3RhdGlvbi10ZXh0IiB0ZXh0LWFuY2hvcj0ic3RhcnQiPkNQNDM3IOeCuemYteWtl+S9k+a4suafkzwvdGV4dD4KICAgIDwvZz4KICAgIDxnIGNsYXNzPSJtLW5vZGUgbS1ub3RlIiBpZD0ibWJlNzQyYV9fbm90ZV9fYTIxIiBkYXRhLXJvbGU9ImFubm90YXRpb24iPgogICAgICA8dGV4dCB4PSIxMTciIHk9IjI4OSIgY2xhc3M9Im0tbGFiZWwgdC1sYWJlbCBhbm5vdGF0aW9uLXRleHQiIHRleHQtYW5jaG9yPSJzdGFydCI+UmlwQml0bWFwLmgvLmNwcDwvdGV4dD4KICAgIDwvZz4KICAgIDxnIGNsYXNzPSJtLW5vZGUgbS1ub3RlIiBpZD0ibWJlNzQyYV9fbm90ZV9fYTIyIiBkYXRhLXJvbGU9ImFubm90YXRpb24iPgogICAgICA8dGV4dCB4PSIzMjEiIHk9IjI4OSIgY2xhc3M9Im0tbGFiZWwgdC1sYWJlbCBhbm5vdGF0aW9uLXRleHQiIHRleHQtYW5jaG9yPSJzdGFydCI+IyDnprvlsY/liarotLTmnb88L3RleHQ+CiAgICA8L2c+CiAgICA8ZyBjbGFzcz0ibS1ub2RlIG0tbm90ZSIgaWQ9Im1iZTc0MmFfX25vdGVfX2EyMyIgZGF0YS1yb2xlPSJhbm5vdGF0aW9uIj4KICAgICAgPHRleHQgeD0iNDMxLjUiIHk9IjI4OSIgY2xhc3M9Im0tbGFiZWwgdC1sYWJlbCBhbm5vdGF0aW9uLXRleHQiIHRleHQtYW5jaG9yPSJzdGFydCI+KDFDLzFQKSDkuI48L3RleHQ+CiAgICA8L2c+CiAgICA8ZyBjbGFzcz0ibS1ub2RlIG0tbm90ZSIgaWQ9Im1iZTc0MmFfX25vdGVfX2EyNCIgZGF0YS1yb2xlPSJhbm5vdGF0aW9uIj4KICAgICAgPHRleHQgeD0iNTI1IiB5PSIyODkiIGNsYXNzPSJtLWxhYmVsIHQtbGFiZWwgYW5ub3RhdGlvbi10ZXh0IiB0ZXh0LWFuY2hvcj0ic3RhcnQiPi5JQ04g5L2N5bmz6Z2i5Yqg6L29PC90ZXh0PgogICAgPC9nPgogICAgPGcgY2xhc3M9Im0tbm9kZSBtLW5vdGUiIGlkPSJtYmU3NDJhX19ub3RlX19hMjUiIGRhdGEtcm9sZT0iYW5ub3RhdGlvbiI+CiAgICAgIDx0ZXh0IHg9IjY2MSIgeT0iMjg5IiBjbGFzcz0ibS1sYWJlbCB0LWxhYmVsIGFubm90YXRpb24tdGV4dCIgdGV4dC1hbmNob3I9InN0YXJ0Ij4oMUkpPC90ZXh0PgogICAgPC9nPgogICAgPGcgY2xhc3M9Im0tbm9kZSBtLW5vdGUiIGlkPSJtYmU3NDJhX19ub3RlX19hMjYiIGRhdGEtcm9sZT0iYW5ub3RhdGlvbiI+CiAgICAgIDx0ZXh0IHg9IjExNyIgeT0iMzExIiBjbGFzcz0ibS1sYWJlbCB0LWxhYmVsIGFubm90YXRpb24tdGV4dCIgdGV4dC1hbmNob3I9InN0YXJ0Ij5SaXBXaWRnZXRzLmgvLmNwcDwvdGV4dD4KICAgIDwvZz4KICAgIDxnIGNsYXNzPSJtLW5vZGUgbS1ub3RlIiBpZD0ibWJlNzQyYV9fbm90ZV9fYTI3IiBkYXRhLXJvbGU9ImFubm90YXRpb24iPgogICAgICA8dGV4dCB4PSIzMjEiIHk9IjMxMSIgY2xhc3M9Im0tbGFiZWwgdC1sYWJlbCBhbm5vdGF0aW9uLXRleHQiIHRleHQtYW5jaG9yPSJzdGFydCI+IyDpvKDmoIfng63ljLo8L3RleHQ+CiAgICA8L2c+CiAgICA8ZyBjbGFzcz0ibS1ub2RlIG0tbm90ZSIgaWQ9Im1iZTc0MmFfX25vdGVfX2EyOCIgZGF0YS1yb2xlPSJhbm5vdGF0aW9uIj4KICAgICAgPHRleHQgeD0iNDE0LjUiIHk9IjMxMSIgY2xhc3M9Im0tbGFiZWwgdC1sYWJlbCBhbm5vdGF0aW9uLXRleHQiIHRleHQtYW5jaG9yPSJzdGFydCI+KDFNKeOAgTNE5oyJ6ZKu5qC35byP5LiO57uY5Yi2PC90ZXh0PgogICAgPC9nPgogICAgPGcgY2xhc3M9Im0tbm9kZSBtLW5vdGUiIGlkPSJtYmU3NDJhX19ub3RlX19hMjkiIGRhdGEtcm9sZT0iYW5ub3RhdGlvbiI+CiAgICAgIDx0ZXh0IHg9IjYwMS41IiB5PSIzMTEiIGNsYXNzPSJtLWxhYmVsIHQtbGFiZWwgYW5ub3RhdGlvbi10ZXh0IiB0ZXh0LWFuY2hvcj0ic3RhcnQiPigxQi8xVSnjgIHlkb3kuK3mo4DmtYs8L3RleHQ+CiAgICA8L2c+CiAgICA8ZyBjbGFzcz0ibS1ub2RlIG0tbm90ZSIgaWQ9Im1iZTc0MmFfX25vdGVfX2EzMCIgZGF0YS1yb2xlPSJhbm5vdGF0aW9uIj4KICAgICAgPHRleHQgeD0iODMiIHk9IjMzMyIgY2xhc3M9Im0tbGFiZWwgdC1sYWJlbCBhbm5vdGF0aW9uLXRleHQiIHRleHQtYW5jaG9yPSJzdGFydCI+YW5zaS88L3RleHQ+CiAgICA8L2c+CiAgICA8ZyBjbGFzcz0ibS1ub2RlIG0tbm90ZSIgaWQ9Im1iZTc0MmFfX25vdGVfX2EzMSIgZGF0YS1yb2xlPSJhbm5vdGF0aW9uIj4KICAgICAgPHRleHQgeD0iMTE3IiB5PSIzNTUiIGNsYXNzPSJtLWxhYmVsIHQtbGFiZWwgYW5ub3RhdGlvbi10ZXh0IiB0ZXh0LWFuY2hvcj0ic3RhcnQiPkFuc2lFbmdpbmUuaC8uY3BwPC90ZXh0PgogICAgPC9nPgogICAgPGcgY2xhc3M9Im0tbm9kZSBtLW5vdGUiIGlkPSJtYmU3NDJhX19ub3RlX19hMzIiIGRhdGEtcm9sZT0iYW5ub3RhdGlvbiI+CiAgICAgIDx0ZXh0IHg9IjMyMSIgeT0iMzU1IiBjbGFzcz0ibS1sYWJlbCB0LWxhYmVsIGFubm90YXRpb24tdGV4dCIgdGV4dC1hbmNob3I9InN0YXJ0Ij4jIOeOsOaciTwvdGV4dD4KICAgIDwvZz4KICAgIDxnIGNsYXNzPSJtLW5vZGUgbS1ub3RlIiBpZD0ibWJlNzQyYV9fbm90ZV9fYTMzIiBkYXRhLXJvbGU9ImFubm90YXRpb24iPgogICAgICA8dGV4dCB4PSIzODAuNSIgeT0iMzU1IiBjbGFzcz0ibS1sYWJlbCB0LWxhYmVsIGFubm90YXRpb24tdGV4dCIgdGV4dC1hbmNob3I9InN0YXJ0Ij5WVDEwMC9BTlNJIOino+aekOWZqDwvdGV4dD4KICAgIDwvZz4KICAgIDxnIGNsYXNzPSJtLW5vZGUgbS1ub3RlIiBpZD0ibWJlNzQyYV9fbm90ZV9fYTM0IiBkYXRhLXJvbGU9ImFubm90YXRpb24iPgogICAgICA8dGV4dCB4PSI1MzMuNSIgeT0iMzU1IiBjbGFzcz0ibS1sYWJlbCB0LWxhYmVsIGFubm90YXRpb24tdGV4dCIgdGV4dC1hbmNob3I9InN0YXJ0Ij4o6YCC6YWNPC90ZXh0PgogICAgPC9nPgogICAgPGcgY2xhc3M9Im0tbm9kZSBtLW5vdGUiIGlkPSJtYmU3NDJhX19ub3RlX19hMzUiIGRhdGEtcm9sZT0iYW5ub3RhdGlvbiI+CiAgICAgIDx0ZXh0IHg9IjU4NC41IiB5PSIzNTUiIGNsYXNzPSJtLWxhYmVsIHQtbGFiZWwgYW5ub3RhdGlvbi10ZXh0IiB0ZXh0LWFuY2hvcj0ic3RhcnQiPlRleHRXaW5kb3cg6L6555WMICk8L3RleHQ+CiAgICA8L2c+CiAgICA8ZyBjbGFzcz0ibS1ub2RlIG0tbm90ZSIgaWQ9Im1iZTc0MmFfX25vdGVfX2EzNiIgZGF0YS1yb2xlPSJhbm5vdGF0aW9uIj4KICAgICAgPHRleHQgeD0iODMiIHk9IjM3NyIgY2xhc3M9Im0tbGFiZWwgdC1sYWJlbCBhbm5vdGF0aW9uLXRleHQiIHRleHQtYW5jaG9yPSJzdGFydCI+YmFja2VuZC88L3RleHQ+CiAgICA8L2c+CiAgICA8ZyBjbGFzcz0ibS1ub2RlIG0tbm90ZSIgaWQ9Im1iZTc0MmFfX25vdGVfX2EzNyIgZGF0YS1yb2xlPSJhbm5vdGF0aW9uIj4KICAgICAgPHRleHQgeD0iMTE3IiB5PSIzOTkiIGNsYXNzPSJtLWxhYmVsIHQtbGFiZWwgYW5ub3RhdGlvbi10ZXh0IiB0ZXh0LWFuY2hvcj0ic3RhcnQiPkxvY2FsQmJzU2ltdWxhdG9yLmgvLmNwcCMg5pys5Zyw5aSa5paH5Lu26I+c5Y2V6Lez6L2sIOOAgeazoueJueeOh+a1geaOpyDjgIHnm67lvZXng63ljLrljLnphY08L3RleHQ+CiAgICA8L2c+CiAgICA8ZyBjbGFzcz0ibS1ub2RlIG0tbm90ZSIgaWQ9Im1iZTc0MmFfX25vdGVfX2EzOCIgZGF0YS1yb2xlPSJhbm5vdGF0aW9uIj4KICAgICAgPHRleHQgeD0iMTE3IiB5PSI0MjEiIGNsYXNzPSJtLWxhYmVsIHQtbGFiZWwgYW5ub3RhdGlvbi10ZXh0IiB0ZXh0LWFuY2hvcj0ic3RhcnQiPlRlbG5ldFRyYW5zcG9ydC5oLy5jcHA8L3RleHQ+CiAgICA8L2c+CiAgICA8ZyBjbGFzcz0ibS1ub2RlIG0tbm90ZSIgaWQ9Im1iZTc0MmFfX25vdGVfX2EzOSIgZGF0YS1yb2xlPSJhbm5vdGF0aW9uIj4KICAgICAgPHRleHQgeD0iMzIxIiB5PSI0MjEiIGNsYXNzPSJtLWxhYmVsIHQtbGFiZWwgYW5ub3RhdGlvbi10ZXh0IiB0ZXh0LWFuY2hvcj0ic3RhcnQiPiMgV2luU29jazIgVGVsbmV0IOWuouaIt+err+S4jjwvdGV4dD4KICAgIDwvZz4KICAgIDxnIGNsYXNzPSJtLW5vZGUgbS1ub3RlIiBpZD0ibWJlNzQyYV9fbm90ZV9fYTQwIiBkYXRhLXJvbGU9ImFubm90YXRpb24iPgogICAgICA8dGV4dCB4PSI1NTAuNSIgeT0iNDIxIiBjbGFzcz0ibS1sYWJlbCB0LWxhYmVsIGFubm90YXRpb24tdGV4dCIgdGV4dC1hbmNob3I9InN0YXJ0Ij5JQUMg5Y2P5ZWG6L+H5rukPC90ZXh0PgogICAgPC9nPgogICAgPGcgY2xhc3M9Im0tbm9kZSBtLW5vdGUiIGlkPSJtYmU3NDJhX19ub3RlX19hNDEiIGRhdGEtcm9sZT0iYW5ub3RhdGlvbiI+CiAgICAgIDx0ZXh0IHg9IjQ5IiB5PSI0NDMiIGNsYXNzPSJtLWxhYmVsIHQtbGFiZWwgYW5ub3RhdGlvbi10ZXh0IiB0ZXh0LWFuY2hvcj0ic3RhcnQiPmFzc2V0cy88L3RleHQ+CiAgICA8L2c+CiAgICA8ZyBjbGFzcz0ibS1ub2RlIG0tbm90ZSIgaWQ9Im1iZTc0MmFfX25vdGVfX2E0MiIgZGF0YS1yb2xlPSJhbm5vdGF0aW9uIj4KICAgICAgPHRleHQgeD0iODMiIHk9IjQ2NSIgY2xhc3M9Im0tbGFiZWwgdC1sYWJlbCBhbm5vdGF0aW9uLXRleHQiIHRleHQtYW5jaG9yPSJzdGFydCI+ZW1iZWRkZWRfZm9udHMuaDwvdGV4dD4KICAgIDwvZz4KICAgIDxnIGNsYXNzPSJtLW5vZGUgbS1ub3RlIiBpZD0ibWJlNzQyYV9fbm90ZV9fYTQzIiBkYXRhLXJvbGU9ImFubm90YXRpb24iPgogICAgICA8dGV4dCB4PSIzMjEiIHk9IjQ2NSIgY2xhc3M9Im0tbGFiZWwgdC1sYWJlbCBhbm5vdGF0aW9uLXRleHQiIHRleHQtYW5jaG9yPSJzdGFydCI+IyDpooTnvJbor5HlhoXltYznmoTlvIDmupA8L3RleHQ+CiAgICA8L2c+CiAgICA8ZyBjbGFzcz0ibS1ub2RlIG0tbm90ZSIgaWQ9Im1iZTc0MmFfX25vdGVfX2E0NCIgZGF0YS1yb2xlPSJhbm5vdGF0aW9uIj4KICAgICAgPHRleHQgeD0iNDgyLjUiIHk9IjQ2NSIgY2xhc3M9Im0tbGFiZWwgdC1sYWJlbCBhbm5vdGF0aW9uLXRleHQiIHRleHQtYW5jaG9yPSJzdGFydCI+QkdJIC5DSFIg5a2X5L2T5bi46YeP5pWw57uEPC90ZXh0PgogICAgPC9nPgogIDwvZz4KPC9zdmc+Cg==)

这套架构已经完整覆盖了从底层像素光栅化到上层本地/联机浏览器交互的所有环节。你希望接下来先深入哪一块的代码实现？

**`RipWidgets`（3D 按钮立体倒角绘制算法 + 鼠标命中检测与热键分发）**

**`LocalBbsSimulator`（本地多 `.rip` 文件跳转路由与历史前进/后退栈）**

**完整的多文件基础框架代码**（可直接用 CMake / Visual Studio 编译启动）

我的意思是预留一些简单互动接口，但是还是快速简单实现查看

### AI 模式针对“我的意思是预留一些简单互动接口，但是还是快速简单实现查看”的回复

明白你的意图了：**重心依然是快速、简单地把本地查看器跑通，但引擎内部干净地预留出轻量级的互动接口**——这样第一版不仅能看图、看波特率动画，还能顺手高亮查看按钮热区、点击打印触发指令，未来要接多文件跳转或联机时也无需推倒重来。

用**“极简核心 + 2 个轻量钩子”**的设计模式即可做到几乎零额外负担：

* * *

1\. 引擎内部只需增加的 30 行交互数据结构

在 `RipEngine` 内部，解析 `RIP_MOUSE`（`1M`）和 `RIP_BUTTON`（`1U`）时，除了正常画图外，顺手把热区坐标和回调命令存进一个轻量 `std::vector` 中：

cpp

```
struct RipHotspot {
    int x0, y0, x1, y1;      // 640x350 坐标系下的点击区域
    char hotkey = 0;         // 快捷键 (0 表示无)
    bool clearScreen = false;// 点击后是否清屏
    std::string hostCommand; // 触发时回传的指令字符串 (如 "F\r")
};

class RipEngine {
public:
    // --- 预留的互动状态与回调接口 ---
    std::vector<RipHotspot> hotspots;
    std::function<void(const std::string& cmd)> onActionTriggered; // 唯一对外的交互钩子

    // 清屏或加载新文件时顺手清空热区
    void clearHotspots() { hotspots.clear(); }

    // 窗口层在鼠标左键点击时调用 (已转换为 640x350 坐标)
    bool handleMouseClick(int ripX, int ripY) {
        // 倒序遍历，后画的控件优先命中
        for (int i = (int)hotspots.size() - 1; i >= 0; --i) {
            const auto& h = hotspots[i];
            if (ripX >= h.x0 && ripX <= h.x1 && ripY >= h.y0 && ripY <= h.y1) {
                if (h.clearScreen) {
                    reset(); // 清屏并清空旧热区
                }
                if (onActionTriggered) {
                    onActionTriggered(h.hostCommand);
                }
                return true;
            }
        }
        return false;
    }

    // 窗口层在按下键盘字符时调用
    bool handleKeyPress(char ch) {
        char upper = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
        for (const auto& h : hotspots) {
            if (h.hotkey != 0 && std::toupper(static_cast<unsigned char>(h.hotkey)) == upper) {
                if (h.clearScreen) reset();
                if (onActionTriggered) onActionTriggered(h.hostCommand);
                return true;
            }
        }
        return false;
    }

    // 鉴赏/调试辅助：在画面上用亮色虚线框标出所有隐藏热区（一键切换）
    void renderDebugHotspots(uint32_t* rgbaBuffer) {
        for (const auto& h : hotspots) {
            for (int x = h.x0; x <= h.x1; ++x) {
                if ((x & 3) < 2) { // 虚线效果
                    if (h.y0 >= 0 && h.y0 < 350 && x >= 0 && x < 640) rgbaBuffer[h.y0 * 640 + x] = 0x00FF00;
                    if (h.y1 >= 0 && h.y1 < 350 && x >= 0 && x < 640) rgbaBuffer[h.y1 * 640 + x] = 0x00FF00;
                }
            }
            for (int y = h.y0; y <= h.y1; ++y) {
                if ((y & 3) < 2) {
                    if (y >= 0 && y < 350 && h.x0 >= 0 && h.x0 < 640) rgbaBuffer[y * 640 + h.x0] = 0x00FF00;
                    if (y >= 0 && y < 350 && h.x1 >= 0 && h.x1 < 640) rgbaBuffer[y * 640 + h.x1] = 0x00FF00;
                }
            }
        }
    }
};
```

请谨慎使用此类代码。

* * *

2\. 第一版查看器的零负担接入方式

有了上面这几十行代码，你在编写快速查看器时只需在窗口层做两件极简单的事：

1.  **绑定默认日志/标题栏提示**：
    
    cpp
    
    ```
    g_rip.onActionTriggered = [&](https://www.google.com/const std::string& cmd) {
        // 第一版直接在窗口标题栏显示触发的命令，方便鉴赏和调试
        std::wstring info = L"RIP Viewer - Triggered: " + std::wstring(cmd.begin(), cmd.end());
        SetWindowTextW(hwnd, info.c_str());
    };
    ```
    
    请谨慎使用此类代码。
    
2.  **绑定鼠标点击与热区显示开关**：
    - 在 Win32 的 `WM_LBUTTONDOWN` 中，将窗口坐标按比例映射到 `0..639 × 0..349` 后传给 `g_rip.handleMouseClick(rx, ry)`。
    - 按下 `H` 键切换 `bool showHotspots`，直接在导出画面后调用 `renderDebugHotspots()`——看图时能一眼看穿当年艺术家在画面上埋了哪些秘密交互按钮。

* * *

3\. 未来的平滑扩展性

- **今天（1 小时速成版）**：直接忽略复杂的按钮按下凹陷动画、忽略 `RIP_QUERY` 查询、用标题栏显示点击命令，集中全部精力把**几何图元 + 边界填充 + 波特率动画**跑通看图。
- **未来（扩展版）**：不需要改 `RipEngine` 的一行解析代码，只需把 `g_rip.onActionTriggered` 替换为：
    - `loadFile(findMatchingRipFile(cmd))`（本地多文件菜单跳转），或
    - `telnetSocket.send(cmd)`（远程 BBS 联机）。

需要我帮你补充 

**3D 按钮静态外观绘制（`RIP_BUTTON` `1U`）** 的简明绘制公式（确保第一版看图时带有按钮的界面能完整画出来），还是你准备直接开始搭建工程了？

这些是不是可以无缝接入已经实现动画回放的retro art渲染框架

### AI 模式针对“这些是不是可以无缝接入已经实现动画回放的retro art渲染框架”的回复

**完全可以无缝接入，而且能直接复用你现有框架里最核心的动画播放管线**（时间轴、波特率/帧率控制器、暂停/快进/重播、纹理上传和缩放渲染）。

你只需要把 `RipEngine` 封装成你现有框架里的一个 **“解码器后端 / 渲染源（Decoder / Renderer Backend）”** 即可，整个接入过程只需对齐 **4 个极简接口**：

1\. 输入接口：无缝对接“字节流投喂”

你现有的 ANSI/VT100 动画框架，本质上也是**按时间步长（如模拟波特率）往解析器里送入一定数量的字节**，然后刷新一帧画面。

- **接入方式**：给 `RipEngine` 提供一个 `feedBytes(const uint8_t* data, size_t len)` 方法。
- **效果**：你现有的播放控制（暂停、单步、倍速、调整波特率、重头播放）**一行代码都不用改**——文件加载器只要在开头识别出 `!|`，就把字节流路由到 `ripEngine.feedBytes(...)` 而不是 `ansiEngine.feedBytes(...)`。

2\. 输出接口：直接输出 RGBA 像素缓冲

无论你现有框架底层用 Direct2D、OpenGL、SDL2 还是 Win32 GDI，最终每帧都会把一块 `uint32_t*`（RGBA/BGRA）像素缓冲上传到纹理或窗口。

- **接入方式**：
    - 如果当前文件是 RIP 格式，主循环直接把画布分辨率请求设为 **`640×350`**，并调用 `ripEngine.getPixelsRGBA()` 拿到 `640×350×4` 字节的像素数据交给现有渲染管线显示。
    - 你现有的 CRT 扫描线滤镜、4:3 宽高比校正、窗口缩放、截图导出功能全部自动生效。

3\. 生命周期钩子：对齐现有控制按钮

将你现有播放器的几个标准动作直接映射到 `RipEngine`：

- **打开新文件 / 点击“重播（Restart）”**：调用 `ripEngine.reset()`（清空 `640×350` 索引画布、重置 EGA 调色板、清空 `hotspots` 列表），然后让现有文件流指针回到文件头重新喂字节。
- **进度条拖拽（Seek）**
    
    ：如果你的框架支持拖拽进度条快进，直接沿用你现有的处理方式（通常是 `reset()` 后瞬间快进喂入前 `N` 个字节，不触发中间帧渲染），`RipEngine` 纯内存光栅化跑完整个 `.rip` 文件通常只需 **1～3 毫秒**，快进毫无卡顿。

4\. 交互钩子：可选挂载到现有窗口事件

- 在现有窗口的鼠标点击 / 键盘事件中加一个判断：`if (currentFormat == Format::RIP) { ripEngine.handleMouseClick(x, y); }`。
- 未绑定 `onActionTriggered` 时完全静默，不影响纯观看；绑定后即可输出触发指令或进行本地文件跳转。

* * *

一句话总结

你现有的 Retro Art 框架已经解决了最繁琐的**“时钟调度、文件加载、SAUCE 解析、窗口缩放与像素上屏”**，`RipEngine` 在架构上就是一个**纯内存状态机（吃进字节流 -> 吐出** `640×350` **像素数组 + 可选点击回调）**，像插件一样挂进现有的格式路由分支里就能直接跑起来。

需要我给你写一个标准的 

**`IRetroRenderer` 统一抽象基类接口示例**，方便你把现有的 VT100/ANSI 引擎和新的 `RipEngine` 统一挂载到主播放器里吗？

[跳至上一个提示](#)

AI 模式回答已准备就绪

询问相关信息
