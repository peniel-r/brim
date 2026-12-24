#ifndef BRIM_CLIPBOARD_H
#define BRIM_CLIPBOARD_H

#include <stddef.h>
#include <windows.h>

// Text on Windows' clipboard. `window` is ours, on this thread.

bool   clipboard_write(HWND window, const wchar_t *text, size_t length);
size_t clipboard_read(HWND window, wchar_t *text, size_t cap); // The start of it, at most `cap` units

#endif
