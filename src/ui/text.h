#pragma once
#include <windows.h>

// Conversions between the UTF-8 of the core and the UTF-16 of Windows. Both
// return null if out of memory or the text is not valid; the caller frees.

[[owner]] wchar_t *utf8_to_wide(const char *text);
[[owner]] char *wide_to_utf8(const wchar_t *text);
// The text of a window, as UTF-8.
[[owner]] char *window_utf8(HWND window);
