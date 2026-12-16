#pragma once
#include <windows.h>

// Dark and light colours for the native controls and the window frame, and the
// screen's scale. The plot panel picks its own colours from theme_dark().

void theme_start(void); // follows the system's app theme; sets DPI awareness
bool theme_dark(void);
void theme_toggle(void);
// A length given for 96 DPI, in pixels of this screen.
int theme_scale(int length);

// Applies the current theme to a window's frame or a control's scroll bars.
void theme_frame(HWND window);
void theme_control(HWND control);
HBRUSH theme_background(void);
// For WM_CTLCOLOREDIT and WM_CTLCOLORSTATIC.
LRESULT theme_field_colors(HDC context);
// For WM_DRAWITEM of an owner-drawn button.
void theme_button(const DRAWITEMSTRUCT *item);
