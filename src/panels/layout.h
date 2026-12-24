#ifndef BRIM_LAYOUT_H
#define BRIM_LAYOUT_H

#include "panels/panel.h"

// Arranges the parts of a panel in rows and columns. Clay does the work; only layout.c knows it.
// There can be one Layout at a time.

typedef struct Layout Layout;

typedef enum { ALIGN_START, ALIGN_CENTER, ALIGN_END } LayoutAlign;

constexpr float LAYOUT_FIT  = 0;  // As large as the content
constexpr float LAYOUT_GROW = -1; // Takes the space that is left

typedef struct {
    bool        row;           // Its parts are side by side instead of below each other
    float       width, height; // Or LAYOUT_FIT or LAYOUT_GROW
    float       min_width, min_height;
    float       padding_x, padding_y, gap;
    LayoutAlign align_x, align_y;
} LayoutBox;

Layout *layout_create(MeasureText measure); // nullptr if there is no memory
void    layout_destroy(Layout *layout);     // Accepts nullptr

// Texts have to stay until layout_end
void layout_begin(Layout *layout, PanelView *view, float width); // LAYOUT_FIT: as wide as the content
// Between a box and its end come its parts. `item` is what is drawn in its place; nullptr for nothing.
void layout_box(Layout *layout, const LayoutBox *box, const PanelItem *item);
void layout_box_end(Layout *layout);
// Between these two come parts that scroll if they are higher than `height`. Not inside each other.
void layout_scroll(Layout *layout, int id, float height, const LayoutBox *inside);
void layout_scroll_end(Layout *layout);
void layout_text(Layout *layout, String text, bool icon, PanelRole role, uint32_t color); // Wraps at spaces
bool layout_end(Layout *layout); // Fills in the view. False if there is too much in it

#endif
