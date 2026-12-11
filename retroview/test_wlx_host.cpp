/* test_wlx_host.cpp - minimal WLX host to verify RetroArtView runtime.
   Loads RetroArtView.wlx64, calls ListLoadW on a test file, then inspects
   the created child window (background brush, child controls incl. the
   animation trackbar) and destroys it. Not part of the shipped plugin. */
#include <windows.h>
#include <string>
#include <vector>
#include <commctrl.h>
#include <stdio.h>

typedef HWND (__stdcall *ListLoadWFn)(HWND, WCHAR*, int);
typedef void  (__stdcall *ListSetDefaultParamsFn)(struct _ListDefaultParamStruct*);
typedef void  (__stdcall *ListCloseFn)(HWND);

struct _ListDefaultParamStruct {
    int   size;
    void* pluginInterfaceVersionLow;
    void* pluginInterfaceVersionHi;
    char  defaultIniName[MAX_PATH];
};

static int  g_buttons = 0;
static int  g_trackbars = 0;
static HWND g_trackbar = NULL;
static BOOL CALLBACK enumChild(HWND h, LPARAM) {
    wchar_t cls[64]; GetClassNameW(h, cls, 64);
    if (wcscmp(cls, L"Button") == 0) g_buttons++;
    if (wcscmp(cls, L"msctls_trackbar32") == 0) { g_trackbars++; g_trackbar = h; }
    return TRUE;
}

/* Capture the child view into a 24-bit BMP file (works even when the window
   is not on a visible desktop). Returns 1 on success. */
static int saveViewToBmp(HWND hwnd, const wchar_t* path) {
    RECT rc; GetClientRect(hwnd, &rc);
    int w = rc.right - rc.left, h = rc.bottom - rc.top;
    if (w < 1 || h < 1) return 0;
    HDC win = GetDC(hwnd);
    HDC mem = CreateCompatibleDC(win);
    HBITMAP bmp = CreateCompatibleBitmap(win, w, h);
    HBITMAP old = (HBITMAP)SelectObject(mem, bmp);
    // Force the plugin to paint (its WndProc only handles WM_PAINT), then copy
    // the rendered client area from the window DC.
    RedrawWindow(hwnd, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW | RDW_ALLCHILDREN);
    BitBlt(mem, 0, 0, w, h, win, 0, 0, SRCCOPY);
    BITMAPINFO bi; memset(&bi, 0, sizeof(bi));
    bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
    bi.bmiHeader.biWidth = w;
    bi.bmiHeader.biHeight = -h;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    std::vector<unsigned char> px((size_t)w * h * 4);
    GetDIBits(mem, bmp, 0, h, px.data(), &bi, DIB_RGB_COLORS);
    SelectObject(mem, old);
    DeleteObject(bmp);
    DeleteDC(mem);
    ReleaseDC(hwnd, win);
    // Write 24-bit BMP (BI_RGB, bottom-up) manually to avoid GDI+ deps.
    FILE* f = _wfopen(path, L"wb");
    if (!f) return 0;
    int rowSize = (w * 3 + 3) & ~3;
    int dataSize = rowSize * h;
    BITMAPFILEHEADER fh; memset(&fh, 0, sizeof(fh));
    fh.bfType = 0x4D42;
    fh.bfOffBits = sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER);
    fh.bfSize = fh.bfOffBits + dataSize;
    fwrite(&fh, sizeof(fh), 1, f);
    BITMAPINFOHEADER ih; memset(&ih, 0, sizeof(ih));
    ih.biSize = sizeof(ih); ih.biWidth = w; ih.biHeight = h;
    ih.biPlanes = 1; ih.biBitCount = 24; ih.biCompression = BI_RGB;
    fwrite(&ih, sizeof(ih), 1, f);
    std::vector<unsigned char> row(rowSize);
    for (int y = 0; y < h; y++) {
        const unsigned char* src = &px[(size_t)y * w * 4];
        memset(row.data(), 0, rowSize);
        for (int x = 0; x < w; x++) {
            row[x * 3 + 0] = src[x * 4 + 0];
            row[x * 3 + 1] = src[x * 4 + 1];
            row[x * 3 + 2] = src[x * 4 + 2];
        }
        fwrite(row.data(), 1, rowSize, f);
    }
    fclose(f);
    return 1;
}

int wmain(int argc, wchar_t** argv) {
    if (argc < 3) { fwprintf(stderr, L"usage: %s <wlx> <file> [--fit] [--shot <bmp>]\n", argv[0]); return 1; }
    int doFit = 0;
    const wchar_t* shotPath = NULL;
    for (int i = 3; i < argc; i++) {
        if (wcscmp(argv[i], L"--fit") == 0) doFit = 1;
        else if (wcscmp(argv[i], L"--shot") == 0 && i + 1 < argc) shotPath = argv[++i];
    }
    HMODULE dll = LoadLibraryW(argv[1]);
    if (!dll) { fwprintf(stderr, L"LoadLibrary failed: %lu\n", GetLastError()); return 1; }

    ListSetDefaultParamsFn setParams = (ListSetDefaultParamsFn)GetProcAddress(dll, "ListSetDefaultParams");
    ListLoadWFn loadW = (ListLoadWFn)GetProcAddress(dll, "ListLoadW");
    if (!loadW) { fwprintf(stderr, L"ListLoadW not found\n"); FreeLibrary(dll); return 1; }

    struct _ListDefaultParamStruct dps; memset(&dps, 0, sizeof(dps));
    dps.size = sizeof(dps);
    strncpy(dps.defaultIniName, "C:\\Users\\lifan\\AppData\\Roaming\\GHISLER\\wincmd.ini", MAX_PATH - 1);
    if (setParams) setParams(&dps);

    WNDCLASSW wc; memset(&wc, 0, sizeof(wc));
    wc.lpfnWndProc = DefWindowProcW;
    wc.hInstance = GetModuleHandleW(NULL);
    wc.lpszClassName = L"WlxHostTest";
    RegisterClassW(&wc);
    HWND host = CreateWindowExW(0, L"WlxHostTest", L"host", WS_OVERLAPPEDWINDOW,
                                0, 0, 800, 600, NULL, NULL, wc.hInstance, NULL);
    ShowWindow(host, SW_SHOW);
    UpdateWindow(host);

    HWND view = loadW(host, argv[2], 0);
    if (!view) { fwprintf(stderr, L"ListLoadW returned NULL\n"); FreeLibrary(dll); return 1; }
    // Give the child view a real size so it lays out its toolbar and paints.
    MoveWindow(view, 0, 0, 800, 572, TRUE);
    SetWindowPos(view, NULL, 0, 0, 800, 572, SWP_NOZORDER | SWP_NOACTIVATE);

    g_buttons = g_trackbars = 0;
    EnumChildWindows(view, enumChild, 0);

    MSG msg; DWORD t0 = GetTickCount();
    while (GetTickCount() - t0 < 300) {
        if (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) { TranslateMessage(&msg); DispatchMessageW(&msg); }
        else Sleep(10);
    }

    // Capture the view into a memory DC (works even if the window is not on
    // a visible desktop) and sample the background pixel below the toolbar.
    RECT rc; GetClientRect(view, &rc);
    HDC win = GetDC(view);
    HDC mem = CreateCompatibleDC(win);
    HBITMAP bmp = CreateCompatibleBitmap(win, rc.right - rc.left, rc.bottom - rc.top);
    HBITMAP old = (HBITMAP)SelectObject(mem, bmp);
    SendMessageW(view, WM_PRINT, (WPARAM)mem, PRF_CLIENT | PRF_CHILDREN | PRF_ERASEBKGND);
    COLORREF bg = GetPixel(mem, 2, rc.bottom - 3);
    SelectObject(mem, old);
    DeleteObject(bmp);
    DeleteDC(mem);
    ReleaseDC(view, win);
    printf("ListLoadW OK: buttons=%d trackbars=%d\n", g_buttons, g_trackbars);
    printf("%s\n", g_trackbars > 0 ? "ANIM CONTROLS PRESENT" : "no anim controls (static doc)");
    printf("BG pixel = RGB(%d,%d,%d) raw=0x%08lx\n", GetRValue(bg), GetGValue(bg), GetBValue(bg), (unsigned long)bg);

    // If animated, exercise the Speed button and the time bar (seek).
    if (g_trackbars > 0) {
        HWND startBtn = GetDlgItem(view, 104);
        HWND speedBtn = GetDlgItem(view, 106);
        auto btnTxt = [&](HWND hBtn) -> std::wstring {
            wchar_t b[32] = {0}; if (hBtn) GetWindowTextW(hBtn, b, 31);
            return std::wstring(b);
        };
        int initPos = g_trackbar ? (int)SendMessageW(g_trackbar, TBM_GETPOS, 0, 0) : -1;
        printf("Initial anim state: start=%ls speed=%ls seekPos=%d\n",
               btnTxt(startBtn).c_str(), btnTxt(speedBtn).c_str(), initPos);

        // Click Speed (IDC_SPEED = 106): cycles speed (x1->x2 or 115.2k->230.4k) without crash.
        SendMessageW(view, WM_COMMAND, MAKEWPARAM(106, BN_CLICKED), 0);
        printf("Speed click ok (now %ls)\n", btnTxt(speedBtn).c_str());

        // Set the time bar to ~50%% then drag-notify the view (WM_HSCROLL TB_THUMBTRACK).
        if (g_trackbar) {
            SendMessageW(g_trackbar, TBM_SETPOS, TRUE, 500);
            SendMessageW(view, WM_HSCROLL, MAKEWPARAM(TB_THUMBTRACK, 500), (LPARAM)g_trackbar);
            SendMessageW(view, WM_HSCROLL, MAKEWPARAM(TB_THUMBPOSITION, 0), (LPARAM)g_trackbar);
            printf("Seek drag ok (start=%ls seekPos=%d)\n",
                   btnTxt(startBtn).c_str(), (int)SendMessageW(g_trackbar, TBM_GETPOS, 0, 0));
        }
        // Pump a few messages so the timer fires if running.
        MSG m2; DWORD t1 = GetTickCount();
        while (GetTickCount() - t1 < 120) {
            if (PeekMessageW(&m2, NULL, 0, 0, PM_REMOVE)) { TranslateMessage(&m2); DispatchMessageW(&m2); }
            else Sleep(10);
        }
        printf("Anim pump ok\n");

        // If currently paused (e.g. RIP or stopped on drag), click Start (IDC_START=104)
        // to begin playback, then wait for auto-stop at stream end; if already playing,
        // wait directly or toggle to verify auto-stop.
        if (btnTxt(startBtn) == L"\x25B6") {
            SendMessageW(view, WM_COMMAND, MAKEWPARAM(104, BN_CLICKED), 0);
            printf("Start clicked (now %ls)\n", btnTxt(startBtn).c_str());
        }
        int autoStopped = 0;
        DWORD t2 = GetTickCount();
        while (GetTickCount() - t2 < 8000) {
            if (PeekMessageW(&m2, NULL, 0, 0, PM_REMOVE)) { TranslateMessage(&m2); DispatchMessageW(&m2); }
            else Sleep(15);
            if (btnTxt(startBtn) == L"\x25B6") { autoStopped = 1; break; }
        }
        printf("auto-stop after end: %s (btn text now U+%04X, final seekPos=%d)\n",
               autoStopped ? "YES" : "NO", (unsigned)btnTxt(startBtn)[0],
               g_trackbar ? (int)SendMessageW(g_trackbar, TBM_GETPOS, 0, 0) : -1);

        // If started at end (seekPos==1000) and stopped, clicking Start again should replay from 0!
        if (autoStopped) {
            SendMessageW(view, WM_COMMAND, MAKEWPARAM(104, BN_CLICKED), 0);
            DWORD tR = GetTickCount();
            while (GetTickCount() - tR < 60) {
                if (PeekMessageW(&m2, NULL, 0, 0, PM_REMOVE)) { TranslateMessage(&m2); DispatchMessageW(&m2); }
                else Sleep(10);
            }
            printf("replay from end ok (start=%ls seekPos=%d)\n",
                   btnTxt(startBtn).c_str(),
                   g_trackbar ? (int)SendMessageW(g_trackbar, TBM_GETPOS, 0, 0) : -1);
            if (btnTxt(startBtn) != L"\x25B6")
                SendMessageW(view, WM_COMMAND, MAKEWPARAM(104, BN_CLICKED), 0); // pause cleanly
        }

        // If --fit, toggle fit-to-window during playback and confirm rendering.
        if (doFit) {
            // Restart playback from the beginning (non-fit), screenshot it.
            SendMessageW(g_trackbar, TBM_SETPOS, TRUE, 0);
            SendMessageW(view, WM_HSCROLL, MAKEWPARAM(TB_THUMBPOSITION, 0), (LPARAM)g_trackbar);
            SendMessageW(view, WM_COMMAND, MAKEWPARAM(104, BN_CLICKED), 0);  // play
            DWORD t3 = GetTickCount();
            while (GetTickCount() - t3 < 500) {
                if (PeekMessageW(&m2, NULL, 0, 0, PM_REMOVE)) { TranslateMessage(&m2); DispatchMessageW(&m2); }
                else Sleep(15);
            }
            if (shotPath) {
                wchar_t p1[512]; swprintf(p1, 512, L"%ls", shotPath);
                saveViewToBmp(view, p1);
            }
            // Now enable fit while still playing and screenshot again.
            HWND fitBtn = GetDlgItem(view, 103);
            SendMessageW(view, WM_COMMAND, MAKEWPARAM(103, BN_CLICKED), 0);  // IDC_FIT
            { wchar_t fb[8]={0}; if (fitBtn) GetWindowTextW(fitBtn, fb, 7); printf("after fit ON: fitBtn=%ls\n", fb); }
            DWORD t4 = GetTickCount();
            while (GetTickCount() - t4 < 500) {
                if (PeekMessageW(&m2, NULL, 0, 0, PM_REMOVE)) { TranslateMessage(&m2); DispatchMessageW(&m2); }
                else Sleep(15);
            }
            if (shotPath) {
                wchar_t p2[512]; swprintf(p2, 512, L"%ls.fit.bmp", shotPath);
                saveViewToBmp(view, p2);
            }
            // Bug 2: toggle fit OFF and confirm it returns to 1:1 (btnReset
            // shows "100%%") rather than keeping the fitted zoom.
            HWND resetBtn = GetDlgItem(view, 101);
            SendMessageW(view, WM_COMMAND, MAKEWPARAM(103, BN_CLICKED), 0);  // fit off
            DWORD t5 = GetTickCount();
            while (GetTickCount() - t5 < 150) {
                if (PeekMessageW(&m2, NULL, 0, 0, PM_REMOVE)) { TranslateMessage(&m2); DispatchMessageW(&m2); }
                else Sleep(10);
            }
            wchar_t zt[16] = {0};
            if (resetBtn) GetWindowTextW(resetBtn, zt, 15);
            wchar_t ft[16] = {0};
            if (fitBtn) GetWindowTextW(fitBtn, ft, 15);
            printf("fit-off zoom label: %ls (fitBtn=%ls) (%s)\n", zt, ft, wcscmp(zt, L"100%") == 0 ? "1:1 OK" : "NOT 1:1");
            printf("fit+playback pumped, shots saved\n");
        }
    }

    ListCloseFn closeFn = (ListCloseFn)GetProcAddress(dll, "ListCloseWindow");
    if (closeFn) closeFn(view);
    DestroyWindow(host);
    FreeLibrary(dll);
    printf("done\n");
    return 0;
}
