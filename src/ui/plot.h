#pragma once
#include <stddef.h>
#include <windows.h>

// The plot panel: a child window. Wheel and +/- zoom, drag and arrows pan. It
// asks the engine for new samples whenever its view or size changes.

HWND plot_create(HWND parent);
void plot_show(HWND panel, double x0, double x1);
void plot_samples(HWND panel, double x0, double x1, const double *samples, size_t count);
