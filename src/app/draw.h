#ifndef BRIM_DRAW_H
#define BRIM_DRAW_H

#include "app/state.h"

// Lays out and draws the widgets on the bars, and keeps their texts up to date

void draw_all(void);
void draw_fade(void); // The next step of texts that fade

void draw_update(bool redraw); // Asks the widgets that are due; draws if something changed, or if `redraw`
void draw_wake(WPARAM widget); // Handles WM_BRIM_WIDGET
void draw_wake_all(void);

Text *draw_text_on(const Item *item, size_t bar); // nullptr if the widget shows nothing on this bar
float draw_hover_margin(const Item *item);        // How far its highlight reaches beside it

// How much of the item's width, inside its padding, is in front of the text for its picture; 0 without one
float draw_image_width(const Item *item, const Text *text);

#endif
