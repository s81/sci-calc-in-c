#include "plot.h"
#include "d2d.h"
#include "theme.h"
#include "../engine/engine.h"

#include <math.h>
#include <stdlib.h>
#include <wchar.h>

enum { LABEL_WIDTH = 90, LABEL_HEIGHT = 18 };

typedef struct {
    D2dFactory *factory;
    DwFactory *text_factory;
    DwFormat *format;
    D2dTarget *target; // recreated if the device is lost
    D2dBrush *brush;
    bool active;       // something has been plotted
    double view_x0, view_x1;
    double *samples;   // of the range sample_x0..sample_x1, possibly older than the view
    size_t count;
    double sample_x0, sample_x1;
    int drag_x;
} Panel;

typedef struct {
    double x0, x1, y0, y1;
    float width, height;
} Frame;

typedef struct {
    D2dColor background, grid, axis, curve;
} Colors;

static const Colors LIGHT = {{1, 1, 1, 1}, {0.88f, 0.88f, 0.9f, 1}, {0.4f, 0.4f, 0.45f, 1},
                             {0.1f, 0.4f, 0.85f, 1}};
static const Colors DARK = {{0.094f, 0.094f, 0.106f, 1}, {0.2f, 0.2f, 0.23f, 1},
                            {0.62f, 0.62f, 0.67f, 1}, {0.42f, 0.66f, 1, 1}};

static const Colors *colors(void) { return theme_dark() ? &DARK : &LIGHT; }

static float to_x(const Frame *f, double x) { return (float)((x - f->x0) / (f->x1 - f->x0) * f->width); }

static float to_y(const Frame *f, double y)
{
    double pixel = (f->y1 - y) / (f->y1 - f->y0) * f->height;
    // Far-off points are pulled in so they stay within float precision.
    return (float)fmax(-f->height, fmin(2 * f->height, pixel));
}

static int compare_doubles(const void *a, const void *b)
{
    double left = *(const double *)a, right = *(const double *)b;
    return (left > right) - (left < right);
}

// The y range shows every finite sample, except that the extremes are cut when
// they are far larger than the rest, as near the poles of tan.
static void y_range(const Panel *panel, double *low, double *high)
{
    *low = -1;
    *high = 1;
    double *sorted = malloc(panel->count * sizeof *sorted);
    if (!sorted)
        return;
    size_t n = 0;
    for (size_t i = 0; i < panel->count; i++)
        if (isfinite(panel->samples[i]))
            sorted[n++] = panel->samples[i];
    if (n) {
        qsort(sorted, n, sizeof *sorted, compare_doubles);
        double bottom = sorted[n / 50], top = sorted[n - 1 - n / 50];
        bool spiky = sorted[n - 1] - sorted[0] > 10 * (top - bottom) && top > bottom;
        *low = spiky ? bottom : sorted[0];
        *high = spiky ? top : sorted[n - 1];
    }
    free(sorted);
    double margin = (*high - *low) * 0.05;
    if (margin <= 0)
        margin = fabs(*high) > 0 ? fabs(*high) * 0.5 : 1;
    *low -= margin;
    *high += margin;
}

static double tick_step(double span)
{
    double rough = span / 8, power = pow(10, floor(log10(rough)));
    double unit = rough / power;
    return power * (unit < 1.5 ? 1 : unit < 3.5 ? 2 : unit < 7.5 ? 5 : 10);
}

static void line(Panel *p, float x0, float y0, float x1, float y1, const D2dColor *color, float width)
{
    p->brush->v->SetColor(p->brush, color);
    p->target->v->DrawLine(p->target, (D2dPoint){x0, y0}, (D2dPoint){x1, y1}, p->brush, width, nullptr);
}

static void text(Panel *p, const wchar_t *words, float x, float y, float width)
{
    D2dRect box = {x, y, x + width, y + (float)theme_scale(LABEL_HEIGHT)};
    p->brush->v->SetColor(p->brush, &colors()->axis);
    p->target->v->DrawText(p->target, words, (UINT32)wcslen(words), p->format, &box, p->brush, 0, 0);
}

static void label(Panel *p, double value, double step, float x, float y)
{
    wchar_t words[32];
    // A tick that should be zero can come out as 1e-17.
    _snwprintf(words, 31, L"%.6g", fabs(value) < step / 2 ? 0 : value);
    words[31] = L'\0';
    text(p, words, x, y, (float)theme_scale(LABEL_WIDTH));
}

static void draw_grid(Panel *p, const Frame *f)
{
    double step_x = tick_step(f->x1 - f->x0), step_y = tick_step(f->y1 - f->y0);
    float axis_x = (float)fmax(0, fmin(f->width - theme_scale(LABEL_WIDTH / 2), to_x(f, 0)));
    float axis_y = (float)fmax(0, fmin(f->height - theme_scale(LABEL_HEIGHT), to_y(f, 0)));
    // Counted, so that a step too small to change x cannot loop forever.
    double first = ceil(f->x0 / step_x);
    for (int i = 0; i < 50 && (first + i) * step_x <= f->x1; i++) {
        double x = (first + i) * step_x;
        line(p, to_x(f, x), 0, to_x(f, x), f->height, fabs(x) < step_x / 2 ? &colors()->axis : &colors()->grid, 1);
        label(p, x, step_x, to_x(f, x) + 3, axis_y);
    }
    first = ceil(f->y0 / step_y);
    for (int i = 0; i < 50 && (first + i) * step_y <= f->y1; i++) {
        double y = (first + i) * step_y;
        line(p, 0, to_y(f, y), f->width, to_y(f, y), fabs(y) < step_y / 2 ? &colors()->axis : &colors()->grid, 1);
        if (fabs(y) >= step_y / 2)
            label(p, y, step_y, axis_x + 3, to_y(f, y) - (float)theme_scale(LABEL_HEIGHT));
    }
}

static void draw_curve(Panel *p, const Frame *f)
{
    for (size_t i = 1; i < p->count; i++) {
        double a = p->samples[i - 1], b = p->samples[i];
        // Gaps, and jumps taller than the view (poles), are not joined.
        if (!isfinite(a) || !isfinite(b) || fabs(b - a) > f->y1 - f->y0)
            continue;
        double span = (p->sample_x1 - p->sample_x0) / (double)(p->count - 1);
        line(p, to_x(f, p->sample_x0 + span * (double)(i - 1)), to_y(f, a),
             to_x(f, p->sample_x0 + span * (double)i), to_y(f, b), &colors()->curve,
             (float)theme_scale(2));
    }
}

static void release_target(Panel *p)
{
    if (p->brush)
        p->brush->v->Release(p->brush);
    if (p->target)
        p->target->v->Release(p->target);
    p->brush = nullptr;
    p->target = nullptr;
}

static bool ensure_target(Panel *p, HWND window, D2dSize size)
{
    if (p->target)
        return true;
    D2dTargetProperties properties = {.dpi_x = 96, .dpi_y = 96}; // drawing is in pixels
    D2dWindowProperties where = {window, size, 0};
    if (FAILED(p->factory->v->CreateHwndRenderTarget(p->factory, &properties, &where, &p->target)))
        return false;
    if (FAILED(p->target->v->CreateSolidColorBrush(p->target, &colors()->axis, nullptr, &p->brush))) {
        release_target(p);
        return false;
    }
    return true;
}

static void paint(Panel *p, HWND window)
{
    RECT client;
    GetClientRect(window, &client);
    D2dSize size = {(UINT32)client.right, (UINT32)client.bottom};
    if (!size.width || !size.height || !ensure_target(p, window, size))
        return;
    p->target->v->BeginDraw(p->target);
    p->target->v->Clear(p->target, &colors()->background);
    if (p->active && p->samples) {
        Frame frame = {p->view_x0, p->view_x1, 0, 0, (float)size.width, (float)size.height};
        y_range(p, &frame.y0, &frame.y1);
        draw_grid(p, &frame);
        draw_curve(p, &frame);
    } else {
        text(p, p->active ? L"Plotting..." : L"Try: plot(sin, -pi, pi)", 12, 12, (float)size.width);
    }
    if (p->target->v->EndDraw(p->target, nullptr, nullptr) == D2DERR_RECREATE_TARGET) {
        release_target(p);
        InvalidateRect(window, nullptr, FALSE);
    }
}

static void request_samples(const Panel *p, HWND window)
{
    RECT client;
    GetClientRect(window, &client);
    if (p->active && client.right > 1)
        engine_resample(p->view_x0, p->view_x1, (size_t)client.right);
}

static void view(Panel *p, HWND window, double x0, double x1)
{
    // Beyond these limits doubles can no longer tell neighbouring pixels apart.
    double span = x1 - x0, centre = x0 / 2 + x1 / 2;
    if (!(span > fmax(1e-9, fabs(centre) * 1e-9) && span < 1e12 && fabs(centre) < 1e15))
        return;
    p->view_x0 = x0;
    p->view_x1 = x1;
    request_samples(p, window);
    InvalidateRect(window, nullptr, FALSE);
}

// factor < 1 zooms in; anchor is the x that stays where it is.
static void zoom(Panel *p, HWND window, double factor, double anchor)
{
    view(p, window, anchor - (anchor - p->view_x0) * factor, anchor + (p->view_x1 - anchor) * factor);
}

static void pan(Panel *p, HWND window, double fraction)
{
    double shift = (p->view_x1 - p->view_x0) * fraction;
    view(p, window, p->view_x0 + shift, p->view_x1 + shift);
}

static void on_key(Panel *p, HWND window, WPARAM key)
{
    double middle = p->view_x0 / 2 + p->view_x1 / 2;
    if (key == VK_ADD || key == VK_OEM_PLUS)
        zoom(p, window, 0.8, middle);
    else if (key == VK_SUBTRACT || key == VK_OEM_MINUS)
        zoom(p, window, 1.25, middle);
    else if (key == VK_LEFT)
        pan(p, window, -0.1);
    else if (key == VK_RIGHT)
        pan(p, window, 0.1);
}

static void on_wheel(Panel *p, HWND window, WPARAM wparam, LPARAM lparam)
{
    POINT point = {(short)LOWORD(lparam), (short)HIWORD(lparam)};
    RECT client;
    ScreenToClient(window, &point);
    GetClientRect(window, &client);
    if (client.right <= 0)
        return;
    double anchor = p->view_x0 + (p->view_x1 - p->view_x0) * point.x / client.right;
    zoom(p, window, (short)HIWORD(wparam) > 0 ? 0.8 : 1.25, anchor);
}

static void on_drag(Panel *p, HWND window, int x)
{
    RECT client;
    GetClientRect(window, &client);
    if (GetCapture() != window || client.right <= 0)
        return;
    int moved = x - p->drag_x;
    p->drag_x = x;
    if (moved)
        pan(p, window, -(double)moved / client.right);
}

static void destroy(Panel *p)
{
    release_target(p);
    if (p->format)
        p->format->v->Release(p->format);
    if (p->text_factory)
        p->text_factory->v->Release(p->text_factory);
    if (p->factory)
        p->factory->v->Release(p->factory);
    free(p->samples);
    free(p);
}

static bool initialise(Panel *p)
{
    return SUCCEEDED(D2D1CreateFactory(0, &IID_D2D_FACTORY, nullptr, (void **)&p->factory)) &&
           SUCCEEDED(DWriteCreateFactory(0, &IID_DW_FACTORY, (void **)&p->text_factory)) &&
           SUCCEEDED(p->text_factory->v->CreateTextFormat(p->text_factory, L"Segoe UI", nullptr, 400,
                                                          0, 5, (float)theme_scale(12), L"en-us", &p->format));
}

static LRESULT CALLBACK procedure(HWND window, UINT message, WPARAM wparam, LPARAM lparam)
{
    Panel *p = (Panel *)GetWindowLongPtrW(window, GWLP_USERDATA);
    if (message == WM_CREATE) {
        p = calloc(1, sizeof *p);
        if (!p)
            return -1;
        SetWindowLongPtrW(window, GWLP_USERDATA, (LONG_PTR)p); // freed on WM_DESTROY
        return initialise(p) ? 0 : -1;
    }
    if (!p)
        return DefWindowProcW(window, message, wparam, lparam);
    switch (message) {
    case WM_PAINT:
        paint(p, window);
        ValidateRect(window, nullptr);
        return 0;
    case WM_SIZE: {
        D2dSize size = {LOWORD(lparam), HIWORD(lparam)};
        if (p->target && FAILED(p->target->v->Resize(p->target, &size)))
            release_target(p);
        request_samples(p, window);
        InvalidateRect(window, nullptr, FALSE);
        return 0;
    }
    case WM_LBUTTONDOWN:
        SetFocus(window);
        SetCapture(window);
        p->drag_x = (short)LOWORD(lparam);
        return 0;
    case WM_MOUSEMOVE:
        on_drag(p, window, (short)LOWORD(lparam));
        return 0;
    case WM_LBUTTONUP:
        ReleaseCapture();
        return 0;
    case WM_MOUSEWHEEL:
        on_wheel(p, window, wparam, lparam);
        return 0;
    case WM_KEYDOWN:
        on_key(p, window, wparam);
        return 0;
    case WM_DESTROY:
        SetWindowLongPtrW(window, GWLP_USERDATA, 0);
        destroy(p);
        return 0;
    }
    return DefWindowProcW(window, message, wparam, lparam);
}

HWND plot_create(HWND parent)
{
    WNDCLASSW window_class = {
        .lpfnWndProc = procedure,
        .hInstance = GetModuleHandleW(nullptr),
        .hCursor = LoadCursorW(nullptr, (LPCWSTR)IDC_CROSS),
        .lpszClassName = L"sci-calc-plot",
    };
    RegisterClassW(&window_class); // a failure shows up as CreateWindow failing
    return CreateWindowExW(0, window_class.lpszClassName, L"", WS_CHILD | WS_VISIBLE,
                           0, 0, 0, 0, parent, nullptr, window_class.hInstance, nullptr);
}

void plot_show(HWND panel, double x0, double x1)
{
    Panel *p = (Panel *)GetWindowLongPtrW(panel, GWLP_USERDATA);
    p->active = true;
    p->count = 0;
    free(p->samples);
    p->samples = nullptr;
    view(p, panel, x0, x1);
}

void plot_samples(HWND panel, double x0, double x1, const double *samples, size_t count)
{
    Panel *p = (Panel *)GetWindowLongPtrW(panel, GWLP_USERDATA);
    double *copy = malloc(count * sizeof *copy);
    if (!copy)
        return;
    for (size_t i = 0; i < count; i++)
        copy[i] = samples[i];
    free(p->samples);
    p->samples = copy;
    p->count = count;
    p->sample_x0 = x0;
    p->sample_x1 = x1;
    InvalidateRect(panel, nullptr, FALSE);
}
