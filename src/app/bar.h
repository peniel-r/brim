#ifndef BRIM_BAR_H
#define BRIM_BAR_H

#include "platform/accessible.h"
#include "platform/backdrop.h"
#include "platform/monitor.h"
#include "render/render.h"
#include "script/config.h"

// The window of the bar on one monitor: where it is, and hiding it at the edge of the screen

constexpr UINT WM_BRIM_APPBAR = WM_APP + 2; // Windows' notifications for bars that reserve space

typedef enum {
    BAR_SHOWN,
    BAR_HIDING, // On its way out
    BAR_HIDDEN, // Only an invisible strip at the edge is left, which notices the pointer
} BarState;

typedef struct {
    HWND        window;
    Surface    *surface;
    Accessible *accessible;
    RECT        monitor;
    RECT        area; // With its margins, in physical pixels
    RECT        rect; // Of the window while it is shown
    char        monitor_name[MONITOR_NAME_CAP];
    int         number; // Of the monitor, as in \\.\DISPLAY2
    bool        primary;
    float       width; // Device-independent pixels
    bool        bottom;
    bool        reserved;
    BarState    state;
    HWND        cover; // The full-screen window that it stays under, or nullptr
    Backdrop    backdrop;
    int         away; // How often bar_step has found the pointer elsewhere in a row
} Bar;

bool bar_create(Bar *bar, HMONITOR monitor, const wchar_t *window_class, Renderer *renderer, const Config *config);
void bar_destroy(Bar *bar);
void bar_set_backdrop(Bar *bar, Backdrop backdrop);
void bar_place(Bar *bar, const Config *config); // Again, after something else at the edge has changed

void bar_cover(Bar *bar); // Goes under a window that fills the monitor, or comes back
void bar_reveal(Bar *bar);
// Call this about every BAR_STEP_MS while the bar hides automatically and is not hidden. It hides
// the bar some time after the pointer has left, unless `busy`. False once it is hidden.
constexpr UINT BAR_STEP_MS = 250;
bool           bar_step(Bar *bar, bool busy);

#endif
