// Deliberately does not include files.h; see there.
// Paths are UTF-8, so they are converted for the wide functions of Windows. Two
// declarations stand in for windows.h, which the core does not include.
#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>

int __stdcall MultiByteToWideChar(unsigned, unsigned long, const char *, int, wchar_t *, int);
int __stdcall WideCharToMultiByte(unsigned, unsigned long, const wchar_t *, int, char *, int,
                                  const char *, int *);

enum { UTF8 = 65001, PATH_LENGTH = 1024 };

static int to_wide(const char *text, wchar_t *wide)
{
    return MultiByteToWideChar(UTF8, 0, text, -1, wide, PATH_LENGTH);
}

FILE *file_open(const char *path, const char *mode)
{
    wchar_t wide_path[PATH_LENGTH], wide_mode[PATH_LENGTH];
    if (!to_wide(path, wide_path) || !to_wide(mode, wide_mode))
        return nullptr;
    return _wfopen(wide_path, wide_mode);
}

void file_close(FILE *file) { fclose(file); }

bool file_full_path(const char *path, char *full, size_t size)
{
    wchar_t wide[PATH_LENGTH], whole[PATH_LENGTH];
    return to_wide(path, wide) && _wfullpath(whole, wide, PATH_LENGTH) &&
           WideCharToMultiByte(UTF8, 0, whole, -1, full, (int)size, nullptr, nullptr);
}
