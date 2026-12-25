#include "widgets/widget.h"

#include <stdio.h>

static bool button_init(Widget *widget, [[maybe_unused]] const WidgetHost *host, char *error, size_t cap) {
    if (widget->format.length == 0 && widget->config->icon.length == 0 && widget->config->image.length == 0) {
        snprintf(error, cap, "button: the widget needs an 'icon', an 'image' or a 'format'");
        return false;
    }
    return true;
}

static size_t button_update(Widget *widget, [[maybe_unused]] const WidgetContext *context, char *text, size_t cap) {
    Output out = { .data = text, .cap = cap };
    output_text(&out, widget->format);
    return out.length;
}

const WidgetType WIDGET_BUTTON = { .name         = "button",
                                   .interval_ms  = 24 * 60 * 60 * 1000, // Never changes
                                   .always_shown = true,
                                   .needs_more   = true,
                                   .init         = button_init,
                                   .update       = button_update };
