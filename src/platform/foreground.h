#ifndef BRIM_FOREGROUND_H
#define BRIM_FOREGROUND_H

#include <windows.h>

// The window that the user works in

typedef struct ForegroundWatch ForegroundWatch;

HWND foreground_window(void); // nullptr on the desktop, parts of Windows' shell and our own pop-ups

// Both write UTF-8, shortened to fit, and return its length
size_t foreground_title(HWND window, char *text, size_t cap);
size_t foreground_app(HWND window, char *text, size_t cap); // The name of its program, such as "notepad"

// The window that fills this monitor, as videos and games do, or nullptr. While the user works on another monitor, it
// is still `last`, the one that was found before.
HWND foreground_fullscreen(const RECT *monitor, HWND last);

// Sends `message` with `wparam` to `window` when another window or another title comes to the
// foreground, and when the window there begins or ends to fill its monitor. Use it from one thread that handles
// messages. nullptr on failure.
ForegroundWatch *foreground_watch(HWND window, UINT message, WPARAM wparam);
void             foreground_unwatch(ForegroundWatch *watch); // Accepts nullptr

#endif
