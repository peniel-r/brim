#ifndef BRIM_STRIP_H
#define BRIM_STRIP_H

#include "app/state.h"

// Icons that a widget shows instead of a text; see Widget.strip. Its parts are the icons and, if there are more of
// them, an arrow. Each is used, selected and named on its own. Positions are in device-independent pixels.

typedef struct {
    float x, width; // From the start of what is inside the widget's padding
} StripPlace;

size_t     strip_parts(const Item *item); // 0 if it has no strip
float      strip_width(const Item *item, const Text *arrow);
StripPlace strip_place(const Item *item, const Text *arrow, size_t part);
size_t     strip_part_at(const Item *item, const Text *arrow, float x); // The nearest one, or SIZE_MAX without any

uint32_t strip_key(const Item *item, size_t part); // The id of the icon, which it keeps when others go; 0 for the arrow
// Where the part with this key is now that the strip has changed. If it is gone, the one in its place, with its key
size_t strip_follow(const Item *item, size_t part, uint32_t *key);
String strip_name(const Item *item, size_t part);

// `x` is where the inside of the widget starts, and `selected` a part or SIZE_MAX
void strip_draw(Surface *surface, const Item *item, const Text *arrow, float x, size_t selected, uint32_t color);

// Shows the name of a part after the pointer has rested on it. For each WM_MOUSEMOVE, whose lParam is `position`;
// `area` is the part, in pixels of the bar's window.
void strip_tip(HWND bar, const Item *item, size_t part, RECT area, LPARAM position);
void strip_hide_tip(void);
void strip_forget_tip(void); // Its window goes with the first bar

#endif
