#ifndef BRIM_ROWS_H
#define BRIM_ROWS_H

#include "panels/panel.h"

// For panels that list names and values. The rows are added from top to bottom, and the height of the
// view grows with them.

constexpr float ROWS_HEIGHT  = 24;
constexpr float ROWS_VALUE_X = 110; // From the left edge of a row

void rows_begin(PanelView *view);

PanelItem rows_item(PanelView *view, float height); // An item as wide as the panel, to be filled in and added

[[gnu::format(printf, 3, 4)]] void rows_add(PanelView *view, char *name, const char *format, ...);

void rows_button(PanelView *view, String icon, String text, int action); // The last row

#endif
