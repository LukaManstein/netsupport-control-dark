// ==WindhawkMod==
// @id              netsupport-control-dark
// @name            NetSupport Control Dark Mode
// @description     Тёмная тема для NetSupport Manager Control (PCICTLUI.EXE)
// @version         1.8
// @author          LukaManstein
// @include         PCICTLUI.EXE
// @compilerOptions -luxtheme -ldwmapi -lcomctl32 -lgdi32
// ==/WindhawkMod==

// ==WindhawkModReadme==
/*
# NetSupport Control Dark Mode

Затемняет окно NetSupport Manager Control, не меняя файлы программы:

* подменяет системные цвета (фон, текст, панели) только внутри PCICTLUI.EXE;
* включает тёмную тему Windows 10 у дерева, списка, заголовков колонок,
  полос прокрутки, кнопок, полей ввода и всплывающих подсказок;
* делает тёмными заголовок окна и контекстные меню.

После включения или выключения мода **перезапустите NetSupport Control**.
Цвета можно поменять в настройках мода.
*/
// ==/WindhawkModReadme==

// ==WindhawkModSettings==
/*
- background: "#1e1e1e"
  $name: Фон списков и окон
- panel: "#2b2b2b"
  $name: Фон панелей, диалогов и кнопок
- text: "#e6e6e6"
  $name: Текст
- grayText: "#8c8c8c"
  $name: Неактивный текст
- accent: "#2f5f8f"
  $name: Выделение
- remapColors: true
  $name: Перекрашивать собственные панели программы
  $description: Светлые фоны, которые NetSupport рисует сам (лента, левая панель, строки), становятся тёмными, а тёмный текст светлым
*/
// ==/WindhawkModSettings==

#include <windows.h>
#include <commctrl.h>
#include <dwmapi.h>
#include <tlhelp32.h>
#include <uxtheme.h>

#include <cwchar>

#include <unordered_map>
#include <unordered_set>

// ---------------------------------------------------------------- палитра

static COLORREF g_bg, g_panel, g_text, g_gray, g_accent, g_accentText;
static COLORREF g_shadow, g_dkShadow, g_light, g_hilight, g_workspace;
static COLORREF g_sys[31];
static bool g_mapped[31];
static HBRUSH g_brush[31];
static HBRUSH g_brBg, g_brPanel;
static bool g_remap = true;  // перекрашивать то, что программа рисует сама

static COLORREF ParseColor(PCWSTR s, COLORREF def) {
    if (!s) return def;
    if (*s == L'#') s++;
    wchar_t* end = nullptr;
    unsigned long v = wcstoul(s, &end, 16);
    if (end == s) return def;
    return RGB((v >> 16) & 0xFF, (v >> 8) & 0xFF, v & 0xFF);
}

static COLORREF ReadColor(PCWSTR name, COLORREF def) {
    PCWSTR s = Wh_GetStringSetting(name);
    COLORREF c = ParseColor(s, def);
    Wh_FreeStringSetting(s);
    return c;
}

static COLORREF Shift(COLORREF c, int d) {
    auto f = [d](int x) { x += d; return x < 0 ? 0 : (x > 255 ? 255 : x); };
    return RGB(f(GetRValue(c)), f(GetGValue(c)), f(GetBValue(c)));
}

static void Map(int idx, COLORREF c) {
    g_sys[idx] = c;
    g_mapped[idx] = true;
}

static void LoadPalette() {
    g_bg = ReadColor(L"background", RGB(0x1e, 0x1e, 0x1e));
    g_panel = ReadColor(L"panel", RGB(0x2b, 0x2b, 0x2b));
    g_text = ReadColor(L"text", RGB(0xe6, 0xe6, 0xe6));
    g_gray = ReadColor(L"grayText", RGB(0x8c, 0x8c, 0x8c));
    g_accent = ReadColor(L"accent", RGB(0x2f, 0x5f, 0x8f));
    g_accentText = RGB(0xff, 0xff, 0xff);
    g_remap = Wh_GetIntSetting(L"remapColors") != 0;
    g_shadow = Shift(g_panel, 0x18);
    g_dkShadow = Shift(g_bg, -0x10);
    g_light = Shift(g_panel, 0x0c);
    g_hilight = Shift(g_panel, 0x24);
    g_workspace = Shift(g_bg, -0x06);

    ZeroMemory(g_mapped, sizeof(g_mapped));
    Map(COLOR_SCROLLBAR, g_panel);
    Map(COLOR_MENU, g_panel);
    Map(COLOR_WINDOW, g_bg);
    Map(COLOR_WINDOWFRAME, g_shadow);
    Map(COLOR_MENUTEXT, g_text);
    Map(COLOR_WINDOWTEXT, g_text);
    Map(COLOR_ACTIVEBORDER, g_panel);
    Map(COLOR_INACTIVEBORDER, g_panel);
    Map(COLOR_APPWORKSPACE, g_workspace);
    Map(COLOR_HIGHLIGHT, g_accent);
    Map(COLOR_HIGHLIGHTTEXT, g_accentText);
    Map(COLOR_BTNFACE, g_panel);
    Map(COLOR_BTNSHADOW, g_shadow);
    Map(COLOR_GRAYTEXT, g_gray);
    Map(COLOR_BTNTEXT, g_text);
    Map(COLOR_BTNHIGHLIGHT, g_hilight);
    Map(COLOR_3DDKSHADOW, g_dkShadow);
    Map(COLOR_3DLIGHT, g_light);
    Map(COLOR_INFOTEXT, g_text);
    Map(COLOR_INFOBK, g_panel);
    Map(COLOR_HOTLIGHT, RGB(0x6c, 0xb4, 0xff));
    Map(COLOR_MENUHILIGHT, g_accent);
    Map(COLOR_MENUBAR, g_panel);

    // Старые кисти не удаляем: программа может ещё держать их у себя
    for (int i = 0; i < 31; i++)
        g_brush[i] = g_mapped[i] ? CreateSolidBrush(g_sys[i]) : nullptr;
    g_brBg = g_brush[COLOR_WINDOW];
    g_brPanel = g_brush[COLOR_BTNFACE];
}

// ---------------------------------------------------------------- uxtheme (недокументированные функции Windows 10)

enum PreferredAppMode { AppModeDefault, AppModeAllowDark, AppModeForceDark, AppModeForceLight };
using SetPreferredAppMode_t = PreferredAppMode(WINAPI*)(PreferredAppMode);
using AllowDarkModeForWindow_t = BOOL(WINAPI*)(HWND, BOOL);
using FlushMenuThemes_t = void(WINAPI*)();

static AllowDarkModeForWindow_t pAllowDarkModeForWindow;

static void InitDarkMode() {
    HMODULE ux = LoadLibraryExW(L"uxtheme.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!ux) return;
    auto setMode = (SetPreferredAppMode_t)GetProcAddress(ux, MAKEINTRESOURCEA(135));
    auto flush = (FlushMenuThemes_t)GetProcAddress(ux, MAKEINTRESOURCEA(136));
    pAllowDarkModeForWindow = (AllowDarkModeForWindow_t)GetProcAddress(ux, MAKEINTRESOURCEA(133));
    if (setMode) setMode(AppModeForceDark);  // тёмные контекстные меню
    if (flush) flush();
}

static void AllowDark(HWND h) {
    if (pAllowDarkModeForWindow) pAllowDarkModeForWindow(h, TRUE);
}

static void DarkTitleBar(HWND h) {
    BOOL on = TRUE;
    if (FAILED(DwmSetWindowAttribute(h, 20, &on, sizeof(on))))  // DWMWA_USE_IMMERSIVE_DARK_MODE
        DwmSetWindowAttribute(h, 19, &on, sizeof(on));          // до Windows 10 20H1
}

// ---------------------------------------------------------------- хуки системных цветов

using GetSysColor_t = DWORD(WINAPI*)(int);
using GetSysColorBrush_t = HBRUSH(WINAPI*)(int);
static GetSysColor_t GetSysColor_Original;
static GetSysColorBrush_t GetSysColorBrush_Original;
static volatile bool g_active;

DWORD WINAPI GetSysColor_Hook(int idx) {
    if (g_active && idx >= 0 && idx < 31 && g_mapped[idx]) return g_sys[idx];
    return GetSysColor_Original(idx);
}

HBRUSH WINAPI GetSysColorBrush_Hook(int idx) {
    if (g_active && idx >= 0 && idx < 31 && g_brush[idx]) return g_brush[idx];
    return GetSysColorBrush_Original(idx);
}

// ---------------------------------------------------------------- перекраска того, что программа рисует сама
// Светлые фоны → тёмные, тёмный текст → светлый; оттенок сохраняется, цветные элементы не трогаем.



static void ToHsl(COLORREF c, double& h, double& s, double& l) {
    double r = GetRValue(c) / 255.0, g = GetGValue(c) / 255.0, b = GetBValue(c) / 255.0;
    double mx = r > g ? (r > b ? r : b) : (g > b ? g : b);
    double mn = r < g ? (r < b ? r : b) : (g < b ? g : b);
    l = (mx + mn) / 2;
    if (mx == mn) { h = s = 0; return; }
    double d = mx - mn;
    s = l > 0.5 ? d / (2 - mx - mn) : d / (mx + mn);
    if (mx == r) h = (g - b) / d + (g < b ? 6 : 0);
    else if (mx == g) h = (b - r) / d + 2;
    else h = (r - g) / d + 4;
    h /= 6;
}

static double Hue2Rgb(double p, double q, double t) {
    if (t < 0) t += 1;
    if (t > 1) t -= 1;
    if (t < 1.0 / 6) return p + (q - p) * 6 * t;
    if (t < 0.5) return q;
    if (t < 2.0 / 3) return p + (q - p) * (2.0 / 3 - t) * 6;
    return p;
}

static COLORREF FromHsl(double h, double s, double l) {
    double r, g, b;
    if (s == 0) r = g = b = l;
    else {
        double q = l < 0.5 ? l * (1 + s) : l + s - l * s, p = 2 * l - q;
        r = Hue2Rgb(p, q, h + 1.0 / 3);
        g = Hue2Rgb(p, q, h);
        b = Hue2Rgb(p, q, h - 1.0 / 3);
    }
    return RGB((int)(r * 255 + 0.5), (int)(g * 255 + 0.5), (int)(b * 255 + 0.5));
}

// PALETTERGB (0x02RRGGBB) — тот же цвет, просто с флагом палитры: снимаем флаг
static inline COLORREF PlainRgb(COLORREF c) { return (c >> 24) == 0x02 ? (c & 0xFFFFFF) : c; }

// Фон: светлое → тёмное (белый ≈ #1a1a1a)
static COLORREF MapBg(COLORREF c) {
    c = PlainRgb(c);
    if (!g_active || !g_remap || (c & 0xFF000000)) return c;  // CLR_NONE, палитровые цвета и т.п.
    double h, s, l;
    ToHsl(c, h, s, l);
    if (l <= 0.62) return c;
    return FromHsl(h, s > 0.5 ? 0.5 : s, 0.10 + (1 - l) * 0.5);
}

// Текст: тёмное → светлое (чёрный ≈ #ebebeb)
static COLORREF MapText(COLORREF c) {
    c = PlainRgb(c);
    if (!g_active || !g_remap || (c & 0xFF000000)) return c;
    double h, s, l;
    ToHsl(c, h, s, l);
    if (l >= 0.45) return c;
    return FromHsl(h, s, 0.92 - l * 0.5);
}

// Линии и рамки: светлые → неяркий серый, тёмные → светлые
static COLORREF MapLine(COLORREF c) {
    c = PlainRgb(c);
    if (!g_active || !g_remap || (c & 0xFF000000)) return c;
    double h, s, l;
    ToHsl(c, h, s, l);
    if (l > 0.62) return FromHsl(h, s > 0.5 ? 0.5 : s, 0.22 + (1 - l) * 0.4);
    if (l < 0.3) return FromHsl(h, s, 0.75 - l * 0.5);
    return c;
}

// Заливка GDI+: и фон, и текст рисуются одной кистью — решаем по яркости
static DWORD MapArgbFill(DWORD argb) {
    COLORREF c = RGB((argb >> 16) & 0xFF, (argb >> 8) & 0xFF, argb & 0xFF);
    double h, s, l;
    ToHsl(c, h, s, l);
    COLORREF m = l > 0.62 ? MapBg(c) : (l < 0.45 ? MapText(c) : c);
    return (argb & 0xFF000000) | (GetRValue(m) << 16) | (GetGValue(m) << 8) | GetBValue(m);
}

static DWORD MapArgbLine(DWORD argb) {
    COLORREF m = MapLine(RGB((argb >> 16) & 0xFF, (argb >> 8) & 0xFF, argb & 0xFF));
    return (argb & 0xFF000000) | (GetRValue(m) << 16) | (GetGValue(m) << 8) | GetBValue(m);
}

// Монохромные битмапы — это маски иконок, их цвета трогать нельзя
static bool IsMonoDC(HDC dc) {
    if (GetObjectType(dc) != OBJ_MEMDC) return false;
    BITMAP bm;
    HGDIOBJ bmp = GetCurrentObject(dc, OBJ_BITMAP);
    return bmp && GetObjectW(bmp, sizeof(bm), &bm) && bm.bmBitsPixel == 1;
}

// --- GDI
using CreateSolidBrush_t = HBRUSH(WINAPI*)(COLORREF);
static CreateSolidBrush_t CreateSolidBrush_Original;
HBRUSH WINAPI CreateSolidBrush_Hook(COLORREF c) { return CreateSolidBrush_Original(MapBg(c)); }

using CreateBrushIndirect_t = HBRUSH(WINAPI*)(const LOGBRUSH*);
static CreateBrushIndirect_t CreateBrushIndirect_Original;
HBRUSH WINAPI CreateBrushIndirect_Hook(const LOGBRUSH* lb) {
    if (lb && lb->lbStyle == BS_SOLID) {
        LOGBRUSH copy = *lb;
        copy.lbColor = MapBg(copy.lbColor);
        return CreateBrushIndirect_Original(&copy);
    }
    return CreateBrushIndirect_Original(lb);
}

using CreatePen_t = HPEN(WINAPI*)(int, int, COLORREF);
static CreatePen_t CreatePen_Original;
HPEN WINAPI CreatePen_Hook(int style, int width, COLORREF c) { return CreatePen_Original(style, width, MapLine(c)); }

using SetDCBrushColor_t = COLORREF(WINAPI*)(HDC, COLORREF);
static SetDCBrushColor_t SetDCBrushColor_Original;
COLORREF WINAPI SetDCBrushColor_Hook(HDC dc, COLORREF c) {
    return SetDCBrushColor_Original(dc, IsMonoDC(dc) ? c : MapBg(c));
}

// Стандартные белая и светло-серая кисти (ими заливают, например, поля ввода)
using GetStockObject_t = HGDIOBJ(WINAPI*)(int);
static GetStockObject_t GetStockObject_Original;
HGDIOBJ WINAPI GetStockObject_Hook(int i) {
    if (g_active && g_remap) {
        if (i == WHITE_BRUSH) return g_brBg;
        if (i == LTGRAY_BRUSH) return g_brPanel;
    }
    return GetStockObject_Original(i);
}

using FillRect_t = int(WINAPI*)(HDC, const RECT*, HBRUSH);
static FillRect_t FillRect_Original;
// Кисти, созданные программой до загрузки мода: светлую кисть подменяем тёмной того же оттенка
static SRWLOCK g_brushCacheLock = SRWLOCK_INIT;
static std::unordered_map<COLORREF, HBRUSH> g_brushCache;

static HBRUSH DarkBrushFor(HBRUSH br) {
    LOGBRUSH lb;
    if (GetObjectType(br) != OBJ_BRUSH || !GetObjectW(br, sizeof(lb), &lb) || lb.lbStyle != BS_SOLID) return br;
    COLORREF m = MapBg(lb.lbColor);
    if (m == lb.lbColor) return br;
    AcquireSRWLockShared(&g_brushCacheLock);
    auto it = g_brushCache.find(m);
    HBRUSH r = it != g_brushCache.end() ? it->second : nullptr;
    ReleaseSRWLockShared(&g_brushCacheLock);
    if (r) return r;
    r = CreateSolidBrush_Original ? CreateSolidBrush_Original(m) : CreateSolidBrush(m);
    AcquireSRWLockExclusive(&g_brushCacheLock);
    auto [pos, inserted] = g_brushCache.emplace(m, r);
    ReleaseSRWLockExclusive(&g_brushCacheLock);
    if (!inserted) {
        DeleteObject(r);
        r = pos->second;
    }
    return r;
}

int WINAPI FillRect_Hook(HDC dc, const RECT* rc, HBRUSH br) {
    UINT_PTR i = (UINT_PTR)br;
    if (g_active && i >= 1 && i <= 31 && g_brush[i - 1]) br = g_brush[i - 1];  // (HBRUSH)(COLOR_xxx + 1)
    else if (g_active && g_remap && br && !IsMonoDC(dc)) br = DarkBrushFor(br);
    return FillRect_Original(dc, rc, br);
}

// Текст и FillSolidRect (MFC заливает прямоугольники через ExtTextOut с ETO_OPAQUE):
// цвета подменяем только на время вызова, чтобы не испортить маски
struct ScopedTextColors {
    HDC dc;
    COLORREF t, b;
    bool ct = false, cb = false;
    explicit ScopedTextColors(HDC d) : dc(d) {
        if (!g_active || !g_remap || IsMonoDC(dc)) return;
        t = GetTextColor(dc);
        b = GetBkColor(dc);
        COLORREF t2 = MapText(t), b2 = MapBg(b);
        if (t2 != t) { SetTextColor(dc, t2); ct = true; }
        if (b2 != b) { SetBkColor(dc, b2); cb = true; }
    }
    ~ScopedTextColors() {
        if (ct) SetTextColor(dc, t);
        if (cb) SetBkColor(dc, b);
    }
};

using ExtTextOutW_t = BOOL(WINAPI*)(HDC, int, int, UINT, const RECT*, LPCWSTR, UINT, const INT*);
static ExtTextOutW_t ExtTextOutW_Original;
BOOL WINAPI ExtTextOutW_Hook(HDC dc, int x, int y, UINT o, const RECT* rc, LPCWSTR s, UINT n, const INT* dx) {
    ScopedTextColors sc(dc);
    return ExtTextOutW_Original(dc, x, y, o, rc, s, n, dx);
}

using ExtTextOutA_t = BOOL(WINAPI*)(HDC, int, int, UINT, const RECT*, LPCSTR, UINT, const INT*);
static ExtTextOutA_t ExtTextOutA_Original;
BOOL WINAPI ExtTextOutA_Hook(HDC dc, int x, int y, UINT o, const RECT* rc, LPCSTR s, UINT n, const INT* dx) {
    ScopedTextColors sc(dc);
    return ExtTextOutA_Original(dc, x, y, o, rc, s, n, dx);
}

using TextOutW_t = BOOL(WINAPI*)(HDC, int, int, LPCWSTR, int);
static TextOutW_t TextOutW_Original;
BOOL WINAPI TextOutW_Hook(HDC dc, int x, int y, LPCWSTR s, int n) {
    ScopedTextColors sc(dc);
    return TextOutW_Original(dc, x, y, s, n);
}

using TextOutA_t = BOOL(WINAPI*)(HDC, int, int, LPCSTR, int);
static TextOutA_t TextOutA_Original;
BOOL WINAPI TextOutA_Hook(HDC dc, int x, int y, LPCSTR s, int n) {
    ScopedTextColors sc(dc);
    return TextOutA_Original(dc, x, y, s, n);
}

using DrawTextW_t = int(WINAPI*)(HDC, LPCWSTR, int, LPRECT, UINT);
static DrawTextW_t DrawTextW_Original;
int WINAPI DrawTextW_Hook(HDC dc, LPCWSTR s, int n, LPRECT rc, UINT f) {
    ScopedTextColors sc(dc);
    return DrawTextW_Original(dc, s, n, rc, f);
}

using DrawTextExW_t = int(WINAPI*)(HDC, LPWSTR, int, LPRECT, UINT, LPDRAWTEXTPARAMS);
static DrawTextExW_t DrawTextExW_Original;
int WINAPI DrawTextExW_Hook(HDC dc, LPWSTR s, int n, LPRECT rc, UINT f, LPDRAWTEXTPARAMS p) {
    ScopedTextColors sc(dc);
    return DrawTextExW_Original(dc, s, n, rc, f, p);
}

using GdiGradientFill_t = BOOL(WINAPI*)(HDC, PTRIVERTEX, ULONG, PVOID, ULONG, ULONG);
static GdiGradientFill_t GdiGradientFill_Original;
BOOL WINAPI GdiGradientFill_Hook(HDC dc, PTRIVERTEX v, ULONG nv, PVOID mesh, ULONG nm, ULONG mode) {
    if (!g_active || !g_remap || !v || nv == 0 || nv > 64 || IsMonoDC(dc))
        return GdiGradientFill_Original(dc, v, nv, mesh, nm, mode);
    TRIVERTEX copy[64];
    for (ULONG i = 0; i < nv; i++) {
        copy[i] = v[i];
        COLORREF c = MapBg(RGB(v[i].Red >> 8, v[i].Green >> 8, v[i].Blue >> 8));
        copy[i].Red = (COLOR16)(GetRValue(c) << 8);
        copy[i].Green = (COLOR16)(GetGValue(c) << 8);
        copy[i].Blue = (COLOR16)(GetBValue(c) << 8);
    }
    return GdiGradientFill_Original(dc, copy, nv, mesh, nm, mode);
}

// --- GDI+ (грузится программой позже, ставим перехваты при загрузке gdiplus.dll)
using GpStatus = int;
using GdipCreateSolidFill_t = GpStatus(WINAPI*)(DWORD, void**);
using GdipSetSolidFillColor_t = GpStatus(WINAPI*)(void*, DWORD);
using GdipCreatePen1_t = GpStatus(WINAPI*)(DWORD, float, int, void**);
using GdipSetPenColor_t = GpStatus(WINAPI*)(void*, DWORD);
using GdipCreateLineBrushFromRect_t = GpStatus(WINAPI*)(const void*, DWORD, DWORD, int, int, void**);
using GdipCreateLineBrush_t = GpStatus(WINAPI*)(const void*, const void*, DWORD, DWORD, int, void**);
using GdipGraphicsClear_t = GpStatus(WINAPI*)(void*, DWORD);

static GdipCreateSolidFill_t GdipCreateSolidFill_Original;
static GdipSetSolidFillColor_t GdipSetSolidFillColor_Original;
static GdipCreatePen1_t GdipCreatePen1_Original;
static GdipSetPenColor_t GdipSetPenColor_Original;
static GdipCreateLineBrushFromRect_t GdipCreateLineBrushFromRect_Original, GdipCreateLineBrushFromRectI_Original;
static GdipCreateLineBrush_t GdipCreateLineBrush_Original, GdipCreateLineBrushI_Original;
static GdipGraphicsClear_t GdipGraphicsClear_Original;

GpStatus WINAPI GdipCreateSolidFill_Hook(DWORD c, void** b) { return GdipCreateSolidFill_Original(MapArgbFill(c), b); }
GpStatus WINAPI GdipSetSolidFillColor_Hook(void* b, DWORD c) { return GdipSetSolidFillColor_Original(b, MapArgbFill(c)); }
GpStatus WINAPI GdipCreatePen1_Hook(DWORD c, float w, int u, void** p) { return GdipCreatePen1_Original(MapArgbLine(c), w, u, p); }
GpStatus WINAPI GdipSetPenColor_Hook(void* p, DWORD c) { return GdipSetPenColor_Original(p, MapArgbLine(c)); }
GpStatus WINAPI GdipCreateLineBrushFromRect_Hook(const void* r, DWORD c1, DWORD c2, int m, int w, void** b) {
    return GdipCreateLineBrushFromRect_Original(r, MapArgbFill(c1), MapArgbFill(c2), m, w, b);
}
GpStatus WINAPI GdipCreateLineBrushFromRectI_Hook(const void* r, DWORD c1, DWORD c2, int m, int w, void** b) {
    return GdipCreateLineBrushFromRectI_Original(r, MapArgbFill(c1), MapArgbFill(c2), m, w, b);
}
GpStatus WINAPI GdipCreateLineBrush_Hook(const void* p1, const void* p2, DWORD c1, DWORD c2, int w, void** b) {
    return GdipCreateLineBrush_Original(p1, p2, MapArgbFill(c1), MapArgbFill(c2), w, b);
}
GpStatus WINAPI GdipCreateLineBrushI_Hook(const void* p1, const void* p2, DWORD c1, DWORD c2, int w, void** b) {
    return GdipCreateLineBrushI_Original(p1, p2, MapArgbFill(c1), MapArgbFill(c2), w, b);
}
GpStatus WINAPI GdipGraphicsClear_Hook(void* g, DWORD c) { return GdipGraphicsClear_Original(g, MapArgbFill(c)); }

static volatile LONG g_gdipHooked;

template <typename T>
static void HookExport(HMODULE m, const char* name, void* hook, T* original) {
    if (void* f = (void*)GetProcAddress(m, name)) Wh_SetFunctionHook(f, hook, (void**)original);
}

// Возвращает true, если поставили перехваты (их ещё нужно применить)
static bool HookGdiplus() {
    HMODULE m = GetModuleHandleW(L"gdiplus.dll");
    if (!m || InterlockedExchange(&g_gdipHooked, 1)) return false;
    HookExport(m, "GdipCreateSolidFill", (void*)GdipCreateSolidFill_Hook, &GdipCreateSolidFill_Original);
    HookExport(m, "GdipSetSolidFillColor", (void*)GdipSetSolidFillColor_Hook, &GdipSetSolidFillColor_Original);
    HookExport(m, "GdipCreatePen1", (void*)GdipCreatePen1_Hook, &GdipCreatePen1_Original);
    HookExport(m, "GdipSetPenColor", (void*)GdipSetPenColor_Hook, &GdipSetPenColor_Original);
    HookExport(m, "GdipCreateLineBrushFromRect", (void*)GdipCreateLineBrushFromRect_Hook, &GdipCreateLineBrushFromRect_Original);
    HookExport(m, "GdipCreateLineBrushFromRectI", (void*)GdipCreateLineBrushFromRectI_Hook, &GdipCreateLineBrushFromRectI_Original);
    HookExport(m, "GdipCreateLineBrush", (void*)GdipCreateLineBrush_Hook, &GdipCreateLineBrush_Original);
    HookExport(m, "GdipCreateLineBrushI", (void*)GdipCreateLineBrushI_Hook, &GdipCreateLineBrushI_Original);
    HookExport(m, "GdipGraphicsClear", (void*)GdipGraphicsClear_Hook, &GdipGraphicsClear_Original);
    Wh_Log(L"GDI+ hooked");
    return true;
}

using LoadLibraryExW_t = HMODULE(WINAPI*)(LPCWSTR, HANDLE, DWORD);
static LoadLibraryExW_t LoadLibraryExW_Original;
HMODULE WINAPI LoadLibraryExW_Hook(LPCWSTR name, HANDLE file, DWORD flags) {
    HMODULE r = LoadLibraryExW_Original(name, file, flags);
    if (r && !g_gdipHooked && g_remap && HookGdiplus()) Wh_ApplyHookOperations();
    return r;
}

// ---------------------------------------------------------------- подклассы окон

enum Kind : DWORD_PTR {
    K_OTHER = 0,
    K_LISTVIEW,
    K_TREEVIEW,
    K_EDIT,
    K_DIALOG,
};
static const UINT_PTR kSubclassId = 0x4E534452;  // 'NSDR'
static UINT g_msgDetach;

static SRWLOCK g_lock = SRWLOCK_INIT;
static std::unordered_set<HWND> g_windows;
static std::unordered_map<DWORD, HHOOK> g_threadHooks;

static bool ClassIs(HWND h, PCWSTR name) {
    wchar_t cls[64];
    return GetClassNameW(h, cls, 64) && lstrcmpiW(cls, name) == 0;
}

// Кисть фона класса: если это системный цвет — вернём нашу тёмную
static HBRUSH ClassDarkBrush(HWND h) {
    UINT_PTR hb = (UINT_PTR)GetClassLongPtrW(h, GCLP_HBRBACKGROUND);
    if (!hb) return nullptr;
    if (hb <= 31) return g_brush[hb - 1];
    if (!GetSysColorBrush_Original) return nullptr;
    for (int i = 0; i < 31; i++)
        if (g_brush[i] && (HBRUSH)hb == GetSysColorBrush_Original(i)) return g_brush[i];
    return nullptr;
}

static void ThemeControl(HWND h) {
    wchar_t cls[64] = {};
    GetClassNameW(h, cls, 64);
    LONG style = GetWindowLongW(h, GWL_STYLE);

    if (!(style & WS_CHILD)) {
        AllowDark(h);
        DarkTitleBar(h);
    }
    if (!lstrcmpiW(cls, WC_LISTVIEWW)) {
        AllowDark(h);
        SetWindowTheme(h, L"DarkMode_Explorer", nullptr);
        ListView_SetBkColor(h, g_bg);
        ListView_SetTextBkColor(h, g_bg);
        ListView_SetTextColor(h, g_text);
    } else if (!lstrcmpiW(cls, WC_TREEVIEWW)) {
        AllowDark(h);
        SetWindowTheme(h, L"DarkMode_Explorer", nullptr);
        TreeView_SetBkColor(h, g_bg);
        TreeView_SetTextColor(h, g_text);
        TreeView_SetLineColor(h, g_shadow);
    } else if (!lstrcmpiW(cls, WC_HEADERW)) {
        AllowDark(h);
        SetWindowTheme(h, L"ItemsView", nullptr);
    } else if (!lstrcmpiW(cls, WC_BUTTONW)) {
        LONG t = style & BS_TYPEMASK;
        if (t == BS_CHECKBOX || t == BS_AUTOCHECKBOX || t == BS_RADIOBUTTON || t == BS_AUTORADIOBUTTON ||
            t == BS_3STATE || t == BS_AUTO3STATE || t == BS_GROUPBOX) {
            SetWindowTheme(h, L"", L"");  // классический вид, зато цвет текста берётся из WM_CTLCOLOR*
        } else {
            AllowDark(h);
            SetWindowTheme(h, L"DarkMode_Explorer", nullptr);
        }
    } else if (!lstrcmpiW(cls, WC_EDITW) || !lstrcmpiW(cls, WC_COMBOBOXW)) {
        AllowDark(h);
        SetWindowTheme(h, L"DarkMode_CFD", nullptr);
    } else if (!lstrcmpiW(cls, WC_LISTBOXW) || !lstrcmpiW(cls, L"ComboLBox") ||
               !lstrcmpiW(cls, WC_SCROLLBARW) || !lstrcmpiW(cls, TOOLTIPS_CLASSW)) {
        AllowDark(h);
        SetWindowTheme(h, L"DarkMode_Explorer", nullptr);
    } else if (!lstrcmpiW(cls, STATUSCLASSNAMEW) || !lstrcmpiW(cls, TOOLBARCLASSNAMEW) ||
               !lstrcmpiW(cls, WC_TABCONTROLW)) {
        SetWindowTheme(h, L"", L"");  // рисуются системными цветами, а их мы подменили
    } else if (!lstrcmpiW(cls, REBARCLASSNAMEW)) {
        SetWindowTheme(h, L"", L"");
        SendMessageW(h, RB_SETBKCOLOR, 0, g_panel);
        SendMessageW(h, RB_SETTEXTCOLOR, 0, g_text);
    }
}

static LRESULT CtlColor(UINT msg, WPARAM wp, LPARAM lp) {
    HDC dc = (HDC)wp;
    HWND ctl = (HWND)lp;
    SetTextColor(dc, IsWindowEnabled(ctl) ? g_text : g_gray);
    bool field = msg == WM_CTLCOLOREDIT || msg == WM_CTLCOLORLISTBOX ||
                 (msg == WM_CTLCOLORSTATIC && ClassIs(ctl, WC_EDITW));
    SetBkColor(dc, field ? g_bg : g_panel);
    return (LRESULT)(field ? g_brBg : g_brPanel);
}

// Если программа переподключила обработчик родителя поверх нашего, поля ввода получают от неё
// светлую кисть. Тогда встаём поверх неё сами (классический сабклассинг) и отвечаем за цвет полей.
static const wchar_t kOuterProp[] = L"NetSupportDarkOuterProc";
static volatile LONG g_pinned;

LRESULT CALLBACK OuterProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    WNDPROC old = (WNDPROC)GetPropW(h, kOuterProp);
    if (g_active) {
        if (msg == WM_CTLCOLOREDIT || msg == WM_CTLCOLORLISTBOX ||
            (msg == WM_CTLCOLORSTATIC && ClassIs((HWND)lp, WC_EDITW)))
            return CtlColor(msg, wp, lp);
        // Таблица (режим «Подробно»): NetSupport задаёт цвета строк через custom draw — затемняем их
        if (msg == WM_NOTIFY && g_remap && lp) {
            auto* hdr = (NMHDR*)lp;
            if (hdr->code == NM_CUSTOMDRAW && ClassIs(hdr->hwndFrom, WC_LISTVIEWW)) {
                LRESULT r = old ? CallWindowProcW(old, h, msg, wp, lp) : 0;
                auto* cd = (NMLVCUSTOMDRAW*)lp;
                DWORD st = cd->nmcd.dwDrawStage;
                if (st == CDDS_ITEMPREPAINT || st == (CDDS_ITEMPREPAINT | CDDS_SUBITEM)) {
                    if (cd->clrTextBk != CLR_DEFAULT && cd->clrTextBk != CLR_NONE) cd->clrTextBk = MapBg(cd->clrTextBk);
                    if (cd->clrText != CLR_DEFAULT && cd->clrText != CLR_NONE) cd->clrText = MapText(cd->clrText);
                    if (cd->clrFace != CLR_DEFAULT && cd->clrFace != CLR_NONE) cd->clrFace = MapBg(cd->clrFace);
                }
                return r;
            }
        }
    }
    if (msg == WM_NCDESTROY) RemovePropW(h, kOuterProp);
    return old ? CallWindowProcW(old, h, msg, wp, lp) : DefWindowProcW(h, msg, wp, lp);
}

static void EnsureOuter(HWND parent) {
    if (!parent || GetPropW(parent, kOuterProp)) return;
    if ((WNDPROC)GetWindowLongPtrW(parent, GWLP_WNDPROC) == OuterProc) return;
    // Этот обработчик нельзя безопасно снять, поэтому модуль остаётся в памяти до закрытия программы
    if (!InterlockedExchange(&g_pinned, 1)) {
        HMODULE self;
        GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
                           (LPCWSTR)&OuterProc, &self);
    }
    WNDPROC old = (WNDPROC)GetWindowLongPtrW(parent, GWLP_WNDPROC);
    SetPropW(parent, kOuterProp, (HANDLE)old);
    SetWindowLongPtrW(parent, GWLP_WNDPROC, (LONG_PTR)OuterProc);
}

// Поля ввода, которые всё равно остаются светлыми: после отрисовки переворачиваем яркость
// нейтральных пикселей (белый фон → тёмный, чёрный текст → светлый), цветные пиксели не трогаем.
static std::unordered_set<HWND> g_filterEdits;  // поля, которым нужна перекраска
static std::unordered_set<HWND> g_checkedEdits;  // поля, которые уже проверили

// mode: 0 — только измерить яркость, 1 — перекрасить. Возвращает среднюю яркость (0..1)
static double ProcessPixels(HWND h, const RECT& area, int mode) {
    RECT rc;
    GetClientRect(h, &rc);
    if (!IntersectRect(&rc, &rc, &area)) return 0;
    int w = rc.right - rc.left, ht = rc.bottom - rc.top;
    if (w <= 0 || ht <= 0) return 0;
    HDC dc = GetDC(h);
    if (!dc) return 0;
    BITMAPINFO bi = {};
    bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
    bi.bmiHeader.biWidth = w;
    bi.bmiHeader.biHeight = -ht;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    HBITMAP bmp = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    double avg = 0;
    if (bmp && bits) {
        HDC mem = CreateCompatibleDC(dc);
        HGDIOBJ old = SelectObject(mem, bmp);
        BitBlt(mem, 0, 0, w, ht, dc, rc.left, rc.top, SRCCOPY);
        GdiFlush();
        BYTE* px = (BYTE*)bits;
        int n = w * ht;
        double sum = 0;
        for (int i = 0; i < n; i++) sum += (px[i * 4] + px[i * 4 + 1] + px[i * 4 + 2]) / 765.0;
        avg = sum / n;
        // Перекрашиваем, только если область ещё светлая: повторный вызов не вернёт её обратно
        if (mode == 1 && avg > 0.5) {
            for (int i = 0; i < n; i++, px += 4) {
                int b = px[0], g = px[1], r = px[2];
                int mx = r > g ? (r > b ? r : b) : (g > b ? g : b);
                int mn = r < g ? (r < b ? r : b) : (g < b ? g : b);
                if (mx - mn >= 120) continue;  // яркие цвета (выделение) оставляем
                double l = (r + g + b) / 3.0;
                double nl = (0.10 + (1 - l / 255.0) * 0.82) * 255;
                // сохраняем половину цветового сдвига — окантовка ClearType не «грязнится»
                auto ch = [&](int c) { int v = (int)(nl + (c - l) * 0.5 + 0.5); return (BYTE)(v < 0 ? 0 : v > 255 ? 255 : v); };
                px[0] = ch(b);
                px[1] = ch(g);
                px[2] = ch(r);
            }
            BitBlt(dc, rc.left, rc.top, w, ht, mem, 0, 0, SRCCOPY);
        }
        SelectObject(mem, old);
        DeleteDC(mem);
    }
    if (bmp) DeleteObject(bmp);
    ReleaseDC(h, dc);
    return avg;
}

static void AfterEditPaint(HWND h, const RECT& area) {
    if (!g_active || !g_remap) return;
    if (!g_checkedEdits.count(h)) {
        RECT all;
        GetClientRect(h, &all);
        g_checkedEdits.insert(h);
        if (ProcessPixels(h, all, 0) > 0.6) {
            g_filterEdits.insert(h);
            HideCaret(h);
            ProcessPixels(h, all, 1);
            ShowCaret(h);
        }
        return;
    }
    if (g_filterEdits.count(h)) {
        HideCaret(h);
        ProcessPixels(h, area, 1);
        ShowCaret(h);
    }
}

LRESULT CALLBACK SubclassProc(HWND h, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR kind) {
    if (msg == g_msgDetach) {
        RemoveWindowSubclass(h, SubclassProc, kSubclassId);
        return 1;
    }
    switch (msg) {
        case WM_NCDESTROY: {
            g_filterEdits.erase(h);
            g_checkedEdits.erase(h);
            LRESULT r = DefSubclassProc(h, msg, wp, lp);
            RemoveWindowSubclass(h, SubclassProc, kSubclassId);
            AcquireSRWLockExclusive(&g_lock);
            g_windows.erase(h);
            ReleaseSRWLockExclusive(&g_lock);
            return r;
        }
        case WM_CREATE: {
            LRESULT r = DefSubclassProc(h, msg, wp, lp);
            if (r != -1) ThemeControl(h);
            return r;
        }
        case WM_CTLCOLORDLG:
        case WM_CTLCOLORSTATIC:
        case WM_CTLCOLORBTN:
        case WM_CTLCOLOREDIT:
        case WM_CTLCOLORLISTBOX:
        case WM_CTLCOLORSCROLLBAR:
            if (msg == WM_CTLCOLORDLG) {
                SetTextColor((HDC)wp, g_text);
                SetBkColor((HDC)wp, g_panel);
                return (LRESULT)g_brPanel;
            }
            return CtlColor(msg, wp, lp);
        case WM_ERASEBKGND:
            if (kind != K_LISTVIEW && kind != K_TREEVIEW) {
                if (HBRUSH br = ClassDarkBrush(h)) {
                    RECT rc;
                    GetClientRect(h, &rc);
                    FillRect((HDC)wp, &rc, br);
                    return 1;
                }
            }
            break;
        case WM_PAINT:
            if (kind == K_LISTVIEW && g_active && !GetPropW(GetParent(h), kOuterProp)) {
                EnsureOuter(GetParent(h));
                InvalidateRect(h, nullptr, TRUE);
            }
            if (kind == K_EDIT && g_active) {
                if (!GetPropW(GetParent(h), kOuterProp)) EnsureOuter(GetParent(h));
                RECT upd;
                if (!GetUpdateRect(h, &upd, FALSE)) GetClientRect(h, &upd);
                LRESULT r = DefSubclassProc(h, msg, wp, lp);
                AfterEditPaint(h, upd);
                return r;
            }
            break;
        // Поле рисует текст сразу при вводе — после таких сообщений перерисуем его целиком
        case WM_CHAR:
        case WM_KEYDOWN:
        case WM_KEYUP:
        case WM_PASTE:
        case WM_CUT:
        case WM_CLEAR:
        case WM_UNDO:
        case WM_SETFOCUS:
        case WM_KILLFOCUS:
        case WM_LBUTTONDOWN:
        case WM_LBUTTONUP:
        case WM_LBUTTONDBLCLK:
        case WM_MOUSEMOVE:
        case EM_SETSEL:
        case EM_REPLACESEL:
            if (kind == K_EDIT && g_filterEdits.count(h)) {
                LRESULT r = DefSubclassProc(h, msg, wp, lp);
                if (msg != WM_MOUSEMOVE || (wp & MK_LBUTTON)) InvalidateRect(h, nullptr, FALSE);
                return r;
            }
            break;
        case WM_NOTIFY:
            // Цвет текста в заголовках колонок списка
            if (kind == K_LISTVIEW) {
                auto cd = (LPNMCUSTOMDRAW)lp;
                if (cd->hdr.code == NM_CUSTOMDRAW && cd->hdr.hwndFrom == ListView_GetHeader(h)) {
                    if (cd->dwDrawStage == CDDS_PREPAINT) return CDRF_NOTIFYITEMDRAW;
                    if (cd->dwDrawStage == CDDS_ITEMPREPAINT) {
                        SetTextColor(cd->hdc, g_text);
                        return CDRF_DODEFAULT;
                    }
                }
            }
            break;
        // Программа может сама перекрасить список обратно в светлый — не даём
        case LVM_SETBKCOLOR:
        case LVM_SETTEXTBKCOLOR:
            if (kind == K_LISTVIEW) lp = g_bg;
            break;
        case LVM_SETTEXTCOLOR:
            if (kind == K_LISTVIEW) lp = g_text;
            break;
        case TVM_SETBKCOLOR:
            if (kind == K_TREEVIEW) lp = g_bg;
            break;
        case TVM_SETTEXTCOLOR:
            if (kind == K_TREEVIEW) lp = g_text;
            break;
    }
    return DefSubclassProc(h, msg, wp, lp);
}

static void Attach(HWND h) {
    wchar_t cls[64] = {};
    GetClassNameW(h, cls, 64);
    DWORD_PTR kind = K_OTHER;
    if (!lstrcmpiW(cls, WC_LISTVIEWW)) kind = K_LISTVIEW;
    else if (!lstrcmpiW(cls, WC_TREEVIEWW)) kind = K_TREEVIEW;
    else if (!lstrcmpiW(cls, WC_EDITW)) kind = K_EDIT;
    else if (!lstrcmpiW(cls, L"#32770")) kind = K_DIALOG;
    if (SetWindowSubclass(h, SubclassProc, kSubclassId, kind)) {
        AcquireSRWLockExclusive(&g_lock);
        g_windows.insert(h);
        ReleaseSRWLockExclusive(&g_lock);
    }
}

// ---------------------------------------------------------------- перехват создания окон

LRESULT CALLBACK CbtProc(int code, WPARAM wp, LPARAM lp) {
    if (code == HCBT_CREATEWND && g_active) Attach((HWND)wp);
    return CallNextHookEx(nullptr, code, wp, lp);
}

static void HookThread(DWORD tid) {
    AcquireSRWLockExclusive(&g_lock);
    bool have = g_threadHooks.count(tid) != 0;
    ReleaseSRWLockExclusive(&g_lock);
    if (have) return;
    HHOOK hk = SetWindowsHookExW(WH_CBT, CbtProc, nullptr, tid);
    AcquireSRWLockExclusive(&g_lock);
    g_threadHooks[tid] = hk;  // nullptr тоже запоминаем, чтобы не пробовать снова
    ReleaseSRWLockExclusive(&g_lock);
}

using CreateWindowExW_t = HWND(WINAPI*)(DWORD, LPCWSTR, LPCWSTR, DWORD, int, int, int, int, HWND, HMENU, HINSTANCE, LPVOID);
using CreateWindowExA_t = HWND(WINAPI*)(DWORD, LPCSTR, LPCSTR, DWORD, int, int, int, int, HWND, HMENU, HINSTANCE, LPVOID);
static CreateWindowExW_t CreateWindowExW_Original;
static CreateWindowExA_t CreateWindowExA_Original;

HWND WINAPI CreateWindowExW_Hook(DWORD ex, LPCWSTR cls, LPCWSTR name, DWORD style, int x, int y, int w, int hgt,
                                 HWND parent, HMENU menu, HINSTANCE inst, LPVOID param) {
    if (g_active) HookThread(GetCurrentThreadId());
    return CreateWindowExW_Original(ex, cls, name, style, x, y, w, hgt, parent, menu, inst, param);
}

HWND WINAPI CreateWindowExA_Hook(DWORD ex, LPCSTR cls, LPCSTR name, DWORD style, int x, int y, int w, int hgt,
                                 HWND parent, HMENU menu, HINSTANCE inst, LPVOID param) {
    if (g_active) HookThread(GetCurrentThreadId());
    return CreateWindowExA_Original(ex, cls, name, style, x, y, w, hgt, parent, menu, inst, param);
}

static void HookExistingThreads() {
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    if (snap == INVALID_HANDLE_VALUE) return;
    THREADENTRY32 te = {};
    te.dwSize = sizeof(te);
    DWORD pid = GetCurrentProcessId();
    for (BOOL ok = Thread32First(snap, &te); ok; ok = Thread32Next(snap, &te))
        if (te.th32OwnerProcessID == pid) HookThread(te.th32ThreadID);
    CloseHandle(snap);
}

static BOOL CALLBACK FindOwnWindow(HWND h, LPARAM lp) {
    DWORD pid = 0;
    GetWindowThreadProcessId(h, &pid);
    if (pid == GetCurrentProcessId() && IsWindowVisible(h)) {
        *(bool*)lp = true;
        return FALSE;
    }
    return TRUE;
}

// ---------------------------------------------------------------- Windhawk

BOOL Wh_ModInit() {
    Wh_Log(L"NetSupport dark: init");
    g_msgDetach = RegisterWindowMessageW(L"NetSupportDarkDetach");
    LoadPalette();
    InitDarkMode();

    Wh_SetFunctionHook((void*)GetSysColor, (void*)GetSysColor_Hook, (void**)&GetSysColor_Original);
    Wh_SetFunctionHook((void*)GetSysColorBrush, (void*)GetSysColorBrush_Hook, (void**)&GetSysColorBrush_Original);
    Wh_SetFunctionHook((void*)CreateWindowExW, (void*)CreateWindowExW_Hook, (void**)&CreateWindowExW_Original);
    Wh_SetFunctionHook((void*)CreateWindowExA, (void*)CreateWindowExA_Hook, (void**)&CreateWindowExA_Original);
    Wh_SetFunctionHook((void*)FillRect, (void*)FillRect_Hook, (void**)&FillRect_Original);

    if (g_remap) {
        Wh_SetFunctionHook((void*)CreateSolidBrush, (void*)CreateSolidBrush_Hook, (void**)&CreateSolidBrush_Original);
        Wh_SetFunctionHook((void*)GetStockObject, (void*)GetStockObject_Hook, (void**)&GetStockObject_Original);
        Wh_SetFunctionHook((void*)CreateBrushIndirect, (void*)CreateBrushIndirect_Hook, (void**)&CreateBrushIndirect_Original);
        Wh_SetFunctionHook((void*)CreatePen, (void*)CreatePen_Hook, (void**)&CreatePen_Original);
        Wh_SetFunctionHook((void*)SetDCBrushColor, (void*)SetDCBrushColor_Hook, (void**)&SetDCBrushColor_Original);
        Wh_SetFunctionHook((void*)ExtTextOutW, (void*)ExtTextOutW_Hook, (void**)&ExtTextOutW_Original);
        Wh_SetFunctionHook((void*)ExtTextOutA, (void*)ExtTextOutA_Hook, (void**)&ExtTextOutA_Original);
        Wh_SetFunctionHook((void*)TextOutW, (void*)TextOutW_Hook, (void**)&TextOutW_Original);
        Wh_SetFunctionHook((void*)TextOutA, (void*)TextOutA_Hook, (void**)&TextOutA_Original);
        Wh_SetFunctionHook((void*)DrawTextW, (void*)DrawTextW_Hook, (void**)&DrawTextW_Original);
        Wh_SetFunctionHook((void*)DrawTextExW, (void*)DrawTextExW_Hook, (void**)&DrawTextExW_Original);
        if (HMODULE gdi = GetModuleHandleW(L"gdi32.dll"))
            HookExport(gdi, "GdiGradientFill", (void*)GdiGradientFill_Hook, &GdiGradientFill_Original);
        if (HMODULE kb = GetModuleHandleW(L"kernelbase.dll"))
            HookExport(kb, "LoadLibraryExW", (void*)LoadLibraryExW_Hook, &LoadLibraryExW_Original);
        HookGdiplus();  // если GDI+ уже загружен
    }

    return TRUE;
}

// Вызывается, когда перехваты уже установлены
void Wh_ModAfterInit() {
    g_active = true;
    HookExistingThreads();

    bool already = false;
    EnumWindows(FindOwnWindow, (LPARAM)&already);
    if (already) Wh_Log(L"NetSupport Control уже был открыт: перезапустите его, чтобы тема применилась полностью");
}

void Wh_ModSettingsChanged() {
    LoadPalette();
    AcquireSRWLockShared(&g_lock);
    std::unordered_set<HWND> wins = g_windows;
    ReleaseSRWLockShared(&g_lock);
    for (HWND h : wins) {
        if (!(GetWindowLongW(h, GWL_STYLE) & WS_CHILD))
            RedrawWindow(h, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN);
    }
}

void Wh_ModUninit() {
    g_active = false;

    AcquireSRWLockExclusive(&g_lock);
    std::unordered_map<DWORD, HHOOK> hooks;
    hooks.swap(g_threadHooks);
    std::unordered_set<HWND> wins = g_windows;
    ReleaseSRWLockExclusive(&g_lock);

    for (auto& kv : hooks)
        if (kv.second) UnhookWindowsHookEx(kv.second);

    // Подкласс можно снять только из потока окна — просим окно сделать это само
    for (HWND h : wins) {
        DWORD_PTR res;
        SendMessageTimeoutW(h, g_msgDetach, 0, 0, SMTO_BLOCK | SMTO_ABORTIFHUNG, 2000, &res);
    }
    Wh_Log(L"NetSupport dark: выключен, перезапустите NetSupport Control");
}
