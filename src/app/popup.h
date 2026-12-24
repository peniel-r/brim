#ifndef BRIM_POPUP_H
#define BRIM_POPUP_H

#include "app/style.h"
#include "panels/panel.h"
#include "render/render.h"

// The window that shows a panel beside the bar. There is at most one. It closes when the user clicks
// elsewhere or presses Escape. Tab and the arrows select an item, Enter or the space bar uses it, and
// Page Up and Page Down do the same as the mouse wheel.

typedef struct {
    const void          *owner; // Identifies what opened it
    PanelSource          source;
    const History       *history;  // For the panel; only read by popup_open. nullptr if there is none
    const WeatherReport *weather;  // The same
    Script              *script;   // Close the popup before closing it
    Renderer            *renderer; // Call popup_destroy before destroying it
    HWND                 host;     // Gets `message` with popup_id() when the panel has news
    UINT                 message;
    bool                 by_keyboard; // Starts with an item selected
    float                font_size;
    Style                style;
    RECT                 monitor;        // Physical pixels, like the next two members
    int                  center_x, edge; // The panel starts at the height `edge`
    bool                 above;          // or ends there
    UINT                 dpi;
} PopupOptions;

bool        popup_open(const PopupOptions *options); // Closes the previous one
void        popup_close(void);                       // It fades, but is no longer in use
void        popup_destroy(void);                     // At once
const void *popup_owner(void);                       // nullptr while closed

WPARAM popup_id(void);
void   popup_refresh(void); // Shows the panel's news

#endif
