#ifndef BRIM_POPUP_H
#define BRIM_POPUP_H

#include "panels/panel.h"
#include "render/render.h"

// The window that shows a panel beside the bar. There is at most one. It closes when the user clicks
// elsewhere or presses Escape.

typedef struct {
    const void      *owner; // Identifies what opened it
    const PanelType *type;
    Renderer        *renderer; // Close the popup before destroying it
    HWND             host;     // Gets `message` with popup_id() when the panel has news
    UINT             message;
    float            font_size;
    uint32_t         background, foreground, hover;
    RECT             monitor;        // Physical pixels, like the next two members
    int              center_x, edge; // The panel starts at the height `edge`
    bool             above;          // or ends there
    UINT             dpi;
} PopupOptions;

bool        popup_open(const PopupOptions *options); // Closes the previous one
void        popup_close(void);
const void *popup_owner(void); // nullptr while closed

WPARAM popup_id(void);
void   popup_refresh(void); // Shows the panel's news

#endif
