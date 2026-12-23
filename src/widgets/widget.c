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

static bool update_text(Widget *widget, const WidgetContext *context, WidgetText *text) {
    char   next[WIDGET_TEXT_CAP];
    size_t length = widget->type->update(widget, context, next, sizeof(next));
    if (StrEq(str_view(next, length), str_view(text->data, text->length))) {
        return false;
    }
    memcpy(text->data, next, length);
    text->length = length;
    return true;
}

uint32_t widget_tick(Widget *widget, Script *script, const String *monitors, size_t count, uint64_t now_ms) {
    // The second test catches a system clock that was set back
    if (now_ms < widget->due_ms && widget->due_ms - now_ms <= widget->interval_ms) {
        return 0;
    }
    // Due times are multiples of the interval, so widgets wake the computer together
    widget->due_ms = (now_ms / widget->interval_ms + 1) * widget->interval_ms;

    if (!widget->type->per_monitor) {
        return update_text(widget, &(WidgetContext){ .script = script }, &widget->texts[0]);
    }
    uint32_t changed = 0;
    for (size_t i = 0; i < count && i < MAX_MONITORS; i++) {
        if (update_text(widget, &(WidgetContext){ script, monitors[i] }, &widget->texts[i])) {
            changed |= UINT32_C(1) << i;
        }
    }
    return changed;
}
