/* test_settings_dialog.cpp - validate the Settings dialog's in-memory
   template. The plugin builds its Settings dialog from a hand-rolled
   DLGTEMPLATE (no .rc resource). If the byte layout is wrong,
   DialogBoxIndirectParam fails silently and the menu appears to do nothing.
   This test replicates buildSettingsTemplate() verbatim, creates the dialog
   MODELESSLY (so it doesn't block), and checks that all 7 controls exist
   with the expected control IDs and labels. Not part of the shipped plugin.

   NOTE: this is a deliberate copy of the plugin's template builder. If you
   change buildSettingsTemplate() in retroview.c, mirror the change here. */

#define UNICODE
#define _UNICODE
#include <windows.h>
#include <stdio.h>
#include <string.h>

/* Mirror the plugin's control IDs (retroview.c). */
#define IDC_S_DECD    300
#define IDC_S_CENTER  301
#define IDC_S_FIT     302
#define IDC_S_SPEED   303
#define IDC_S_SCAN    304
#define IDC_S_CELLW   305
#define IDC_S_CELLH   306
#define IDC_S_SCANDASH 307
#define IDC_S_SCANALIGN 308
#define IDC_S_SCANJIT  309

/* ---- verbatim copy of the plugin's dialog-template builder ------------ */
typedef struct {
    HGLOBAL hMem;
    BYTE*   p;
    int     used;
} DTB;

static void dtb_word(DTB* b, WORD w) { *(WORD*)b->p = w; b->p += 2; b->used += 2; }
static void dtb_dword(DTB* b, DWORD d) { *(DWORD*)b->p = d; b->p += 4; b->used += 4; }
static void dtb_str(DTB* b, const wchar_t* s) {
    if (!s) { dtb_word(b, 0); return; }
    int n = (int)wcslen(s) + 1;
    memcpy(b->p, s, (size_t)n * 2); b->p += (size_t)n * 2; b->used += (int)(n * 2);
}
static void dtb_align(DTB* b) {
    while ((uintptr_t)b->p & 3) { *b->p++ = 0; b->used++; }
}

static HGLOBAL buildSettingsTemplate(void) {
    int cap = 4096;
    HGLOBAL hg = GlobalAlloc(GMEM_FIXED | GMEM_ZEROINIT, (SIZE_T)cap);
    if (!hg) return NULL;
    DTB b; b.hMem = hg; b.p = (BYTE*)hg; b.used = 0;

    DWORD style = WS_POPUP | WS_CAPTION | WS_SYSMENU | DS_MODALFRAME | DS_SETFONT;
    dtb_dword(&b, style);
    dtb_dword(&b, 0);
    dtb_word(&b, 17);
    dtb_word(&b, 0); dtb_word(&b, 0);
    dtb_word(&b, 220); dtb_word(&b, 248);
    dtb_str(&b, NULL);
    dtb_str(&b, NULL);
    dtb_str(&b, L"RetroArtView Settings");
    dtb_word(&b, 9); dtb_str(&b, L"MS Shell Dlg");
    dtb_align(&b);

    #define ADDITEM(style_, x_, y_, cx_, cy_, id_, cls_, txt_) do { \
        dtb_dword(&b, (DWORD)(style_)); dtb_dword(&b, 0); \
        dtb_word(&b, (WORD)(x_)); dtb_word(&b, (WORD)(y_)); \
        dtb_word(&b, (WORD)(cx_)); dtb_word(&b, (WORD)(cy_)); \
        dtb_word(&b, (WORD)(id_)); \
        dtb_str(&b, cls_); dtb_str(&b, txt_); dtb_word(&b, 0); \
        dtb_align(&b); \
    } while(0)

    const wchar_t* BTN  = L"Button";
    const wchar_t* STC  = L"Static";
    const wchar_t* EDT  = L"Edit";
    DWORD WS_CHILDVIS = WS_CHILD | WS_VISIBLE;

    ADDITEM(WS_CHILDVIS | BS_AUTOCHECKBOX, 12, 12, 190, 14, IDC_S_DECD,
            BTN, L"True DEC double-height / double-width rendering");
    ADDITEM(WS_CHILDVIS | BS_AUTOCHECKBOX, 12, 34, 190, 14, IDC_S_CENTER,
            BTN, L"Center image (when fitting) [Center]");
    ADDITEM(WS_CHILDVIS | BS_AUTOCHECKBOX, 12, 56, 190, 14, IDC_S_FIT,
            BTN, L"Fit to window on open [FitToWindow]");
    ADDITEM(WS_CHILDVIS, 12, 82, 90, 12, 0, STC, L"Animation speed (0.5-4): [Speed]");
    ADDITEM(WS_CHILDVIS | WS_BORDER | WS_TABSTOP | ES_AUTOHSCROLL, 105, 80, 40, 14, IDC_S_SPEED,
            EDT, L"");
    ADDITEM(WS_CHILDVIS, 12, 102, 90, 12, 0, STC, L"Scan-line thickness: [ScanLineScale]");
    ADDITEM(WS_CHILDVIS | WS_TABSTOP | CBS_DROPDOWNLIST, 105, 100, 95, 14, IDC_S_SCAN,
            L"ComboBox", L"");
    ADDITEM(WS_CHILDVIS, 12, 124, 90, 12, 0, STC, L"Cell width (glyph stretch): [CellWidth]");
    ADDITEM(WS_CHILDVIS | WS_TABSTOP | CBS_DROPDOWNLIST, 105, 122, 95, 14, IDC_S_CELLW,
            L"ComboBox", L"");
    ADDITEM(WS_CHILDVIS, 12, 146, 90, 12, 0, STC, L"Cell height (row spacing): [CellHeight]");
    ADDITEM(WS_CHILDVIS | WS_TABSTOP | CBS_DROPDOWNLIST, 105, 144, 95, 14, IDC_S_CELLH,
            L"ComboBox", L"");
    ADDITEM(WS_CHILDVIS, 12, 168, 90, 12, 0, STC, L"Scan-line dash (% width): [ScanLineDash]");
    ADDITEM(WS_CHILDVIS | WS_TABSTOP | CBS_DROPDOWNLIST, 105, 166, 95, 14, IDC_S_SCANDASH,
            L"ComboBox", L"");
    ADDITEM(WS_CHILDVIS | WS_TABSTOP | CBS_DROPDOWNLIST, 105, 188, 95, 14, IDC_S_SCANALIGN,
            L"ComboBox", L"");
    ADDITEM(WS_CHILDVIS | WS_TABSTOP | CBS_DROPDOWNLIST, 105, 210, 95, 14, IDC_S_SCANJIT,
            L"ComboBox", L"");
    ADDITEM(WS_CHILDVIS | WS_TABSTOP | BS_DEFPUSHBUTTON, 60, 234, 50, 16, IDOK,
            BTN, L"OK");
    ADDITEM(WS_CHILDVIS | WS_TABSTOP | BS_PUSHBUTTON, 120, 234, 50, 16, IDCANCEL,
            BTN, L"Cancel");
    #undef ADDITEM

    return hg;
}
/* ---- end verbatim copy ------------------------------------------------ */

/* Minimal dialog proc: just validate INITDIALOG fires and record the window. */
static HWND g_dlg = NULL;
static INT_PTR CALLBACK TestDlgProc(HWND dlg, UINT msg, WPARAM, LPARAM) {
    if (msg == WM_INITDIALOG) { g_dlg = dlg; return TRUE; }
    return FALSE;
}

struct Expected { int id; const wchar_t* contains; };
static const Expected kExpected[] = {
    { IDC_S_DECD,   L"DEC double" },
    { IDC_S_CENTER, L"Center" },
    { IDC_S_FIT,    L"Fit" },
    { IDC_S_SPEED,  NULL },          /* edit control, empty text */
    { IDC_S_SCAN,   NULL },          /* combobox, empty initial text */
    { IDC_S_CELLW,  NULL },          /* combobox, empty initial text */
    { IDC_S_CELLH,  NULL },          /* combobox, empty initial text */
    { IDC_S_SCANDASH, NULL },        /* combobox, empty initial text */
    { IDC_S_SCANALIGN, NULL },       /* combobox, empty initial text */
    { IDC_S_SCANJIT,   NULL },       /* combobox, empty initial text */
    { IDOK,         L"OK" },
    { IDCANCEL,     L"Cancel" },
};

int wmain(void) {
    HGLOBAL tmpl = buildSettingsTemplate();
    if (!tmpl) { wprintf(L"FAIL: buildSettingsTemplate returned NULL\n"); return 1; }

    /* Modeless create so the test doesn't block on a modal loop. */
    HWND dlg = CreateDialogIndirectParamW(GetModuleHandleW(NULL),
                                          (DLGTEMPLATE*)tmpl, NULL, TestDlgProc, 0);
    GlobalFree(tmpl);
    if (!dlg) {
        wprintf(L"FAIL: CreateDialogIndirectParam error %lu\n", GetLastError());
        return 1;
    }

    /* Pump so the dialog and children finish creating. */
    MSG msg;
    for (int i = 0; i < 20; i++) {
        while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) { TranslateMessage(&msg); DispatchMessageW(&msg); }
        if (g_dlg) break;
        Sleep(10);
    }
    if (!g_dlg) { wprintf(L"FAIL: WM_INITDIALOG never fired\n"); DestroyWindow(dlg); return 1; }

    wchar_t title[128]; GetWindowTextW(g_dlg, title, 128);
    wprintf(L"dialog title: %ls\n", title);

    int failures = 0;
    /* Check each expected control exists by ID and (for labeled ones) text. */
    for (size_t i = 0; i < sizeof(kExpected)/sizeof(kExpected[0]); i++) {
        HWND c = GetDlgItem(g_dlg, kExpected[i].id);
        if (!c) { wprintf(L"  MISSING control id=%d\n", kExpected[i].id); failures++; continue; }
        wchar_t txt[256]; GetWindowTextW(c, txt, 256);
        if (kExpected[i].contains && !wcsstr(txt, kExpected[i].contains)) {
            wprintf(L"  WRONG text id=%d: got %ls (expected substring %ls)\n",
                    kExpected[i].id, txt, kExpected[i].contains);
            failures++;
        } else {
            wprintf(L"  OK id=%d text=%ls\n", kExpected[i].id, txt);
        }
    }

    /* Confirm the button CLASS is right: the 3 checkboxes must be Button class
       with BS_AUTOCHECKBOX so CheckDlgButton works. */
    struct { int id; long styleBits; const wchar_t* name; } bs[] = {
        { IDC_S_DECD,   BS_AUTOCHECKBOX, L"DecDouble checkbox" },
        { IDC_S_CENTER, BS_AUTOCHECKBOX, L"Center checkbox" },
        { IDC_S_FIT,    BS_AUTOCHECKBOX, L"Fit checkbox" },
    };
    for (int i = 0; i < 3; i++) {
        HWND c = GetDlgItem(g_dlg, bs[i].id);
        wchar_t cls[64]; GetClassNameW(c, cls, 64);
        long st = GetWindowLongW(c, GWL_STYLE);
        if (wcscmp(cls, L"Button") != 0 || (st & 0xF) != BS_AUTOCHECKBOX) {
            wprintf(L"  BAD checkbox %ls: class=%ls style=0x%lx\n", bs[i].name, cls, (unsigned long)st);
            failures++;
        } else {
            wprintf(L"  OK checkbox %ls (autocheck)\n", bs[i].name);
        }
    }

    /* Exercise CheckDlgButton to confirm the checkboxes are real auto-checkboxes. */
    CheckDlgButton(g_dlg, IDC_S_DECD, BST_CHECKED);
    if (IsDlgButtonChecked(g_dlg, IDC_S_DECD) != BST_CHECKED) {
        wprintf(L"  FAIL: CheckDlgButton/IsDlgButtonChecked mismatch\n"); failures++;
    } else {
        wprintf(L"  OK CheckDlgButton round-trip\n");
    }

    DestroyWindow(g_dlg);
    if (failures == 0) { wprintf(L"VERDICT: PASS (template parses, 9 controls OK)\n"); return 0; }
    wprintf(L"VERDICT: FAIL (%d problem(s))\n", failures);
    return 1;
}
