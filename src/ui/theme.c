#include "theme.h"

#include <wchar.h>

// tcc-win ships no dwmapi.h or uxtheme.h.
HRESULT WINAPI DwmSetWindowAttribute(HWND window, DWORD attribute, const void *value, DWORD size);
HRESULT WINAPI SetWindowTheme(HWND window, const wchar_t *application, const wchar_t *classes);
BOOL WINAPI SetProcessDPIAware(void);

typedef struct {
    COLORREF background, field, button, pressed, text, border;
} Colors;

static const Colors LIGHT = {RGB(243, 243, 245), RGB(255, 255, 255), RGB(255, 255, 255),
                             RGB(222, 232, 248), RGB(28, 28, 32),    RGB(200, 200, 206)};
static const Colors DARK = {RGB(32, 32, 36), RGB(24, 24, 27),    RGB(48, 48, 54),
                            RGB(62, 72, 96), RGB(228, 228, 232), RGB(72, 72, 80)};

static bool dark;
static int dpi = 96;
static HBRUSH background, field;

static const Colors *colors(void) { return dark ? &DARK : &LIGHT; }

static void make_brushes(void)
{
    if (background)
        DeleteObject(background);
    if (field)
        DeleteObject(field);
    background = CreateSolidBrush(colors()->background);
    field = CreateSolidBrush(colors()->field);
}

static bool system_uses_dark(void)
{
    HKEY key;
    DWORD light = 1, size = sizeof light;
    if (RegOpenKeyExW(HKEY_CURRENT_USER,
                      L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", 0,
                      KEY_READ, &key) != ERROR_SUCCESS)
        return false;
    if (RegQueryValueExW(key, L"AppsUseLightTheme", nullptr, nullptr, (BYTE *)&light, &size) !=
        ERROR_SUCCESS)
        light = 1;
    RegCloseKey(key);
    return !light;
}

void theme_start(void)
{
    SetProcessDPIAware();
    HDC screen = GetDC(nullptr);
    if (screen) {
        dpi = GetDeviceCaps(screen, LOGPIXELSX);
        ReleaseDC(nullptr, screen);
    }
    dark = system_uses_dark();
    make_brushes();
}

bool theme_dark(void) { return dark; }

void theme_toggle(void)
{
    dark = !dark;
    make_brushes();
}

int theme_scale(int length) { return MulDiv(length, dpi, 96); }

void theme_frame(HWND window)
{
    BOOL value = dark;
    // The attribute is 20 since Windows 10 20H1 and was 19 before.
    if (FAILED(DwmSetWindowAttribute(window, 20, &value, sizeof value)))
        DwmSetWindowAttribute(window, 19, &value, sizeof value);
    SetWindowPos(window, nullptr, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED);
}

void theme_control(HWND control) { SetWindowTheme(control, dark ? L"DarkMode_Explorer" : L"Explorer", nullptr); }

HBRUSH theme_background(void) { return background; }

LRESULT theme_field_colors(HDC context)
{
    SetTextColor(context, colors()->text);
    SetBkColor(context, colors()->field);
    return (LRESULT)field;
}

void theme_button(const DRAWITEMSTRUCT *item)
{
    bool pressed = item->itemState & ODS_SELECTED;
    HBRUSH fill = CreateSolidBrush(pressed ? colors()->pressed : colors()->button);
    HBRUSH edge = CreateSolidBrush(colors()->border);
    RECT box = item->rcItem;
    wchar_t label[32];
    GetWindowTextW(item->hwndItem, label, 32);
    FillRect(item->hDC, &box, fill);
    FrameRect(item->hDC, &box, edge);
    SetBkMode(item->hDC, TRANSPARENT);
    SetTextColor(item->hDC, colors()->text);
    DrawTextW(item->hDC, label, -1, &box, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    DeleteObject(fill);
    DeleteObject(edge);
}
