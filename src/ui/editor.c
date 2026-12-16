#include "editor.h"
#include "text.h"
#include "../engine/engine.h"

#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>

// 223 is ERROR_FILE_TOO_LARGE, which tcc-win's headers lack.
enum { PATH_LENGTH = 1024, FILE_LIMIT = 1 << 20, TOO_LARGE = 223 };

// tcc-win ships no commdlg.h.
typedef struct {
    DWORD size;
    HWND owner;
    HINSTANCE instance;
    const wchar_t *filter;
    wchar_t *custom_filter;
    DWORD custom_filter_length, filter_index;
    wchar_t *file;
    DWORD file_length;
    wchar_t *file_title;
    DWORD file_title_length;
    const wchar_t *folder, *title;
    DWORD flags;
    WORD file_offset, extension_offset;
    const wchar_t *default_extension;
    LPARAM data;
    void *hook;
    const wchar_t *template_name;
    void *reserved;
    DWORD reserved_number, more_flags;
} FileDialog;

static_assert(sizeof(FileDialog) == 152, "OPENFILENAMEW on x64");

BOOL WINAPI GetOpenFileNameW(FileDialog *dialog);
BOOL WINAPI GetSaveFileNameW(FileDialog *dialog);

enum { OVERWRITE_PROMPT = 0x2, HIDE_READ_ONLY = 0x4, PATH_MUST_EXIST = 0x800, FILE_MUST_EXIST = 0x1000 };

static HWND control, main_window;
static wchar_t path[PATH_LENGTH]; // empty until opened or saved
static bool modified;

static void show_title(void)
{
    const wchar_t *name = wcsrchr(path, L'\\');
    wchar_t title[PATH_LENGTH + 32];
    _snwprintf(title, PATH_LENGTH + 31, L"%ls%ls - sci-calc", modified ? L"* " : L"",
               name ? name + 1 : *path ? path : L"untitled");
    title[PATH_LENGTH + 31] = L'\0';
    SetWindowTextW(main_window, title);
}

bool editor_create(HWND parent)
{
    main_window = parent;
    control = CreateWindowExW(0, L"EDIT", L"",
                              WS_CHILD | WS_VISIBLE | WS_VSCROLL | WS_HSCROLL | ES_MULTILINE |
                                  ES_AUTOVSCROLL | ES_AUTOHSCROLL | ES_NOHIDESEL,
                              0, 0, 0, 0, parent, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (control)
        SendMessageW(control, EM_SETLIMITTEXT, FILE_LIMIT, 0);
    return control != nullptr;
}

HWND editor_control(void) { return control; }

void editor_changed(void)
{
    if (!modified) {
        modified = true;
        show_title();
    }
}

static void set_document(const wchar_t *contents, const wchar_t *name)
{
    SetWindowTextW(control, contents);
    wcsncpy(path, name, PATH_LENGTH - 1);
    modified = false;
    show_title();
    wchar_t folder[PATH_LENGTH];
    wcscpy(folder, path);
    wchar_t *end = wcsrchr(folder, L'\\');
    if (end) {
        end[1] = L'\0';
        SetCurrentDirectoryW(folder);
    }
}

static void report(HWND owner, const wchar_t *what, const wchar_t *name, DWORD code)
{
    wchar_t reason[256] = L"", message[PATH_LENGTH + 320];
    FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, nullptr, code, 0,
                   reason, 255, nullptr);
    _snwprintf(message, PATH_LENGTH + 319, L"%ls\n%ls\n\n%ls", what, name, reason);
    message[PATH_LENGTH + 319] = L'\0';
    MessageBoxW(owner, message, L"sci-calc", MB_ICONERROR);
}

// The file's bytes with a terminator, or null with the error code set.
static char *read_file(const wchar_t *name)
{
    HANDLE file = CreateFileW(name, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (file == INVALID_HANDLE_VALUE)
        return nullptr;
    LARGE_INTEGER size;
    if (!GetFileSizeEx(file, &size) || size.QuadPart > FILE_LIMIT) {
        CloseHandle(file);
        SetLastError(TOO_LARGE);
        return nullptr;
    }
    char *bytes = malloc((size_t)size.QuadPart + 1);
    DWORD read = 0;
    bool text = bytes && ReadFile(file, bytes, (DWORD)size.QuadPart, &read, nullptr);
    if (text)
        bytes[read] = '\0';
    // NUL bytes and other encodings would be lost on saving.
    if (text && (strlen(bytes) != read ||
                 (read && !MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, bytes, -1, nullptr, 0)))) {
        SetLastError(ERROR_INVALID_DATA);
        text = false;
    }
    if (!text) {
        free(bytes);
        bytes = nullptr;
    }
    CloseHandle(file);
    return bytes;
}

// The edit control needs "\r\n" at the end of each line.
static wchar_t *with_returns(const wchar_t *text)
{
    wchar_t *result = malloc((2 * wcslen(text) + 1) * sizeof *result);
    if (!result)
        return nullptr;
    size_t n = 0;
    for (size_t i = 0; text[i]; i++) {
        if (text[i] == L'\n' && (i == 0 || text[i - 1] != L'\r'))
            result[n++] = L'\r';
        result[n++] = text[i];
    }
    result[n] = L'\0';
    return result;
}

void editor_load(HWND owner, const wchar_t *name)
{
    wchar_t full[PATH_LENGTH];
    DWORD length = GetFullPathNameW(name, PATH_LENGTH, full, nullptr);
    [[owner]] char *bytes = length && length < PATH_LENGTH ? read_file(full) : nullptr;
    if (!bytes) {
        report(owner, L"Cannot open", name, GetLastError());
        return;
    }
    bool mark = (unsigned char)bytes[0] == 0xEF && (unsigned char)bytes[1] == 0xBB &&
                (unsigned char)bytes[2] == 0xBF;
    [[owner]] wchar_t *wide = utf8_to_wide(mark ? bytes + 3 : bytes);
    free(bytes);
    if (!wide) {
        report(owner, L"Cannot read", name, ERROR_NOT_ENOUGH_MEMORY);
        return;
    }
    [[owner]] wchar_t *lines = with_returns(wide);
    free(wide);
    if (!lines) {
        report(owner, L"Cannot read", name, ERROR_NOT_ENOUGH_MEMORY);
        return;
    }
    set_document(lines, full);
    free(lines);
}

// Writes beside the file and then replaces it, so a failure leaves it intact.
static bool write_file(const wchar_t *name, const char *bytes)
{
    wchar_t temporary[PATH_LENGTH + 8];
    _snwprintf(temporary, PATH_LENGTH + 7, L"%ls.tmp", name);
    temporary[PATH_LENGTH + 7] = L'\0';
    HANDLE file = CreateFileW(temporary, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    if (file == INVALID_HANDLE_VALUE)
        return false;
    DWORD length = (DWORD)strlen(bytes), written = 0;
    bool ok = WriteFile(file, bytes, length, &written, nullptr) && written == length;
    ok = CloseHandle(file) && ok;
    ok = ok && MoveFileExW(temporary, name, MOVEFILE_REPLACE_EXISTING);
    if (!ok) {
        DWORD code = GetLastError();
        DeleteFileW(temporary);
        SetLastError(code);
    }
    return ok;
}

static bool choose_file(HWND owner, wchar_t *name, bool saving)
{
    FileDialog dialog = {
        .size = sizeof dialog,
        .owner = owner,
        .filter = L"sci-calc files (*.calc)\0*.calc\0All files\0*.*\0",
        .file = name,
        .file_length = PATH_LENGTH,
        .default_extension = L"calc",
        .flags = HIDE_READ_ONLY | PATH_MUST_EXIST | (saving ? OVERWRITE_PROMPT : FILE_MUST_EXIST),
    };
    return saving ? GetSaveFileNameW(&dialog) : GetOpenFileNameW(&dialog);
}

bool editor_save(HWND owner, bool choose_name)
{
    wchar_t name[PATH_LENGTH];
    wcscpy(name, path);
    if ((choose_name || !*name) && !choose_file(owner, name, true))
        return false;
    [[owner]] char *contents = window_utf8(control);
    if (!contents) {
        report(owner, L"Cannot save", name, ERROR_NOT_ENOUGH_MEMORY);
        return false;
    }
    bool fits = strlen(contents) <= FILE_LIMIT;
    bool ok = fits && write_file(name, contents);
    DWORD code = fits ? GetLastError() : TOO_LARGE;
    free(contents);
    if (!ok) {
        report(owner, L"Cannot save", name, code);
        return false;
    }
    wcsncpy(path, name, PATH_LENGTH - 1);
    modified = false;
    show_title();
    wchar_t *end = wcsrchr(name, L'\\');
    if (end) {
        end[1] = L'\0';
        SetCurrentDirectoryW(name);
    }
    return true;
}

bool editor_may_discard(HWND owner)
{
    if (!modified)
        return true;
    int answer = MessageBoxW(owner, L"Save the changes to the library file?", L"sci-calc",
                             MB_YESNOCANCEL | MB_ICONQUESTION);
    return answer == IDNO || (answer == IDYES && editor_save(owner, false));
}

void editor_new(HWND owner)
{
    if (!editor_may_discard(owner))
        return;
    SetWindowTextW(control, L"");
    path[0] = L'\0';
    modified = false;
    show_title();
}

void editor_open(HWND owner)
{
    wchar_t name[PATH_LENGTH] = L"";
    if (editor_may_discard(owner) && choose_file(owner, name, false))
        editor_load(owner, name);
}

void editor_run(void)
{
    [[owner]] char *source = window_utf8(control);
    if (!source)
        return;
    const wchar_t *name = wcsrchr(path, L'\\');
    [[owner]] char *file = wide_to_utf8(name ? name + 1 : L"editor");
    char label[320];
    snprintf(label, sizeof label, "> run %s", file ? file : "editor");
    free(file);
    engine_eval(source, label);
    free(source);
}

void editor_show_line(int line)
{
    LRESULT start = SendMessageW(control, EM_LINEINDEX, (WPARAM)(line - 1), 0);
    if (line < 1 || start < 0)
        return;
    LRESULT length = SendMessageW(control, EM_LINELENGTH, (WPARAM)start, 0);
    SendMessageW(control, EM_SETSEL, (WPARAM)start, (LPARAM)(start + length));
    SendMessageW(control, EM_SCROLLCARET, 0, 0);
}
