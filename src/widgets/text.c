#include "widgets/widget.h"

#include <stdio.h>

// Shows what another program sends with `brimc set <name> <text>`; `format` is the text before that

static void text_set(Widget *widget, String text) {
    WidgetText *given = &widget->state.given;
    Output      out   = { .data = given->data, .cap = sizeof(given->data) };
    output_text(&out, text);
    given->length = out.length;
}

static bool text_init(Widget *widget, [[maybe_unused]] const WidgetHost *host, char *error, size_t cap) {
    if (widget->config->name.length == 0) {
        snprintf(error, cap, "text: the widget needs a 'name'");
        return false;
    }
    text_set(widget, widget->format);
    return true;
}

static size_t text_update(Widget *widget, [[maybe_unused]] const WidgetContext *context, char *text, size_t cap) {
    const WidgetText *given = &widget->state.given;
    Output            out   = { .data = text, .cap = cap };
    output_text(&out, str_view(given->data, given->length));
    return out.length;
}

const WidgetType WIDGET_TEXT = { .name        = "text",
                                 .animated    = true,
                                 .needs_more  = true,
                                 .interval_ms = 24 * 60 * 60 * 1000, // Changes only when it is set
                                 .init        = text_init,
                                 .update      = text_update,
                                 .set         = text_set };
