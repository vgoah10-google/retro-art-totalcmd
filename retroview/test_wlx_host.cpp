/* test_wlx_host.cpp - minimal WLX host to verify RetroArtView runtime.
   Loads RetroArtView.wlx64, calls ListLoadW on a test file, then inspects
   the created child window (background brush, child controls incl. the
   animation trackbar) and destroys it. Not part of the shipped plugin. */
#include <windows.h>
#include <string>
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

int wmain(int argc, wchar_t** argv) {
    if (argc < 3) { fwprintf(stderr, L"usage: %s <wlx> <file>\n", argv[0]); return 1; }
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
        // Click Speed (IDC_SPEED = 106): should cycle x1 -> x2 without crash.
        SendMessageW(view, WM_COMMAND, MAKEWPARAM(106, BN_CLICKED), 0);
        printf("Speed click ok\n");
        // Set the time bar to ~50%% then notify the view (WM_HSCROLL).
        if (g_trackbar) {
            SendMessageW(g_trackbar, TBM_SETPOS, TRUE, 500);
            SendMessageW(view, WM_HSCROLL, MAKEWPARAM(TB_THUMBPOSITION, 0), (LPARAM)g_trackbar);
            printf("Seek drag ok\n");
        }
        // Pump a few messages so the timer fires.
        MSG m2; DWORD t1 = GetTickCount();
        while (GetTickCount() - t1 < 120) {
            if (PeekMessageW(&m2, NULL, 0, 0, PM_REMOVE)) { TranslateMessage(&m2); DispatchMessageW(&m2); }
            else Sleep(10);
        }
        printf("Anim pump ok\n");

        // Verify playback stops when the stream ends: click Start (IDC_START=104)
        // and pump until the play button returns to the play glyph (auto-stop).
        HWND startBtn = GetDlgItem(view, 104);
        SendMessageW(view, WM_COMMAND, MAKEWPARAM(104, BN_CLICKED), 0);
        wchar_t txt[8];
        auto btnTxt = [&]() -> std::wstring {
            wchar_t b[8] = {0}; if (startBtn) GetWindowTextW(startBtn, b, 7);
            return std::wstring(b);
        };
        int autoStopped = 0;
        DWORD t2 = GetTickCount();
        while (GetTickCount() - t2 < 6000) {
            if (PeekMessageW(&m2, NULL, 0, 0, PM_REMOVE)) { TranslateMessage(&m2); DispatchMessageW(&m2); }
            else Sleep(15);
            if (btnTxt() == L"\x25B6") { autoStopped = 1; break; }
        }
        printf("auto-stop after end: %s (btn text now U+%04X)\n",
               autoStopped ? "YES" : "NO", (unsigned)btnTxt()[0]);
    }

    ListCloseFn closeFn = (ListCloseFn)GetProcAddress(dll, "ListCloseWindow");
    if (closeFn) closeFn(view);
    DestroyWindow(host);
    FreeLibrary(dll);
    printf("done\n");
    return 0;
}
