#ifndef BRIM_BACKDROP_H
#define BRIM_BACKDROP_H

#include <windows.h>

// Lets Windows blur what is behind a window. The window has to pass WM_NCACTIVATE on with TRUE as its
// `wparam`, or Windows shows a plain color while the window is not active.

typedef struct {
    bool  on;
    bool  dark;   // The tint
    float radius; // Of the window's corners, from backdrop_radius
} Backdrop;

bool  backdrop_available(void);      // From Windows 11 22H2 on
float backdrop_radius(float radius); // The nearest one that Windows has: 0, 4 or 8
void  backdrop_set(HWND window, const Backdrop *backdrop);

#endif
