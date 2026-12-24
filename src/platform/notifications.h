#ifndef BRIM_NOTIFICATIONS_H
#define BRIM_NOTIFICATIONS_H

#include <windows.h>

// How many notifications wait in Windows' notification center

typedef struct Notifications Notifications; // A watch for changes, with a thread of its own

// Sends `message` with `wparam` to `window` when the number changes. nullptr on failure.
Notifications *notifications_open(HWND window, UINT message, WPARAM wparam);
void           notifications_close(Notifications *watch); // Accepts nullptr. No message is sent afterwards

unsigned notifications_count(const Notifications *watch); // 0 if Windows does not let us see them

#endif
