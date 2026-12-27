#ifndef BRIM_TRAY_H
#define BRIM_TRAY_H

#include "platform/tray_table.h"

// Stands in for the tray of Windows, which has no way to ask what is in it: programs look for a window of a certain
// class, and ours is found first. It reads what arrives and passes it on, so the real tray works as before, also after
// Brim has ended. Use it through SERVICE_TRAY. Tests must not: it changes the tray of the computer that runs them.

typedef struct Tray Tray;

// Sends `message` with `wparam` to `window` when an icon changes, at most ten times a second. nullptr on failure. There
// can be only one.
Tray *tray_open(HWND window, UINT message, WPARAM wparam);
void  tray_close(Tray *tray); // Accepts nullptr

// For use while it is open; without it there are no icons

// Those that a user should see, in the order in which they came. An icon without a name gets that of its program.
// Returns how many.
size_t tray_list(TrayIcon *icons, size_t max);

// Tells the program of a click. `at` is where its menu should open, in pixels of the screen. Only for the main thread.
void tray_click(uint32_t id, TrayAction action, POINT at);

typedef struct {
    uint32_t width, height;
    String   data; // As PICTURE_PIXELS in picture.h
} TrayPixels;

// Copies a picture into the arena. False if the icon has another one by now. For any thread.
bool tray_picture(uint32_t id, unsigned picture, Arena *arena, TrayPixels *out);

#endif
