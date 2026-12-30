// The Windows side of the pet: a see-through window that floats over everything, the pointer, the
// menu, the settings and the sound. It holds no behaviour; Blood decides what happens and calls
// these functions each frame.
//
// Points are pixels divided by the main screen's scale, with y up from that screen's bottom.
#include "drop_glsl.h"  // before windows.h, whose macros for `far`, `min` and `max` would garble it
#include "shared.h"
#ifndef UNICODE
#define UNICODE
#define _UNICODE
#endif
#define COBJMACROS
#include <windows.h>
#include <windowsx.h>
#include <audioclient.h>
#include <commctrl.h>
#include <dwmapi.h>
#include <mmdeviceapi.h>

static HWND gPet, gMenu, gSettings;

static WCHAR *wide(const char *s) {
    int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, NULL, 0);
    WCHAR *out = malloc((size_t)n * sizeof(WCHAR));
    MultiByteToWideChar(CP_UTF8, 0, s, -1, out, n);
    return out;
}

// There is no console to print to.
static void complain(const char *what, const char *why) {
    char text[1400];
    snprintf(text, sizeof text, "Sorry, %s.\n\n%s", what, why);
    WCHAR *w = wide(text);
    MessageBoxW(NULL, w, L"Drop", MB_OK | MB_ICONERROR);
    free(w);
}

#include "bubble.h"
#include "drop_gl.h"

static double gSize, gScale = 1;
static bool gDown, gPressed, gRight;
static int gChosen;
static POINT gPressedAt;

static int px(double points) { return (int)lround(points * gScale); }
// Where y is flipped. Any fixed height would do for every screen, as pixels count from one corner
// of the main screen; this one puts 0 at its bottom.
static int mainHeight(void) { return GetSystemMetrics(SM_CYSCREEN); }

static HFONT font(const WCHAR *name, double points, int weight, bool grey) {
    return CreateFontW(-px(points), 0, 0, 0, weight, 0, 0, 0, DEFAULT_CHARSET, 0, 0,
                       grey ? ANTIALIASED_QUALITY : CLEARTYPE_QUALITY, 0, name);
}

static bool darkMode(void) {
    DWORD light = 1, size = sizeof light;
    RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                 L"AppsUseLightTheme", RRF_RT_REG_DWORD, NULL, &light, &size);
    return !light;
}

// ---- Drawing

static void *fromDriver(const char *name) {
    // Some drivers answer -1 or a small number instead of NULL. No function lives in the first 64 KB.
    void *f = (void *)wglGetProcAddress(name);
    return (uintptr_t)f + 1 > 0x10000 ? f : NULL;
}

static void *findCall(const char *name) {
    // Windows hands out the oldest functions from the library and the rest from the driver.
    void *f = fromDriver(name);
    return f ? f : (void *)GetProcAddress(GetModuleHandleW(L"opengl32.dll"), name);
}

static bool openContext(void) {
    // Everything is drawn off screen; OpenGL just needs some window to belong to.
    HWND w = CreateWindowW(L"STATIC", L"", WS_POPUP, 0, 0, 1, 1, NULL, NULL, NULL, NULL);
    HDC dc = GetDC(w);
    PIXELFORMATDESCRIPTOR d = {.nSize = sizeof d, .nVersion = 1, .dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL,
                               .iPixelType = PFD_TYPE_RGBA, .cColorBits = 32};
    HGLRC first = SetPixelFormat(dc, ChoosePixelFormat(dc, &d), &d) ? wglCreateContext(dc) : NULL;
    if (first && wglMakeCurrent(dc, first)) {
        // The first context may be an old version; it is only there to find this function.
        typedef HGLRC(WINAPI * Create)(HDC, HGLRC, const int *);
        Create create = (Create)fromDriver("wglCreateContextAttribsARB");
        const int version[] = {0x2091, 3, 0x2092, 3, 0x9126, 1, 0x2094, 2, 0};  // 3.3, core, nothing outdated
        HGLRC c = create ? create(dc, NULL, version) : NULL;
        if (c && wglMakeCurrent(dc, c)) {
            wglDeleteContext(first);
            return true;
        }
    }
    complain("Drop can't draw on this computer", "Its graphics driver has no OpenGL 3.3. Updating the driver may help.");
    return false;
}

// Anything painted by GDI needs a picture in memory.
static HDC canvas(int w, int h, uint8_t **bits, HBITMAP *bitmap) {
    BITMAPINFO info = {.bmiHeader = {.biSize = sizeof(BITMAPINFOHEADER), .biWidth = w, .biHeight = -h, .biPlanes = 1, .biBitCount = 32}};
    HDC dc = CreateCompatibleDC(NULL);
    *bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, (void **)bits, NULL, 0);
    SelectObject(dc, *bitmap);
    return dc;
}

static Words drawWords(const char *text) {
    HFONT f = font(L"Segoe UI Semibold", 14, FW_SEMIBOLD, true);
    WCHAR *w = wide(text);
    HDC measure = CreateCompatibleDC(NULL);
    HGDIOBJ was = SelectObject(measure, f);
    RECT r = {0, 0, px(BUBBLE_WIDEST), 0};
    DrawTextW(measure, w, -1, &r, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
    SelectObject(measure, was);
    DeleteDC(measure);
    Words m = {calloc((size_t)r.right * (size_t)r.bottom, 1), r.right, r.bottom};
    uint8_t *bits;
    HBITMAP bitmap;
    HDC dc = canvas(m.w, m.h, &bits, &bitmap);
    SelectObject(dc, f);
    SetTextColor(dc, RGB(255, 255, 255));
    SetBkMode(dc, TRANSPARENT);
    DrawTextW(dc, w, -1, &r, DT_CENTER | DT_WORDBREAK | DT_NOPREFIX);
    GdiFlush();
    for (int i = 0; i < m.w * m.h; i++) m.cover[i] = bits[4 * i + 1];
    DeleteDC(dc);
    DeleteObject(bitmap);
    DeleteObject(f);
    free(w);
    return m;
}

// ---- The window

static void closeMenu(void) { if (gMenu) ShowWindow(gMenu, SW_HIDE); }

// A click anywhere else closes the menu. Windows may refuse to make the menu the active window, so
// waiting for it to stop being active isn't enough. The pet's own clicks are handled in `onPet`.
static void closeMenuOnClick(void) {
    if (!gMenu || !IsWindowVisible(gMenu)) return;
    if (!((GetAsyncKeyState(VK_LBUTTON) | GetAsyncKeyState(VK_RBUTTON) | GetAsyncKeyState(VK_MBUTTON)) & 0x8000)) return;
    POINT at;
    GetCursorPos(&at);
    HWND under = WindowFromPoint(at);
    if (under != gMenu && under != gPet) closeMenu();
}

static LRESULT CALLBACK onPet(HWND w, UINT message, WPARAM a, LPARAM b) {
    switch (message) {
    case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
    case WM_SETCURSOR: SetCursor(LoadCursor(NULL, IDC_ARROW)); return TRUE;
    case WM_LBUTTONDOWN:
        closeMenu();
        SetCapture(w);
        gDown = gPressed = true;
        GetCursorPos(&gPressedAt);
        return 0;
    case WM_LBUTTONUP: ReleaseCapture(); return 0;
    case WM_CAPTURECHANGED: gDown = false; return 0;  // also when another program takes over mid-drag
    case WM_RBUTTONUP:
        // Right-clicking again closes the menu instead of reopening it.
        if (gMenu && IsWindowVisible(gMenu)) closeMenu();
        else gRight = true;
        return 0;
    case WM_CLOSE: return 0;
    }
    return DefWindowProcW(w, message, a, b);
}

static void addClass(const WCHAR *name, WNDPROC proc, HBRUSH back, UINT style) {
    WNDCLASSW c = {.lpszClassName = name, .lpfnWndProc = proc, .hInstance = GetModuleHandleW(NULL),
                   .hCursor = LoadCursor(NULL, IDC_ARROW), .hbrBackground = back, .style = style};
    RegisterClassW(&c);
}

/// Open the window, `size` points square. Returns 0 on success.
int32_t pet_open(double size) {
    // One scale for every screen keeps points simple; Windows stretches the pet to suit the others.
    SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_SYSTEM_AWARE);
    gScale = GetDpiForSystem() / 96.0;
    gSize = size;
    if (!openDrawing()) return 1;
    addClass(L"DropPet", onPet, NULL, 0);
    gPet = CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
                           L"DropPet", L"Drop", WS_POPUP, 0, 0, px(size), px(size), NULL, NULL, GetModuleHandleW(NULL), NULL);
    return gPet ? 0 : 1;
}

static void handle(MSG *m) {
    if (gSettings && IsDialogMessageW(gSettings, m)) return;  // Tab, arrows and Space
    TranslateMessage(m);
    DispatchMessageW(m);
}

static RECT workArea(void) {
    MONITORINFO info = {.cbSize = sizeof info};
    GetMonitorInfoW(MonitorFromWindow(gPet, IsWindowVisible(gPet) ? MONITOR_DEFAULTTONEAREST : MONITOR_DEFAULTTOPRIMARY), &info);
    return info.rcWork;
}
static BOOL CALLBACK addArea(HMONITOR m, HDC dc, LPRECT r, LPARAM all) {
    MONITORINFO info = {.cbSize = sizeof info};
    if (GetMonitorInfoW(m, &info)) UnionRect((RECT *)all, (RECT *)all, &info.rcWork);
    return TRUE;
}

/// Handle events for `wait` seconds, then report into `out`:
/// pointer x, y; button down; newly pressed; press x, y; menu choice or 0; screen left, bottom,
/// right, top; scale; newly right-clicked.
void pet_poll(double wait, double *out, size_t n) {
    if (n < 13) return;
    MSG m;
    for (ULONGLONG until = GetTickCount64() + (ULONGLONG)(wait * 1000);;) {
        while (PeekMessageW(&m, NULL, 0, 0, PM_REMOVE)) handle(&m);
        ULONGLONG now = GetTickCount64();
        if (now >= until) break;
        MsgWaitForMultipleObjectsEx(0, NULL, (DWORD)(until - now), QS_ALLINPUT, MWMO_INPUTAVAILABLE);
    }
    closeMenuOnClick();
    // It has no position while a password prompt or the lock screen is up; keep the last one.
    static POINT at;
    GetCursorPos(&at);
    RECT area = workArea();
    // A drag may cross to any screen.
    if (gDown) EnumDisplayMonitors(NULL, NULL, addArea, (LPARAM)&area);
    double k = gScale, high = mainHeight();
    double report[13] = {at.x / k, (high - at.y) / k, gDown, gPressed, gPressedAt.x / k, (high - gPressedAt.y) / k, gChosen,
                         area.left / k, (high - area.bottom) / k, area.right / k, (high - area.top) / k, k, gRight};
    memcpy(out, report, sizeof report);
    gPressed = gRight = false;
    gChosen = 0;
}

// Hold each frame until the screen is ready for another.
static void pace(void) {
    static LARGE_INTEGER rate, last;
    if (!rate.QuadPart) QueryPerformanceFrequency(&rate);
    LARGE_INTEGER now;
    for (int i = 0; i < 4; i++) {
        bool waited = DwmFlush() == S_OK;
        QueryPerformanceCounter(&now);
        double gone = (double)(now.QuadPart - last.QuadPart) / (double)rate.QuadPart;
        // 120 frames a second are plenty, and some systems don't wait at all.
        if (gone > 0.0075) break;
        if (!waited || i) Sleep(8);
    }
    last = now;
}

/// Move the window's corner to (x, y) and draw. `solid` lets the window take clicks; otherwise they
/// pass through to whatever is below.
void pet_show(const float *u, size_t n, const float *dots, size_t m, const double *edge, size_t en,
              double x, double y, bool solid) {
    static HDC dc;
    static HBITMAP bitmap;
    static uint8_t *bits;
    static int side;
    if (side != pictureSide(u)) {
        if (dc) {
            DeleteDC(dc);
            DeleteObject(bitmap);
        }
        side = pictureSide(u);
        dc = canvas(side, side, &bits, &bitmap);
    }
    LONG_PTR style = GetWindowLongPtrW(gPet, GWL_EXSTYLE);
    LONG_PTR want = solid ? style & ~(LONG_PTR)WS_EX_TRANSPARENT : style | WS_EX_TRANSPARENT;
    if (style != want) SetWindowLongPtrW(gPet, GWL_EXSTYLE, want);
    POINT at = {(LONG)lround(x * gScale), (LONG)lround(mainHeight() - (y + gSize) * gScale)}, from = {0, 0};
    if (drawPet(u, n, dots, m, bits)) {
        RECT area = workArea();
        double k = gScale;
        bool dark = darkMode();
        paintBubble(bits, side, k, (Pt){fmax(0, (area.left - at.x) / k), fmax(0, gSize - (area.bottom - at.y) / k)},
                    (Pt){fmin(gSize, (area.right - at.x) / k), fmin(gSize, gSize - (area.top - at.y) / k)},
                    dark ? (Ink){0.15f, 0.15f, 0.16f} : (Ink){0.98f, 0.98f, 0.98f}, dark ? (Ink){1, 1, 1} : (Ink){0.1f, 0.1f, 0.1f});
        SIZE size = {side, side};
        BLENDFUNCTION blend = {AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
        UpdateLayeredWindow(gPet, NULL, &at, &size, dc, &from, 0, &blend, ULW_ALPHA);
    }
    if (!IsWindowVisible(gPet)) ShowWindow(gPet, SW_SHOWNOACTIVATE);
    pace();
}

/// Windows doesn't slow down programs whose window can be seen.
void pet_busy(bool on) {}

// ---- The menu. A standard one runs its own event loop and would freeze the pet while open.

static Row gRows[MAX_ROWS];
static int gRowCount, gLit = -1;
static const double kMenuWide = 232, kRowHigh = 32, kRuleHigh = 11, kMenuPad = 6;

static double rowHigh(int i) { return gRows[i].title[0] ? kRowHigh : kRuleHigh; }
static double menuHigh(void) {
    double h = 2 * kMenuPad;
    for (int i = 0; i < gRowCount; i++) h += rowHigh(i);
    return h;
}
static int rowAt(int y) {
    double top = kMenuPad;
    for (int i = 0; i < gRowCount; i++) {
        if (y >= px(top) && y < px(top + rowHigh(i))) return gRows[i].act ? i : -1;
        top += rowHigh(i);
    }
    return -1;
}
static void light(int row) {
    if (row == gLit) return;
    gLit = row;
    InvalidateRect(gMenu, NULL, FALSE);
}
static void choose(int row) {
    if (row < 0 || row >= gRowCount || !gRows[row].act) return;
    gChosen = gRows[row].act;
    closeMenu();
}

// The nearest glyph in Windows' own icon font to each of Apple's symbols.
static WCHAR glyphFor(const char *symbol) {
    static const struct { const char *name; WCHAR glyph; } all[] = {
        {"timer", 0xE916}, {"play.fill", 0xE768}, {"pause.fill", 0xE769}, {"stop.fill", 0xE71A},
        {"forward.end.fill", 0xE893}, {"slider.horizontal.3", 0xE713}, {"power", 0xE7E8}};
    for (size_t i = 0; i < sizeof all / sizeof *all; i++)
        if (!strcmp(symbol, all[i].name)) return all[i].glyph;
    return L' ';
}

static void paintMenu(HWND w) {
    PAINTSTRUCT paint;
    HDC to = BeginPaint(w, &paint);
    RECT r;
    GetClientRect(w, &r);
    uint8_t *bits;
    HBITMAP bitmap;
    HDC dc = canvas(r.right, r.bottom, &bits, &bitmap);
    static HFONT words, bold, icons;
    static bool glyphs;  // whether this Windows has the icon font
    if (!words) {
        words = font(L"Segoe UI", 14, FW_NORMAL, false);
        bold = font(L"Segoe UI Semibold", 12, FW_SEMIBOLD, false);
        icons = font(L"Segoe MDL2 Assets", 14, FW_NORMAL, false);
        WCHAR face[LF_FACESIZE] = L"";
        SelectObject(dc, icons);
        GetTextFaceW(dc, LF_FACESIZE, face);
        glyphs = !wcscmp(face, L"Segoe MDL2 Assets");
    }
    bool dark = darkMode();
    COLORREF ink = dark ? RGB(255, 255, 255) : RGB(26, 26, 26), dim = dark ? RGB(170, 170, 170) : RGB(95, 95, 95);
    HBRUSH back = CreateSolidBrush(dark ? RGB(44, 44, 44) : RGB(249, 249, 249));
    HBRUSH lit = CreateSolidBrush(dark ? RGB(62, 62, 62) : RGB(234, 234, 234));
    FillRect(dc, &r, back);
    SetBkMode(dc, TRANSPARENT);
    double top = kMenuPad;
    for (int i = 0; i < gRowCount; i++) {
        const Row *row = &gRows[i];
        RECT line = {px(kMenuPad), px(top), r.right - px(kMenuPad), px(top + rowHigh(i))};
        top += rowHigh(i);
        if (!row->title[0]) {
            int y = (line.top + line.bottom) / 2;
            FillRect(dc, &(RECT){line.left + px(6), y, line.right - px(6), y + 1}, lit);
            continue;
        }
        if (i == gLit) FillRect(dc, &line, lit);
        WCHAR *title = wide(row->title);
        SetTextColor(dc, row->act ? ink : dim);
        line.left += px(9);
        if (row->act && glyphs) {
            WCHAR glyph = glyphFor(row->symbol);
            SelectObject(dc, icons);
            DrawTextW(dc, &glyph, 1, &line, DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
            line.left += px(27);
        }
        SelectObject(dc, row->act ? words : bold);
        DrawTextW(dc, title, -1, &line, DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
        free(title);
    }
    BitBlt(to, 0, 0, r.right, r.bottom, dc, 0, 0, SRCCOPY);
    SelectObject(dc, GetStockObject(SYSTEM_FONT));
    DeleteDC(dc);
    DeleteObject(bitmap);
    DeleteObject(back);
    DeleteObject(lit);
    EndPaint(w, &paint);
}

static LRESULT CALLBACK onMenu(HWND w, UINT message, WPARAM a, LPARAM b) {
    switch (message) {
    case WM_PAINT: paintMenu(w); return 0;
    case WM_ERASEBKGND: return 1;
    case WM_MOUSEMOVE: {
        TRACKMOUSEEVENT track = {.cbSize = sizeof track, .dwFlags = TME_LEAVE, .hwndTrack = w};
        TrackMouseEvent(&track);
        light(rowAt(GET_Y_LPARAM(b)));
        return 0;
    }
    case WM_MOUSELEAVE: light(-1); return 0;
    case WM_LBUTTONUP: choose(rowAt(GET_Y_LPARAM(b))); return 0;
    case WM_KEYDOWN:
        if (a == VK_ESCAPE) closeMenu();
        if (a == VK_RETURN || a == VK_SPACE) choose(gLit);
        if (a == VK_DOWN || a == VK_UP) {
            int step = a == VK_DOWN ? 1 : gRowCount - 1, i = gLit < 0 ? (a == VK_DOWN ? gRowCount - 1 : 0) : gLit;
            do i = (i + step) % gRowCount;
            while (!gRows[i].act);
            light(i);
        }
        return 0;
    }
    return DefWindowProcW(w, message, a, b);
}

/// Show `text` as the menu's rows. With `open` it appears at the pointer; without, it only updates
/// a menu that is already open.
void pet_menu(const char *text, size_t n, bool open) {
    if (!open && !(gMenu && IsWindowVisible(gMenu))) return;
    if (!gMenu) {
        addClass(L"DropMenu", onMenu, NULL, CS_DROPSHADOW);
        gMenu = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"DropMenu", L"Drop menu", WS_POPUP, 0, 0, 1, 1,
                                NULL, NULL, GetModuleHandleW(NULL), NULL);
        int rounded = 2;  // round corners, from Windows 11 on
        DwmSetWindowAttribute(gMenu, 33, &rounded, sizeof rounded);
    }
    Row rows[MAX_ROWS];
    int count = readRows(text, n, rows);
    bool same = sameRows(rows, count, gRows, gRowCount);
    if (same && !open && !memcmp(rows, gRows, sizeof(Row) * (size_t)count)) return;
    memcpy(gRows, rows, sizeof(Row) * (size_t)count);
    gRowCount = count;
    if (!same || open) gLit = -1;
    int w = px(kMenuWide), h = px(menuHigh());
    if (open) {
        POINT at;
        GetCursorPos(&at);
        RECT area = workArea();
        int x = at.x + w + px(8) < area.right ? at.x + px(4) : at.x - w - px(4);
        int y = at.y + h + px(8) < area.bottom ? at.y + px(4) : at.y - h - px(4);
        SetWindowPos(gMenu, HWND_TOPMOST, x, y < area.top ? area.top : y, w, h, SWP_SHOWWINDOW);
        SetForegroundWindow(gMenu);
    } else if (!same) {
        SetWindowPos(gMenu, NULL, 0, 0, w, h, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    }
    InvalidateRect(gMenu, NULL, FALSE);
}

// ---- The settings, one page per tab

static HWND gControls[MAX_KNOBS], gReadouts[MAX_KNOBS], gLabels[MAX_KNOBS], gTabs, gTips;
static int gPages[MAX_KNOBS], gPageCount;
static const WCHAR *kSaved = L"Software\\Drop";
#define STEPS 1000
enum { RESET_PAGE = 900, RESET_ALL = 901 };

static void showKnob(int i) {
    const Knob *k = &gKnobs[i];
    if (!gControls[i]) return;
    if (k->kind == TOGGLE) {
        SendMessageW(gControls[i], BM_SETCHECK, k->value > 0.5 ? BST_CHECKED : BST_UNCHECKED, 0);
        return;
    }
    LPARAM at = k->kind == WHOLE ? lround(k->value) : lround((k->value - k->lo) / (k->hi - k->lo) * STEPS);
    SendMessageW(gControls[i], TBM_SETPOS, TRUE, at);
    char text[32];
    writeKnob(k, text, sizeof text);
    SetWindowTextA(gReadouts[i], text);
}

static void changed(int i) {
    Knob *k = &gKnobs[i];
    if (k->kind == TOGGLE) {
        k->value = SendMessageW(gControls[i], BM_GETCHECK, 0, 0) == BST_CHECKED;
    } else {
        double at = (double)SendMessageW(gControls[i], TBM_GETPOS, 0, 0);
        k->value = k->kind == WHOLE ? at : k->lo + (k->hi - k->lo) * at / STEPS;
        char text[32];
        writeKnob(k, text, sizeof text);
        SetWindowTextA(gReadouts[i], text);
    }
    char value[40];
    snprintf(value, sizeof value, "%.10g", k->value);
    WCHAR *name = wide(k->label), *v = wide(value);
    RegSetKeyValueW(HKEY_CURRENT_USER, kSaved, name, REG_SZ, v, (DWORD)((wcslen(v) + 1) * sizeof(WCHAR)));
    free(name);
    free(v);
}

static void turnTo(int page) {
    for (int i = 0; i < gKnobCount; i++) {
        int how = gPages[i] == page ? SW_SHOW : SW_HIDE;
        if (gControls[i]) ShowWindow(gControls[i], how);
        if (gLabels[i]) ShowWindow(gLabels[i], how);
        if (gReadouts[i]) ShowWindow(gReadouts[i], how);
    }
}

static void reset(int page) {
    for (int i = 0; i < gKnobCount; i++) {
        if (page >= 0 && gPages[i] != page) continue;
        gKnobs[i].value = gKnobs[i].start;
        showKnob(i);
        WCHAR *name = wide(gKnobs[i].label);
        RegDeleteKeyValueW(HKEY_CURRENT_USER, kSaved, name);
        free(name);
    }
}

static LRESULT CALLBACK onSettings(HWND w, UINT message, WPARAM a, LPARAM b) {
    static POINT held;
    static bool moving;
    switch (message) {
    case WM_HSCROLL:
        for (int i = 0; i < gKnobCount; i++)
            if (gControls[i] == (HWND)b) changed(i);
        return 0;
    case WM_COMMAND: {
        int id = LOWORD(a);
        if (id == RESET_PAGE) reset(TabCtrl_GetCurSel(gTabs));
        else if (id == RESET_ALL) reset(-1);
        else if (id == IDCANCEL) ShowWindow(w, SW_HIDE);  // Escape
        else if (id >= 100 && id < 100 + gKnobCount && HIWORD(a) == BN_CLICKED) changed(id - 100);
        return 0;
    }
    case WM_NOTIFY:
        if (((NMHDR *)b)->code == TCN_SELCHANGE) turnTo(TabCtrl_GetCurSel(gTabs));
        return 0;
    case WM_CTLCOLORSTATIC: SetBkColor((HDC)a, GetSysColor(COLOR_WINDOW)); return (LRESULT)GetSysColorBrush(COLOR_WINDOW);
    // Windows normally runs its own event loop while a window is dragged, which would freeze the
    // pet. Moving it by hand avoids that.
    case WM_NCLBUTTONDOWN:
        if (a != HTCAPTION) break;
        SetForegroundWindow(w);
        SetCapture(w);
        moving = true;
        RECT r;
        GetWindowRect(w, &r);
        held = (POINT){GET_X_LPARAM(b) - r.left, GET_Y_LPARAM(b) - r.top};
        return 0;
    case WM_MOUSEMOVE:
        if (moving) {
            POINT at;
            GetCursorPos(&at);
            SetWindowPos(w, NULL, at.x - held.x, at.y - held.y, 0, 0, SWP_NOSIZE | SWP_NOZORDER);
        }
        return 0;
    case WM_LBUTTONUP: if (moving) ReleaseCapture(); return 0;
    case WM_CAPTURECHANGED: moving = false; return 0;
    case WM_CLOSE: ShowWindow(w, SW_HIDE); return 0;
    }
    return DefWindowProcW(w, message, a, b);
}

static HWND part(const WCHAR *kind, const char *text, DWORD style, double x, double y, double w, double h, int id) {
    static HFONT f;
    if (!f) f = font(L"Segoe UI", 12, FW_NORMAL, false);
    WCHAR *t = wide(text);
    HWND p = CreateWindowExW(0, kind, t, WS_CHILD | WS_VISIBLE | style, px(x), px(y), px(w), px(h), gSettings,
                             (HMENU)(intptr_t)id, GetModuleHandleW(NULL), NULL);
    free(t);
    SendMessageW(p, WM_SETFONT, (WPARAM)f, TRUE);
    return p;
}

static void addTip(HWND on, const char *text) {
    TOOLINFOW t = {.cbSize = TTTOOLINFOW_V1_SIZE, .uFlags = TTF_IDISHWND | TTF_SUBCLASS, .hwnd = gSettings, .uId = (UINT_PTR)on, .lpszText = wide(text)};
    SendMessageW(gTips, TTM_ADDTOOLW, 0, (LPARAM)&t);
    free(t.lpszText);
}

static void buildSettings(void) {
    // Ask for the modern look; without it the controls are drawn as in Windows 95.
    WCHAR system[MAX_PATH];
    GetSystemDirectoryW(system, MAX_PATH);
    ACTCTXW look = {.cbSize = sizeof look, .dwFlags = ACTCTX_FLAG_RESOURCE_NAME_VALID | ACTCTX_FLAG_ASSEMBLY_DIRECTORY_VALID,
                    .lpSource = L"shell32.dll", .lpAssemblyDirectory = system, .lpResourceName = MAKEINTRESOURCEW(124)};
    HANDLE context = CreateActCtxW(&look);
    ULONG_PTR cookie = 0;
    bool modern = context != INVALID_HANDLE_VALUE && ActivateActCtx(context, &cookie);
    INITCOMMONCONTROLSEX all = {sizeof all, ICC_BAR_CLASSES | ICC_TAB_CLASSES | ICC_STANDARD_CLASSES};
    InitCommonControlsEx(&all);

    const double width = 470, row = 29, head = 48, foot = 52;
    int rows = 0, tallest = 0;
    for (int i = 0; i < gKnobCount; i++) {
        if (i && strcmp(gKnobs[i].page, gKnobs[i - 1].page)) rows = 0;
        if (!gKnobs[i].absent && ++rows > tallest) tallest = rows;
    }
    double high = head + tallest * row + foot;
    DWORD style = WS_CAPTION | WS_SYSMENU | WS_POPUP;
    RECT r = {0, 0, px(width), px(high)};
    AdjustWindowRectEx(&r, style, FALSE, WS_EX_TOOLWINDOW);
    addClass(L"DropSettings", onSettings, GetSysColorBrush(COLOR_WINDOW), 0);
    gSettings = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_CONTROLPARENT, L"DropSettings", L"Drop Settings", style,
                                0, 0, r.right - r.left, r.bottom - r.top, NULL, NULL, GetModuleHandleW(NULL), NULL);
    gTips = CreateWindowExW(WS_EX_TOPMOST, TOOLTIPS_CLASSW, NULL, WS_POPUP | TTS_NOPREFIX | TTS_ALWAYSTIP, 0, 0, 0, 0, gSettings,
                            NULL, GetModuleHandleW(NULL), NULL);
    SendMessageW(gTips, TTM_SETMAXTIPWIDTH, 0, px(300));
    SendMessageW(gTips, TTM_SETDELAYTIME, TTDT_AUTOPOP, 20000);
    gTabs = part(WC_TABCONTROLW, "", WS_TABSTOP, 8, 8, width - 16, 26, 0);
    rows = 0;
    for (int i = 0; i < gKnobCount; i++) {
        const Knob *k = &gKnobs[i];
        // Settings arrive page by page.
        if (!i || strcmp(k->page, gKnobs[i - 1].page)) {
            WCHAR *name = wide(k->page);
            TCITEMW tab = {.mask = TCIF_TEXT, .pszText = name};
            SendMessageW(gTabs, TCM_INSERTITEMW, (WPARAM)gPageCount++, (LPARAM)&tab);
            free(name);
            rows = 0;
        }
        gPages[i] = gPageCount - 1;
        if (k->absent) continue;
        double y = head + row * rows++;
        gLabels[i] = part(L"STATIC", k->label, SS_RIGHT | SS_NOTIFY | SS_NOPREFIX, 12, y + 5, 118, 18, 0);
        if (k->kind == TOGGLE) {
            gControls[i] = part(L"BUTTON", k->label, WS_TABSTOP | BS_AUTOCHECKBOX, 146, y + 4, 17, 20, 100 + i);
        } else {
            gControls[i] = part(TRACKBAR_CLASSW, k->label, WS_TABSTOP | TBS_HORZ | TBS_NOTICKS, 138, y + 1, 254, 25, 100 + i);
            bool whole = k->kind == WHOLE;
            SendMessageW(gControls[i], TBM_SETRANGEMIN, FALSE, whole ? (LPARAM)k->lo : 0);
            SendMessageW(gControls[i], TBM_SETRANGEMAX, FALSE, whole ? (LPARAM)k->hi : STEPS);
            SendMessageW(gControls[i], TBM_SETLINESIZE, 0, whole ? 1 : STEPS / 100);
            SendMessageW(gControls[i], TBM_SETPAGESIZE, 0, whole ? (LPARAM)fmax(1, (k->hi - k->lo) / 10) : STEPS / 10);
            gReadouts[i] = part(L"STATIC", "", SS_RIGHT, 394, y + 5, 56, 18, 0);
        }
        addTip(gLabels[i], k->tip);
        addTip(gControls[i], k->tip);
        showKnob(i);
    }
    HWND one = part(L"BUTTON", "Reset This Page", WS_TABSTOP, 14, high - 40, 126, 28, RESET_PAGE);
    HWND every = part(L"BUTTON", "Reset Everything", WS_TABSTOP, width - 140, high - 40, 126, 28, RESET_ALL);
    addTip(one, "Put the settings on this page back to how they started.");
    addTip(every, "Put every setting on every page back to how it started.");
    turnTo(0);
    if (modern) DeactivateActCtx(0, cookie);
}

/// Open the settings beside the pointer, on whichever side has room.
void pet_settings(void) {
    if (!gSettings) buildSettings();
    if (!IsWindowVisible(gSettings)) {
        RECT area = workArea(), r;
        GetWindowRect(gSettings, &r);
        POINT at;
        GetCursorPos(&at);
        int w = r.right - r.left, h = r.bottom - r.top, gap = px(120), edge = px(10);
        int x = at.x + gap + w < area.right ? at.x + gap : at.x - gap - w, y = at.y - h;
        if (x < area.left + edge) x = area.left + edge;
        if (y > area.bottom - h - edge) y = area.bottom - h - edge;
        if (y < area.top + edge) y = area.top + edge;
        SetWindowPos(gSettings, HWND_TOPMOST, x, y, 0, 0, SWP_NOSIZE | SWP_SHOWWINDOW);
    }
    SetForegroundWindow(gSettings);
}

/// Add a setting. Its saved value wins over `start` if it is still in range.
void pet_knob(const char *page, size_t pn, const char *label, size_t ln, const char *tip, size_t tn,
              double lo, double hi, double start, int32_t kind) {
    Knob *k = addKnob(page, pn, label, ln, tip, tn, lo, hi, start, kind);
    if (!k || k->absent) return;
    WCHAR *name = wide(k->label), value[40];
    DWORD size = sizeof value;
    if (RegGetValueW(HKEY_CURRENT_USER, kSaved, name, RRF_RT_REG_SZ, NULL, value, &size) == ERROR_SUCCESS) {
        WCHAR *end;
        double v = wcstod(value, &end);
        if (end != value && isfinite(v)) k->value = clampTo(v, lo, hi);
    }
    free(name);
}

// ---- The sound

static const GUID kEnumerator = {0xBCDE0395, 0xE52F, 0x467C, {0x8E, 0x3D, 0xC4, 0x57, 0x92, 0x91, 0x69, 0x2E}};
static const GUID kIEnumerator = {0xA95664D2, 0x9614, 0x4F35, {0xA7, 0x46, 0xDE, 0x8D, 0xB6, 0x36, 0x17, 0xE6}};
static const GUID kIClient = {0x1CB9AD4C, 0xDBFA, 0x4C32, {0xB1, 0x78, 0xC2, 0xF5, 0x68, 0xA7, 0x03, 0xB2}};
static const GUID kIRender = {0xF294ACFC, 0x3146, 0x4483, {0xA7, 0xBF, 0xAD, 0xDC, 0xA7, 0xC2, 0x60, 0xE2}};

static HANDLE gWake;  // set while there is something to hear
static _Atomic int gSound;  // 0 not started, 1 running, 2 stopped by an error

static DWORD WINAPI soundThread(void *data) {
    IMMDeviceEnumerator *devices = NULL;
    IMMDevice *speakers = NULL;
    IAudioClient *client = NULL;
    IAudioRenderClient *render = NULL;
    HANDLE hungry = CreateEventW(NULL, FALSE, FALSE, NULL);
    WAVEFORMATEX mono = {.wFormatTag = 3, .nChannels = 1, .nSamplesPerSec = RATE, .nAvgBytesPerSec = RATE * 4,  // 3 is float
                         .nBlockAlign = 4, .wBitsPerSample = 32};
    UINT32 size = 0;
    HRESULT ok = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    if (SUCCEEDED(ok)) ok = CoCreateInstance(&kEnumerator, NULL, CLSCTX_ALL, &kIEnumerator, (void **)&devices);
    if (SUCCEEDED(ok)) ok = IMMDeviceEnumerator_GetDefaultAudioEndpoint(devices, eRender, eMultimedia, &speakers);
    if (SUCCEEDED(ok)) ok = IMMDevice_Activate(speakers, &kIClient, CLSCTX_ALL, NULL, (void **)&client);
    // The flags: wake us for more, and convert from our format to the speakers'.
    if (SUCCEEDED(ok)) ok = IAudioClient_Initialize(client, AUDCLNT_SHAREMODE_SHARED, 0x00040000 | 0x80000000 | 0x08000000, 400000, 0, &mono, NULL);
    if (SUCCEEDED(ok)) ok = IAudioClient_SetEventHandle(client, hungry);
    if (SUCCEEDED(ok)) ok = IAudioClient_GetBufferSize(client, &size);
    if (SUCCEEDED(ok)) ok = IAudioClient_GetService(client, &kIRender, (void **)&render);
    bool playing = false;
    while (SUCCEEDED(ok)) {
        if (WaitForSingleObject(gWake, 0) != WAIT_OBJECT_0) {
            if (playing) IAudioClient_Stop(client);
            playing = false;
            WaitForSingleObject(gWake, INFINITE);
        }
        if (playing) WaitForSingleObject(hungry, 200);
        UINT32 waiting = 0;
        BYTE *to;
        ok = IAudioClient_GetCurrentPadding(client, &waiting);
        if (SUCCEEDED(ok) && size > waiting) {
            ok = IAudioRenderClient_GetBuffer(render, size - waiting, &to);
            if (SUCCEEDED(ok)) {
                takeSamples((float *)to, size - waiting);
                ok = IAudioRenderClient_ReleaseBuffer(render, size - waiting, 0);
            }
        }
        if (SUCCEEDED(ok) && !playing) ok = IAudioClient_Start(client);
        playing = true;
    }
    if (render) IAudioRenderClient_Release(render);
    if (client) IAudioClient_Release(client);
    if (speakers) IMMDevice_Release(speakers);
    if (devices) IMMDeviceEnumerator_Release(devices);
    CloseHandle(hungry);
    CoUninitialize();
    gSound = 2;
    return 0;
}

/// How many samples to make so that `seconds` are waiting to be played. Wakes the audio up.
uint32_t pet_sound_room(double seconds) {
    static ULONGLONG tried;
    if (!gWake) gWake = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (gSound != 1) {
        // Errors include unplugged speakers, so start again with whichever are there now.
        if (gSound == 2 && GetTickCount64() - tried < 2000) return 0;
        tried = GetTickCount64();
        gSound = 1;
        HANDLE thread = CreateThread(NULL, 0, soundThread, NULL, 0, NULL);
        if (!thread) {
            gSound = 2;
            return 0;
        }
        CloseHandle(thread);
    }
    SetEvent(gWake);
    return roomFor(seconds);
}

/// Let the audio hardware sleep.
void pet_sound_rest(void) {
    if (gWake) ResetEvent(gWake);
}
