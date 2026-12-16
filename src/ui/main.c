#include "../engine/engine.h"
#include "plot.h"
#include "editor.h"
#include "text.h"

#include <shellapi.h>
#include <stdlib.h>
#include <wchar.h>
#include <windows.h>

enum { WM_REPLY = WM_APP, BUTTON_WIDTH = 72, ROW_HEIGHT = 28, MARGIN = 8 };
enum { COMMAND_NEW = 101, COMMAND_OPEN, COMMAND_SAVE, COMMAND_SAVE_AS, COMMAND_RUN, COMMAND_STOP };

static HWND history, input, plot;
static HWND buttons[5]; // New, Open, Save, Run, then Stop beside the input
static const struct {
    const wchar_t *label;
    int command;
} BUTTONS[5] = {{L"New", COMMAND_NEW}, {L"Open", COMMAND_OPEN}, {L"Save", COMMAND_SAVE},
                {L"Run", COMMAND_RUN}, {L"Stop", COMMAND_STOP}};
static WNDPROC edit_procedure;

static void show_error(const wchar_t *message)
{
    MessageBoxW(nullptr, message, L"sci-calc", MB_ICONERROR);
}

// message is unannotated: ownership passes through an LPARAM, which the checker cannot follow.
static void on_reply(void *context, Message *message)
{
    if (!PostMessageW((HWND)context, WM_REPLY, 0, (LPARAM)message))
        message_free(message); // the window is gone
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

static void on_message(const Message *message)
{
    if (message->kind == MESSAGE_TEXT)
        append_history(message->text);
    else if (message->kind == MESSAGE_NEW_PLOT)
        plot_show(plot, message->x0, message->x1);
    else
        plot_samples(plot, message->x0, message->x1, message->samples, message->count);
}

static void submit(void)
{
    if (GetWindowTextLengthW(input) == 0)
        return;
    [[owner]] char *source = window_utf8(input);
    if (!source)
        return;
    if (engine_eval(source, nullptr))
        SetWindowTextW(input, L"");
    free(source);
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

static HWND new_edit(HWND parent, DWORD style)
{
    return CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"", WS_CHILD | WS_VISIBLE | style, 0, 0, 0,
                           0, parent, nullptr, GetModuleHandleW(nullptr), nullptr);
}

static bool create_controls(HWND window)
{
    if (!editor_create(window))
        return false;
    history = new_edit(window, ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL | WS_VSCROLL);
    input = new_edit(window, ES_AUTOHSCROLL);
    plot = plot_create(window);
    if (!history || !input || !plot)
        return false;
    HFONT font = CreateFontW(-18, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                             OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                             FIXED_PITCH, L"Consolas");
    SendMessageW(editor_control(), WM_SETFONT, (WPARAM)font, FALSE);
    SendMessageW(history, WM_SETFONT, (WPARAM)font, FALSE);
    SendMessageW(input, WM_SETFONT, (WPARAM)font, FALSE);
    for (size_t i = 0; i < sizeof buttons / sizeof *buttons; i++) {
        buttons[i] = CreateWindowExW(0, L"BUTTON", BUTTONS[i].label, WS_CHILD | WS_VISIBLE, 0, 0, 0,
                                     0, window, (HMENU)(INT_PTR)BUTTONS[i].command,
                                     GetModuleHandleW(nullptr), nullptr);
        if (!buttons[i])
            return false;
        SendMessageW(buttons[i], WM_SETFONT, (WPARAM)font, FALSE);
    }
    SendMessageW(history, EM_SETLIMITTEXT, 0x7FFFFFFE, 0);
    edit_procedure = (WNDPROC)SetWindowLongPtrW(input, GWLP_WNDPROC, (LONG_PTR)input_procedure);
    return true;
}

// Buttons on top, then the editor, history and plot side by side, then input.
static void arrange(int width, int height)
{
    int inner = width - 2 * MARGIN, top = ROW_HEIGHT + 2 * MARGIN;
    int bottom = height - ROW_HEIGHT - MARGIN, tall = bottom - top - MARGIN;
    int column = (inner - 2 * MARGIN) * 3 / 10;
    for (int i = 0; i < 4; i++)
        MoveWindow(buttons[i], MARGIN + i * (BUTTON_WIDTH + MARGIN), MARGIN, BUTTON_WIDTH,
                   ROW_HEIGHT, TRUE);
    MoveWindow(editor_control(), MARGIN, top, column, tall, TRUE);
    MoveWindow(history, 2 * MARGIN + column, top, column, tall, TRUE);
    MoveWindow(plot, 3 * MARGIN + 2 * column, top, inner - 2 * column - 2 * MARGIN, tall, TRUE);
    MoveWindow(input, MARGIN, bottom, inner - BUTTON_WIDTH - MARGIN, ROW_HEIGHT, TRUE);
    MoveWindow(buttons[4], MARGIN + inner - BUTTON_WIDTH, bottom, BUTTON_WIDTH, ROW_HEIGHT, TRUE);
}

static void command(HWND window, int which)
{
    switch (which) {
    case COMMAND_NEW: editor_new(window); break;
    case COMMAND_OPEN: editor_open(window); break;
    case COMMAND_SAVE: editor_save(window, false); break;
    case COMMAND_SAVE_AS: editor_save(window, true); break;
    case COMMAND_RUN: editor_run(); break;
    case COMMAND_STOP:
        engine_stop();
        SetFocus(input);
        break;
    }
}

static LRESULT CALLBACK window_procedure(HWND window, UINT message, WPARAM wparam, LPARAM lparam)
{
    switch (message) {
    case WM_CREATE:
        return create_controls(window) ? 0 : -1;
    case WM_SIZE:
        arrange(LOWORD(lparam), HIWORD(lparam));
        return 0;
    case WM_COMMAND:
        if (lparam && (HWND)lparam == editor_control()) {
            if (HIWORD(wparam) == EN_CHANGE)
                editor_changed();
        } else {
            command(window, LOWORD(wparam));
        }
        return 0;
    case WM_SETFOCUS:
        SetFocus(input);
        return 0;
    case WM_REPLY: {
        Message *received = (Message *)lparam;
        on_message(received);
        message_free(received);
        return 0;
    }
    case WM_CLOSE:
        if (editor_may_discard(window))
            DestroyWindow(window);
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(window, message, wparam, lparam);
}

// "sci-calc file.calc" opens the file in the editor.
static void open_from_command_line(HWND window)
{
    int count = 0;
    wchar_t **arguments = CommandLineToArgvW(GetCommandLineW(), &count);
    if (!arguments)
        return;
    if (count > 1)
        editor_load(window, arguments[1]);
    LocalFree(arguments);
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
    HWND window = CreateWindowExW(0, L"sci-calc", L"untitled - sci-calc", WS_OVERLAPPEDWINDOW,
                                  CW_USEDEFAULT, CW_USEDEFAULT, 1280, 700, nullptr, nullptr,
                                  instance, nullptr);
    if (!window || !engine_start(on_reply, window)) {
        show_error(L"Cannot start sci-calc.");
        return 1;
    }
    ShowWindow(window, show);
    open_from_command_line(window);
    SetFocus(input);
    ACCEL keys[] = {
        {FCONTROL | FVIRTKEY, 'N', COMMAND_NEW},   {FCONTROL | FVIRTKEY, 'O', COMMAND_OPEN},
        {FCONTROL | FVIRTKEY, 'S', COMMAND_SAVE},  {FCONTROL | FSHIFT | FVIRTKEY, 'S', COMMAND_SAVE_AS},
        {FVIRTKEY, VK_F5, COMMAND_RUN},
    };
    HACCEL shortcuts = CreateAcceleratorTableW(keys, sizeof keys / sizeof *keys);
    MSG message;
    while (GetMessageW(&message, nullptr, 0, 0) > 0) {
        if (shortcuts && TranslateAcceleratorW(window, shortcuts, &message))
            continue;
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    if (shortcuts)
        DestroyAcceleratorTable(shortcuts);
    engine_shutdown();
    return 0;
}
