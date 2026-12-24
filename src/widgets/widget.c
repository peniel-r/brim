#include "widgets/widget.h"

#include <stdio.h>
#include <string.h>

constexpr uint32_t MOUSE_BUDGET_MS = 50;

static const WidgetType *const TYPES[] = { &WIDGET_BATTERY,  &WIDGET_BUTTON,        &WIDGET_CLOCK, &WIDGET_CPU,
                                           &WIDGET_KEYBOARD, &WIDGET_LUA,           &WIDGET_MEDIA, &WIDGET_MEMORY,
                                           &WIDGET_NETWORK,  &WIDGET_NOTIFICATIONS, &WIDGET_TEXT,  &WIDGET_TITLE,
                                           &WIDGET_VOLUME,   &WIDGET_WMSTACK };

bool widget_init(Widget *widget, const WidgetConfig *config, const WidgetHost *host, char *error, size_t cap) {
    *widget                = (Widget){ .config = config };
    const WidgetType *type = nullptr;
    for (size_t i = 0; i < sizeof(TYPES) / sizeof(TYPES[0]); i++) {
        type = StrEq(s(TYPES[i]->name), config->type) ? TYPES[i] : type;
    }
    if (type == nullptr) {
        snprintf(error, cap, "unknown widget type '" STR_FMT "'", STR_ARG(config->type));
        return false;
    }
    widget->type        = type;
    widget->interval_ms = config->interval_ms != 0 ? config->interval_ms : type->interval_ms;
    widget->format      = config->format.length > 0 || type->format == nullptr ? config->format : s(type->format);
    String unknown      = type->fields.count > 0 ? format_unknown(widget->format, type->fields) : (String){};
    if (unknown.length > 0) {
        snprintf(error, cap, "%s: '" STR_FMT "' is not a known field", type->name, STR_ARG(unknown));
        return false;
    }
    return type->init == nullptr || type->init(widget, host, error, cap);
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

void widget_reserve(Widget *widget, void *state) {
    Output out            = { .data = widget->widest.data, .cap = sizeof(widget->widest.data) };
    bool   found          = format_widest(&out, widget->format, widget->type->fields, state);
    widget->widest.length = found ? out.length : 0;
}

bool widget_set(Widget *widget, String text) {
    if (widget->type->set == nullptr) {
        return false;
    }
    widget->type->set(widget, text);
    widget->was_set = true;
    widget_wake(widget);
    return true;
}

void widget_inherit(Widget *widget, const Widget *previous) {
    if (previous->was_set && StrEq(widget->config->name, previous->config->name)) {
        widget_set(widget, str_view(previous->texts[0].data, previous->texts[0].length));
    }
}

const char *widget_button_name(MouseAction action) {
    static const char *const NAMES[] = { [MOUSE_LEFT] = "left", [MOUSE_RIGHT] = "right", [MOUSE_MIDDLE] = "middle" };
    return NAMES[action];
}

bool widget_reacts(const Widget *widget) {
    return widget->config->panel.length > 0 || widget->type->mouse != nullptr || widget->config->on_click > 0 ||
           widget->config->on_scroll > 0;
}

size_t widget_describe(const Widget *widget, size_t index, char *text, size_t cap) {
    const WidgetConfig *config = widget->config;
    String              shown  = str_view(widget->texts[index].data, widget->texts[index].length);
    String              label  = config->label;
    Output              out    = { .data = text, .cap = cap };
    if (label.length == 0 && config->icon.length > 0 && widget->type->label != nullptr) {
        label = s(widget->type->label);
    }
    if (label.length == 0 && shown.length == 0) {
        label = config->panel.length > 0 ? config->panel : s(widget->type->name);
    }
    output_text(&out, label);
    output_text(&out, label.length > 0 && shown.length > 0 ? S(", ") : S(""));
    output_text(&out, shown);
    return out.length;
}

void widget_mouse(Widget *widget, const WidgetContext *context, const MouseInput *input, char *error, size_t cap) {
    if (widget->type->mouse == nullptr || !widget->type->mouse(widget, context, input)) {
        bool scroll   = input->action == MOUSE_SCROLL;
        int  function = scroll ? widget->config->on_scroll : widget->config->on_click;
        if (function <= 0) {
            return;
        }
        lua_State *L = context->script->L;
        lua_rawgeti(L, LUA_REGISTRYINDEX, function);
        if (scroll) {
            lua_pushinteger(L, input->steps);
        } else {
            lua_pushstring(L, widget_button_name(input->action));
        }
        script_call(context->script, 1, 0, MOUSE_BUDGET_MS, error, cap);
    }
    widget_wake(widget);
}

static bool update_text(Widget *widget, const WidgetContext *context, WidgetText *text) {
    char   next[WIDGET_TEXT_CAP];
    size_t length = widget->type->update(widget, context, next, sizeof(next));
    for (size_t i = 0; i < length; i++) {
        next[i] = (unsigned char)next[i] < ' ' ? ' ' : next[i]; // A bar has one line
    }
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
    for (size_t i = 0; i < count && i < MAX_BARS; i++) {
        if (update_text(widget, &(WidgetContext){ script, monitors[i] }, &widget->texts[i])) {
            changed |= UINT32_C(1) << i;
        }
    }
    return changed;
}
