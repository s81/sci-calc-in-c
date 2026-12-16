#pragma once
#include <windows.h>

// The library file being edited: its edit control, path and unsaved changes.
// Opening or saving makes the file's folder current, so that the input line can
// import it by name.

bool editor_create(HWND parent);
HWND editor_control(void);
// Call when the edit control reports a change.
void editor_changed(void);
void editor_new(HWND owner);
void editor_open(HWND owner);
void editor_load(HWND owner, const wchar_t *path);
// False if not saved: cancelled, or the reason has been shown.
bool editor_save(HWND owner, bool choose_name);
// False if the user wants to keep editing unsaved changes.
bool editor_may_discard(HWND owner);
void editor_run(void);
// Selects a line, counted from 1.
void editor_show_line(int line);
