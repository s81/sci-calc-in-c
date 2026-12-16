#include "text.h"

#include <stdlib.h>

wchar_t *utf8_to_wide(const char *text)
{
    int count = MultiByteToWideChar(CP_UTF8, 0, text, -1, nullptr, 0);
    if (count <= 0)
        return nullptr;
    wchar_t *wide = malloc((size_t)count * sizeof *wide);
    if (wide)
        MultiByteToWideChar(CP_UTF8, 0, text, -1, wide, count);
    return wide;
}

char *wide_to_utf8(const wchar_t *text)
{
    int size = WideCharToMultiByte(CP_UTF8, 0, text, -1, nullptr, 0, nullptr, nullptr);
    if (size <= 0)
        return nullptr;
    char *utf8 = malloc((size_t)size);
    if (utf8)
        WideCharToMultiByte(CP_UTF8, 0, text, -1, utf8, size, nullptr, nullptr);
    return utf8;
}

char *window_utf8(HWND window)
{
    int length = GetWindowTextLengthW(window);
    [[owner]] wchar_t *wide = malloc(((size_t)length + 1) * sizeof *wide);
    if (!wide)
        return nullptr;
    GetWindowTextW(window, wide, length + 1);
    char *utf8 = wide_to_utf8(wide);
    free(wide);
    return utf8;
}
