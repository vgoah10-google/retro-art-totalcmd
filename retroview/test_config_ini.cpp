/* test_config_ini.cpp - verify the plugin's simplified config logic.
   Per the new design the plugin no longer reads the TC Lister colours; the
   canvas outside the art is the default white window background (or the
   plugin ini Background/BgColor if set). */
#include <windows.h>
#include <stdio.h>

static unsigned parseHex(const char* s) {
    unsigned v = 0;
    for (int i = 0; s[i] && i < 6; i++) {
        char c = s[i]; int d;
        if (c >= '0' && c <= '9') d = c - '0';
        else if (c >= 'a' && c <= 'f') d = c - 'a' + 10;
        else if (c >= 'A' && c <= 'F') d = c - 'A' + 10;
        else break;
        v = (v << 4) | d;
    }
    return v;
}
static COLORREF parseColor(const char* s, COLORREF def) {
    if (!s || !*s) return def;
    char* end = NULL;
    long dv = strtol(s, &end, 10);
    if (end != s && *end == '\0' && dv >= 0)
        return RGB((dv >> 16) & 0xFF, (dv >> 8) & 0xFF, dv & 0xFF);
    unsigned v = parseHex(s);
    if (v) return RGB((v >> 16) & 0xFF, (v >> 8) & 0xFF, v & 0xFF);
    return def;
}
static COLORREF pluginColor(const char* ini, const char* key, const char* alt, COLORREF def) {
    char buf[32] = {0};
    if (GetPrivateProfileStringA("Settings", key, "", buf, sizeof(buf), ini) && buf[0])
        return parseColor(buf, def);
    buf[0] = 0;
    if (GetPrivateProfileStringA("Settings", alt, "", buf, sizeof(buf), ini) && buf[0])
        return parseColor(buf, def);
    return def;
}
int main() {
    char ini[MAX_PATH] = "C:\\Users\\lifan\\AppData\\Roaming\\GHISLER\\wincmd.ini";
    /* No plugin ini present -> defaults: white bg, black fg. */
    COLORREF bg = pluginColor(ini, "Background", "BgColor", RGB(255,255,255));
    COLORREF fg = pluginColor(ini, "Text", "FgColor", RGB(0,0,0));
    printf("default  BG = RGB(%d,%d,%d)  FG = RGB(%d,%d,%d)\n",
           GetRValue(bg),GetGValue(bg),GetBValue(bg),
           GetRValue(fg),GetGValue(fg),GetBValue(fg));
    /* Plugin ini present with a Background override. */
    char pini[MAX_PATH] = "V:\\pi-retro-art-totalcmd\\retroview\\RetroArtView.ini.example";
    COLORREF bg2 = pluginColor(pini, "Background", "BgColor", RGB(255,255,255));
    COLORREF fg2 = pluginColor(pini, "Text", "FgColor", RGB(0,0,0));
    printf("plugin   BG = RGB(%d,%d,%d)  FG = RGB(%d,%d,%d)\n",
           GetRValue(bg2),GetGValue(bg2),GetBValue(bg2),
           GetRValue(fg2),GetGValue(fg2),GetBValue(fg2));
    return 0;
}
