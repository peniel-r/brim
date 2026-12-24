#ifndef BRIM_BACKDROP_H
#define BRIM_BACKDROP_H

#include <windows.h>

// Lets Windows show something behind a window that is partly transparent. The window has to pass WM_NCACTIVATE on with
// TRUE as its `wparam`, or Windows shows a plain color while the window is not active.

typedef enum {
    BACKDROP_NONE,
    BACKDROP_ACRYLIC,  // What is behind it, blurred, with a dark or light tint
    BACKDROP_MICA,     // The colors of the wallpaper
    BACKDROP_MICA_ALT, // The same, stronger
    BACKDROP_GLASS,    // What is behind it, blurred, without a tint
} BackdropKind;

typedef struct {
    BackdropKind kind;
    bool         dark;   // The tint
    float        radius; // Of the window's corners, from backdrop_radius
} Backdrop;

bool  backdrop_available(void);      // From Windows 11 22H2 on
float backdrop_radius(float radius); // The nearest one that Windows has: 0, 4 or 8
// To change from one kind to another, set BACKDROP_NONE in between
void backdrop_set(HWND window, const Backdrop *backdrop);

#endif
