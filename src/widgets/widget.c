#include "widgets/widget.h"

#include <stdio.h>
#include <string.h>

static const WidgetType *const TYPES[] = { &WIDGET_CLOCK, &WIDGET_CPU, &WIDGET_LUA, &WIDGET_WMSTACK };

bool widget_init(Widget *widget, const WidgetConfig *config, const WidgetHost *host, char *error, size_t cap) {
    *widget = (Widget){ .config = config };
    for (size_t i = 0; i < sizeof(TYPES) / sizeof(TYPES[0]); i++) {
        if (StrEq(s(TYPES[i]->name), config->type)) {
            widget->type        = TYPES[i];
            widget->interval_ms = config->interval_ms != 0 ? config->interval_ms : TYPES[i]->interval_ms;
            return TYPES[i]->init == nullptr || TYPES[i]->init(widget, host, error, cap);
        }
    }
    snprintf(error, cap, "unknown widget type '" STR_FMT "'", STR_ARG(config->type));
    return false;
}

void widget_destroy(Widget *widget) {
    if (widget->type != nullptr && widget->type->destroy != nullptr) {
        widget->type->destroy(widget);
    }
    widget->type = nullptr;
}

void widget_wake(Widget *widget) {
    widget->due_ms = 0;
}

bool widget_tick(Widget *widget, Script *script, uint64_t now_ms) {
    // The second test catches a system clock that was set back
    if (now_ms < widget->due_ms && widget->due_ms - now_ms <= widget->interval_ms) {
        return false;
    }
    // Due times are multiples of the interval, so widgets wake the computer together
    widget->due_ms = (now_ms / widget->interval_ms + 1) * widget->interval_ms;

    char   text[WIDGET_TEXT_CAP];
    size_t len = widget->type->update(widget, script, text, sizeof(text));
    if (StrEq(str_view(text, len), str_view(widget->text, widget->length))) {
        return false;
    }
    memcpy(widget->text, text, len);
    widget->length = len;
    return true;
}
