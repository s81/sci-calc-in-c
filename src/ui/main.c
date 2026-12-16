#include "../engine/engine.h"

#include <stdlib.h>
#include <wchar.h>
#include <windows.h>

enum { WM_REPLY = WM_APP, HISTORY_ID = 1, INPUT_ID, STOP_ID, STOP_WIDTH = 72, INPUT_HEIGHT = 28, MARGIN = 8 };

static HWND history, input, stop;
static WNDPROC edit_procedure;

static void show_error(const wchar_t *message)
{
    MessageBoxW(nullptr, message, L"sci-calc", MB_ICONERROR);
}

static void on_reply(void *context, char *text)
{
    if (!PostMessageW((HWND)context, WM_REPLY, 0, (LPARAM)text))
        free(text); // the window is gone
}

// Appends UTF-8 text to the history, turning "\n" into the edit control's "\r\n".
static void append_history(const char *text)
{
    int count = MultiByteToWideChar(CP_UTF8, 0, text, -1, nullptr, 0);
    if (count <= 0)
        return;
    [[owner]] wchar_t *wide = malloc((size_t)count * sizeof *wide);
    if (!wide)
        return;
    MultiByteToWideChar(CP_UTF8, 0, text, -1, wide, count);
    [[owner]] wchar_t *lines = malloc((size_t)count * 2 * sizeof *lines);
    if (!lines) {
        free(wide);
        return;
    }
    size_t n = 0;
    for (int i = 0; i < count; i++) {
        if (wide[i] == L'\n')
            lines[n++] = L'\r';
        lines[n++] = wide[i];
    }
    int end = GetWindowTextLengthW(history);
    SendMessageW(history, EM_SETSEL, (WPARAM)end, (LPARAM)end);
    SendMessageW(history, EM_REPLACESEL, FALSE, (LPARAM)lines);
    free(lines);
    free(wide);
}

static void submit(void)
{
    int length = GetWindowTextLengthW(input);
    if (length == 0)
        return;
    [[owner]] wchar_t *wide = malloc(((size_t)length + 1) * sizeof *wide);
    if (!wide)
        return;
    GetWindowTextW(input, wide, length + 1);
    int size = WideCharToMultiByte(CP_UTF8, 0, wide, -1, nullptr, 0, nullptr, nullptr);
    [[owner]] char *source = size > 0 ? malloc((size_t)size) : nullptr;
    if (!source) {
        free(wide);
        return;
    }
    WideCharToMultiByte(CP_UTF8, 0, wide, -1, source, size, nullptr, nullptr);
    if (engine_eval(source))
        SetWindowTextW(input, L"");
    free(source);
    free(wide);
}

static LRESULT CALLBACK input_procedure(HWND window, UINT message, WPARAM wparam, LPARAM lparam)
{
    if (message == WM_KEYDOWN && wparam == VK_RETURN) {
        submit();
        return 0;
    }
    if (message == WM_KEYDOWN && wparam == VK_ESCAPE) {
        engine_stop();
        return 0;
    }
    if (message == WM_CHAR && (wparam == '\r' || wparam == VK_ESCAPE)) // otherwise it beeps
        return 0;
    return CallWindowProcW(edit_procedure, window, message, wparam, lparam);
}

static HWND new_edit(HWND parent, int id, DWORD style)
{
    return CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"", WS_CHILD | WS_VISIBLE | style,
                           0, 0, 0, 0, parent, (HMENU)(INT_PTR)id, GetModuleHandleW(nullptr), nullptr);
}

static LRESULT CALLBACK window_procedure(HWND window, UINT message, WPARAM wparam, LPARAM lparam)
{
    switch (message) {
    case WM_CREATE: {
        history = new_edit(window, HISTORY_ID, ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL | WS_VSCROLL);
        input = new_edit(window, INPUT_ID, ES_AUTOHSCROLL);
        stop = CreateWindowExW(0, L"BUTTON", L"Stop", WS_CHILD | WS_VISIBLE, 0, 0, 0, 0, window,
                               (HMENU)STOP_ID, GetModuleHandleW(nullptr), nullptr);
        if (!history || !input || !stop)
            return -1;
        HFONT font = CreateFontW(-18, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                                 OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                                 FIXED_PITCH, L"Consolas");
        SendMessageW(history, WM_SETFONT, (WPARAM)font, FALSE);
        SendMessageW(input, WM_SETFONT, (WPARAM)font, FALSE);
        SendMessageW(stop, WM_SETFONT, (WPARAM)font, FALSE);
        SendMessageW(history, EM_SETLIMITTEXT, 0x7FFFFFFE, 0);
        edit_procedure = (WNDPROC)SetWindowLongPtrW(input, GWLP_WNDPROC, (LONG_PTR)input_procedure);
        return 0;
    }
    case WM_SIZE: {
        int width = LOWORD(lparam) - 2 * MARGIN, height = HIWORD(lparam);
        MoveWindow(history, MARGIN, MARGIN, width, height - INPUT_HEIGHT - 3 * MARGIN, TRUE);
        MoveWindow(input, MARGIN, height - INPUT_HEIGHT - MARGIN, width - STOP_WIDTH - MARGIN,
                   INPUT_HEIGHT, TRUE);
        MoveWindow(stop, MARGIN + width - STOP_WIDTH, height - INPUT_HEIGHT - MARGIN, STOP_WIDTH,
                   INPUT_HEIGHT, TRUE);
        return 0;
    }
    case WM_COMMAND:
        if (LOWORD(wparam) == STOP_ID) {
            engine_stop();
            SetFocus(input);
        }
        return 0;
    case WM_SETFOCUS:
        SetFocus(input);
        return 0;
    case WM_REPLY: {
        [[owner]] char *text = (char *)lparam;
        append_history(text);
        free(text);
        return 0;
    }
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(window, message, wparam, lparam);
}

int WINAPI WinMain(HINSTANCE instance, HINSTANCE, LPSTR, int show)
{
    WNDCLASSW window_class = {
        .lpfnWndProc = window_procedure,
        .hInstance = instance,
        .hCursor = LoadCursorW(nullptr, (LPCWSTR)IDC_ARROW),
        .hbrBackground = (HBRUSH)(COLOR_WINDOW + 1),
        .lpszClassName = L"sci-calc",
    };
    if (!RegisterClassW(&window_class)) {
        show_error(L"Cannot register the window class.");
        return 1;
    }
    HWND window = CreateWindowExW(0, L"sci-calc", L"sci-calc", WS_OVERLAPPEDWINDOW, CW_USEDEFAULT,
                                  CW_USEDEFAULT, 760, 520, nullptr, nullptr, instance, nullptr);
    if (!window || !engine_start(on_reply, window)) {
        show_error(L"Cannot start sci-calc.");
        return 1;
    }
    ShowWindow(window, show);
    SetFocus(input);
    MSG message;
    while (GetMessageW(&message, nullptr, 0, 0) > 0) {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    engine_shutdown();
    return 0;
}
