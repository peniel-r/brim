#ifndef BRIM_STYLE_H
#define BRIM_STYLE_H

#include "platform/backdrop.h"
#include "render/render.h"
#include "script/config.h"

// The colors of the bar and its panels. While a contrast theme is on in Windows, they come from that
// theme instead of the configuration.

typedef struct {
    uint32_t     background, foreground;
    uint32_t     highlight; // For what the pointer or the keyboard has selected
    uint32_t     accent;    // For sliders, what is on, selected items, and in icons with two colors
    uint32_t     control;   // Behind inputs and choices
    uint32_t     focus;     // Around what the keyboard has selected
    uint32_t     border;    // 0: none
    float        border_width, radius;
    bool         contrast;
    BackdropKind backdrop;
} Style;

Style    style_bar(const Config *config);
Style    style_panel(const Config *config);
Backdrop style_backdrop(const Style *style); // What the window needs

// The color that the user gave to a single thing, or `otherwise` if there is none or it may not be used
uint32_t style_own(const Style *style, uint32_t own, uint32_t otherwise);
uint32_t style_faded(const Style *style, uint32_t color, float opacity); // For what matters less

// Marks what is selected. `under` is the color behind it: a contrast theme gets a frame, so the text
// on it keeps its color.
void style_highlight(const Style *style, Surface *surface, float x, float y, float width, float height, float radius,
                     uint32_t under);

#endif
