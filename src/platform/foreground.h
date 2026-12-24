#ifndef BRIM_FOREGROUND_H
#define BRIM_FOREGROUND_H

#include <windows.h>

// The window that the user works in

typedef struct ForegroundWatch ForegroundWatch;

HWND foreground_window(void); // nullptr on the desktop, parts of Windows' shell and our own pop-ups

bool foreground_is_fullscreen(const RECT *monitor); // Whether it fills this monitor, as videos and games do

// Sends `message` with `wparam` to `window` when another window or another title comes to the
// foreground. Use it from one thread that handles messages. nullptr on failure.
ForegroundWatch *foreground_watch(HWND window, UINT message, WPARAM wparam);
void             foreground_unwatch(ForegroundWatch *watch); // Accepts nullptr

#endif
