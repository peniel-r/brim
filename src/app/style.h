#ifndef BRIM_STYLE_H
#define BRIM_STYLE_H

#include "render/render.h"
#include "script/config.h"

// The colors of the bar and its panels. While a contrast theme is on in Windows, they come from that
// theme instead of the configuration.

typedef struct {
    uint32_t background, foreground;
    uint32_t highlight; // For what the pointer or the keyboard has selected
    bool     contrast;
} Style;

Style style_get(const Config *config);

// The color that the user gave to a single thing, or `otherwise` if there is none or it may not be used
uint32_t style_own(const Style *style, uint32_t own, uint32_t otherwise);
uint32_t style_faded(const Style *style, uint32_t color, float opacity); // For what matters less

// Marks what is selected. `under` is the color behind it: a contrast theme gets a frame, so the text
// on it keeps its color.
void style_highlight(const Style *style, Surface *surface, float x, float y, float width, float height, float radius,
                     uint32_t under);

#endif
