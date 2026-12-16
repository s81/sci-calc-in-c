#include "../engine/engine.h"
#include "plot.h"
#include "editor.h"
#include "text.h"
#include "theme.h"

#include <shellapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <windows.h>

enum { WM_REPLY = WM_APP, BUTTON_WIDTH = 72, ROW_HEIGHT = 28, MARGIN = 8, REMEMBERED = 100 };
enum { COMMAND_NEW = 101, COMMAND_OPEN, COMMAND_SAVE, COMMAND_SAVE_AS, COMMAND_RUN, COMMAND_THEME, COMMAND_STOP };

static HWND history, input, plot;
static HWND buttons[6]; // the top row, then Stop beside the input
static const struct {
    const wchar_t *label;
    int command;
} BUTTONS[6] = {{L"New", COMMAND_NEW}, {L"Open", COMMAND_OPEN},   {L"Save", COMMAND_SAVE},
                {L"Run", COMMAND_RUN}, {L"Theme", COMMAND_THEME}, {L"Stop", COMMAND_STOP}};

// Lines typed before, oldest first; Up and Down walk through them.
static wchar_t *past[REMEMBERED];
static int past_count, past_at;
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

// Selects the line in the editor that running it found wrong. Errors inside an
// imported file name that file and are left alone.
static void show_error_line(const char *text)
{
    if (strncmp(text, "> run ", 6) != 0)
        return;
    const char *error = strstr(text, "\nerror ");
    int line, column;
    char after;
    if (error && sscanf(error, "\nerror %d:%d%c", &line, &column, &after) == 3 && after == ':')
        editor_show_line(line);
}

static void on_message(const Message *message)
{
    if (message->kind == MESSAGE_TEXT) {
        append_history(message->text);
        show_error_line(message->text);
    } else if (message->kind == MESSAGE_NEW_PLOT)
        plot_show(plot, message->x0, message->x1);
    else
        plot_samples(plot, message->x0, message->x1, message->samples, message->count);
}

static void remember(void)
{
    int length = GetWindowTextLengthW(input);
    wchar_t *line = malloc(((size_t)length + 1) * sizeof *line);
    if (!line)
        return;
    GetWindowTextW(input, line, length + 1);
    if (past_count == REMEMBERED) {
        free(past[0]);
        for (int i = 1; i < REMEMBERED; i++)
            past[i - 1] = past[i];
        past_count--;
    }
    past[past_count++] = line;
    past_at = past_count;
}

static void recall(int step)
{
    int at = past_at + step;
    if (at < 0 || at > past_count)
        return;
    past_at = at;
    const wchar_t *line = at < past_count ? past[at] : L"";
    SetWindowTextW(input, line);
    SendMessageW(input, EM_SETSEL, wcslen(line), (LPARAM)wcslen(line));
}

static void submit(void)
{
    if (GetWindowTextLengthW(input) == 0)
        return;
    [[owner]] char *source = window_utf8(input);
    if (!source)
        return;
    if (engine_eval(source, nullptr)) {
        remember();
        SetWindowTextW(input, L"");
    }
    free(source);
}

static LRESULT CALLBACK input_procedure(HWND window, UINT message, WPARAM wparam, LPARAM lparam)
{
    if (message == WM_KEYDOWN && wparam == VK_RETURN) {
        submit();
        return 0;
    }
    if (message == WM_KEYDOWN && (wparam == VK_UP || wparam == VK_DOWN)) {
        recall(wparam == VK_UP ? -1 : 1);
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
    return CreateWindowExW(0, L"EDIT", L"", WS_CHILD | WS_VISIBLE | style, 0, 0, 0, 0, parent, nullptr, GetModuleHandleW(nullptr), nullptr);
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
    HFONT font = CreateFontW(-theme_scale(18), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                             OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                             FIXED_PITCH, L"Consolas");
    SendMessageW(editor_control(), WM_SETFONT, (WPARAM)font, FALSE);
    SendMessageW(history, WM_SETFONT, (WPARAM)font, FALSE);
    SendMessageW(input, WM_SETFONT, (WPARAM)font, FALSE);
    for (size_t i = 0; i < sizeof buttons / sizeof *buttons; i++) {
        buttons[i] = CreateWindowExW(0, L"BUTTON", BUTTONS[i].label,
                                     WS_CHILD | WS_VISIBLE | BS_OWNERDRAW, 0, 0, 0,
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

static void apply_theme(HWND window)
{
    theme_frame(window);
    theme_control(editor_control());
    theme_control(history);
    theme_control(input);
    RedrawWindow(window, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
}

// Buttons on top, then the editor, history and plot side by side, then input.
static void arrange(int width, int height)
{
    int margin = theme_scale(MARGIN), row = theme_scale(ROW_HEIGHT);
    int wide = theme_scale(BUTTON_WIDTH);
    int inner = width - 2 * margin, top = row + 2 * margin;
    int bottom = height - row - margin, tall = bottom - top - margin;
    int column = (inner - 2 * margin) * 3 / 10;
    for (int i = 0; i < 5; i++)
        MoveWindow(buttons[i], margin + i * (wide + margin), margin, wide, row, TRUE);
    MoveWindow(editor_control(), margin, top, column, tall, TRUE);
    MoveWindow(history, 2 * margin + column, top, column, tall, TRUE);
    MoveWindow(plot, 3 * margin + 2 * column, top, inner - 2 * column - 2 * margin, tall, TRUE);
    MoveWindow(input, margin, bottom, inner - wide - margin, row, TRUE);
    MoveWindow(buttons[5], margin + inner - wide, bottom, wide, row, TRUE);
}

static void command(HWND window, int which)
{
    switch (which) {
    case COMMAND_NEW: editor_new(window); break;
    case COMMAND_OPEN: editor_open(window); break;
    case COMMAND_SAVE: editor_save(window, false); break;
    case COMMAND_SAVE_AS: editor_save(window, true); break;
    case COMMAND_RUN: editor_run(); break;
    case COMMAND_THEME:
        theme_toggle();
        apply_theme(window);
        SetFocus(input);
        break;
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
        if (!create_controls(window))
            return -1;
        apply_theme(window);
        return 0;
    case WM_ERASEBKGND: {
        RECT client;
        GetClientRect(window, &client);
        FillRect((HDC)wparam, &client, theme_background());
        return 1;
    }
    case WM_CTLCOLOREDIT:
    case WM_CTLCOLORSTATIC: // the read-only history
        return theme_field_colors((HDC)wparam);
    case WM_DRAWITEM:
        theme_button((const DRAWITEMSTRUCT *)lparam);
        return TRUE;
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
        .lpszClassName = L"sci-calc",
    };
    theme_start();
    if (!RegisterClassW(&window_class)) {
        show_error(L"Cannot register the window class.");
        return 1;
    }
    HWND window = CreateWindowExW(0, L"sci-calc", L"untitled - sci-calc", WS_OVERLAPPEDWINDOW,
                                  CW_USEDEFAULT, CW_USEDEFAULT, theme_scale(1280), theme_scale(700), nullptr, nullptr,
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
