#ifndef BRIM_MOUSE_H
#define BRIM_MOUSE_H

#include <windows.h>

int  mouse_wheel_steps(WPARAM wparam); // Whole notches of a WM_MOUSEWHEEL; what is left counts for the next one
void mouse_track_leave(HWND window);   // Asks for one WM_MOUSELEAVE

#endif
