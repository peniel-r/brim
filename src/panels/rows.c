#include "panels/rows.h"

#include <stdarg.h>
#include <stdio.h>

constexpr float WIDTH         = 270;
constexpr float BUTTON_HEIGHT = 34;
constexpr float GAP           = 6;

void rows_begin(PanelView *view) {
    view->width  = WIDTH;
    view->height = PANEL_PADDING;
}

PanelItem rows_item(PanelView *view, float height) {
    PanelItem item = {
        .x = PANEL_PADDING, .y = view->height, .width = WIDTH - 2 * PANEL_PADDING, .height = height, .indent = 6
    };
    view->height += height;
    return item;
}

void rows_add(PanelView *view, char *name, const char *format, ...) {
    char    value[sizeof(((PanelItem *)nullptr)->text)], spoken[sizeof(((PanelItem *)nullptr)->label)];
    va_list args;
    va_start(args, format);
    vsnprintf(value, sizeof(value), format, args);
    va_end(args);
    snprintf(spoken, sizeof(spoken), "%s, %s", name, value);
    PanelItem item = rows_item(view, ROWS_HEIGHT);
    item.role      = PANEL_DIM;
    panel_label(&item, s(spoken));
    panel_add(view, item, s(name));
    // It lies on the first one, so screen readers get both at once
    panel_add(view,
              (PanelItem){ .x      = item.x + ROWS_VALUE_X,
                           .y      = item.y,
                           .width  = item.width - ROWS_VALUE_X,
                           .height = item.height,
                           .indent = item.indent },
              s(value));
}

void rows_button(PanelView *view, String icon, String text, int action) {
    view->height += GAP;
    PanelItem item = rows_item(view, BUTTON_HEIGHT);
    item.indent    = 34;
    item.action    = action;
    panel_add(view, item, text);
    item.indent = 6;
    item.action = 0;
    item.icon   = true;
    panel_add(view, item, icon);
    view->height += PANEL_PADDING;
}
