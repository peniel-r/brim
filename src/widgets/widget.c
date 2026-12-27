#include "widgets/widget.h"

#include "platform/media.h"

#include <stdio.h>
#include <string.h>

constexpr uint32_t MOUSE_BUDGET_MS = 50;

static const WidgetType *const TYPES[] = { &WIDGET_BATTERY,  &WIDGET_BUTTON,        &WIDGET_CLOCK,   &WIDGET_CPU,
                                           &WIDGET_KEYBOARD, &WIDGET_LUA,           &WIDGET_MEDIA,   &WIDGET_MEMORY,
                                           &WIDGET_NETWORK,  &WIDGET_NOTIFICATIONS, &WIDGET_SYSTRAY, &WIDGET_TEXT,
                                           &WIDGET_TITLE,    &WIDGET_VOLUME,        &WIDGET_WEATHER, &WIDGET_WMSTACK };

size_t widget_list(SettingsWidget *list, size_t max) {
    size_t count = 0;
    for (size_t i = 0; i < sizeof(TYPES) / sizeof(TYPES[0]) && count < max; i++) {
        list[count++] = (SettingsWidget){ TYPES[i]->name, TYPES[i]->panel != nullptr, TYPES[i]->needs_more };
    }
    return count;
}

static bool find_status(const WidgetType *type, String name) {
    for (size_t i = 0; i < type->statuses.count; i++) {
        if (StrEq(s(type->statuses.items[i].name), name)) {
            return true;
        }
    }
    return false;
}

static bool check_status(const WidgetType *type, String name, bool for_all, const char *where, char *error,
                         size_t cap) {
    if (for_all || find_status(type, name)) {
        return true;
    }
    snprintf(error, cap, "%s: '" STR_FMT "' in '%s' is not a known status", type->name, STR_ARG(name), where);
    return false;
}

static bool can_show(const WidgetType *type, const WidgetConfig *config, Display display) {
    return display != DISPLAY_TELLTALE || type->statuses.count > 0 || config->icon.length > 0 ||
           config->image.length > 0;
}

// Checks what the displays need
static bool init_display(Widget *widget, char *error, size_t cap) {
    const WidgetConfig *config = widget->config;
    const WidgetType   *type   = widget->type;
    for (size_t i = 0; i < config->icon_count; i++) {
        if (!check_status(type, config->icons[i].status, config->icons[i].for_all, "icons", error, cap)) {
            return false;
        }
    }
    for (size_t i = 0; i < config->look_count; i++) {
        if (!check_status(type, config->looks[i].status, config->looks[i].for_all, "styles", error, cap)) {
            return false;
        }
    }
    if (!can_show(type, config, widget->display)) {
        snprintf(error, cap, "%s: the display 'telltale' needs an 'icon' here", type->name);
        return false;
    }
    if (config->clickable && !widget_reacts(widget)) {
        snprintf(error, cap, "%s: 'clickable' needs a 'panel' or 'on_click' here", type->name);
        return false;
    }
    return true;
}

// Like the type `lua`, with what the script says about it
static const WidgetType *own_type(Widget *widget, const OwnType *own) {
    widget->own             = WIDGET_LUA;
    widget->own.name        = own->name.data;
    widget->own.label       = own->label.length > 0 ? own->label.data : nullptr;
    widget->own.panel       = own->panel.length > 0 ? own->panel.data : nullptr;
    widget->own.statuses    = own->statuses;
    widget->own.animated    = own->animated;
    widget->own.interval_ms = own->interval_ms;
    return &widget->own;
}

bool widget_init(Widget *widget, const WidgetConfig *config, const WidgetHost *host, char *error, size_t cap) {
    *widget                = (Widget){ .config = config };
    const WidgetType *type = config->own != nullptr ? own_type(widget, config->own) : nullptr;
    for (size_t i = 0; type == nullptr && i < sizeof(TYPES) / sizeof(TYPES[0]); i++) {
        type = StrEq(s(TYPES[i]->name), config->type) ? TYPES[i] : type;
    }
    if (type == nullptr) {
        snprintf(error, cap, "unknown widget type '" STR_FMT "'", STR_ARG(config->type));
        return false;
    }
    widget->type        = type;
    widget->interval_ms = config->interval_ms != 0 ? config->interval_ms : type->interval_ms;
    widget->display     = config->display;
    if (config->display_styled && (config->display == DISPLAY_TEXT || !can_show(type, config, config->display))) {
        widget->display = type->display;
    }
    char *format   = widget->display == DISPLAY_EXTENDED && type->extended != nullptr ? type->extended : type->format;
    widget->format = config->format.length > 0 || format == nullptr ? config->format : s(format);
    String unknown = type->fields.count > 0 ? format_unknown(widget->format, type->fields) : (String){};
    if (unknown.length > 0) {
        snprintf(error, cap, "%s: '" STR_FMT "' is not a known field", type->name, STR_ARG(unknown));
        return false;
    }
    if (!init_display(widget, error, cap)) {
        return false;
    }
    if (media_is_cover(config->image) && type != &WIDGET_MEDIA) {
        snprintf(error, cap, "%s: the image '" MEDIA_COVER "' is only for the type 'media'", type->name);
        return false;
    }
    uint32_t tray_id;
    unsigned tray_picture;
    if (tray_picture_parse(config->image, &tray_id, &tray_picture)) {
        snprintf(error, cap, "%s: '" STR_FMT "' cannot be an 'image'", type->name, STR_ARG(config->image));
        return false;
    }
    widget_show_image(widget, media_is_cover(config->image) ? (String){} : config->image);
    if (config->image.length > sizeof(widget->image_data)) {
        snprintf(error, cap, "%s: the name in 'image' is too long", type->name);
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

void widget_show_image(Widget *widget, String image) {
    image = image.length <= sizeof(widget->image_data) ? image : (String){};
    if (!StrEq(image, widget->image)) {
        if (image.length > 0) {
            memcpy(widget->image_data, image.data, image.length);
        }
        widget->image         = str_view(widget->image_data, image.length);
        widget->image_changed = true;
    }
}

void widget_record(Widget *widget, size_t series, float value) {
    history_add(&widget->history[series], widget->interval_ms, GetTickCount64(), value);
}

String widget_icon(const Widget *widget, size_t status) {
    if (!widget_shows_status(widget)) {
        return widget->config->icon;
    }
    const WidgetStatus *shown = &widget->type->statuses.items[status];
    for (size_t i = 0; i < widget->config->icon_count; i++) {
        if (StrEq(widget->config->icons[i].status, s(shown->name))) {
            return widget->config->icons[i].icon;
        }
    }
    return s(shown->icon);
}

bool widget_alerts(const Widget *widget, size_t status) {
    return widget_shows_status(widget) && widget->type->statuses.items[status].alert;
}

const StatusLook *widget_look(const Widget *widget, size_t status) {
    for (size_t i = 0; i < widget->config->look_count && widget->type->statuses.count > 0; i++) {
        if (StrEq(widget->config->looks[i].status, s(widget->type->statuses.items[status].name))) {
            return &widget->config->looks[i];
        }
    }
    return nullptr;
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

String widget_panel(const Widget *widget) {
    const WidgetConfig *config = widget->config;
    bool                wanted = config->clickable || widget->type->opens;
    bool                own    = wanted && config->panel.length == 0 && widget->type->panel != nullptr;
    return own ? s(widget->type->panel) : config->panel;
}

bool widget_reacts(const Widget *widget) {
    return widget_panel(widget).length > 0 || widget->type->mouse != nullptr || widget->config->on_click > 0 ||
           widget->config->on_scroll > 0;
}

size_t widget_describe(const Widget *widget, size_t index, char *text, size_t cap) {
    const WidgetConfig *config = widget->config;
    String              shown  = str_view(widget->texts[index].data, widget->texts[index].length);
    String              label  = config->label;
    String              panel  = widget_panel(widget);
    Output              out    = { .data = text, .cap = cap };
    if (label.length == 0 && (widget->image.length > 0 || widget_icon(widget, widget->statuses[index]).length > 0) &&
        widget->type->label != nullptr) {
        label = s(widget->type->label);
    }
    if (label.length == 0 && shown.length == 0) {
        label = panel.length > 0 ? panel : s(widget->type->name);
    }
    output_text(&out, label);
    if (widget->type->names_status && widget->display == DISPLAY_EXTENDED) {
        output_text(&out, S(", "));
        output_text(&out, s(widget->type->statuses.items[widget->statuses[index]].name));
    }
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

static bool update_text(Widget *widget, const WidgetContext *context, size_t index) {
    char        next[WIDGET_TEXT_CAP];
    WidgetText *text        = &widget->texts[index];
    size_t      length      = widget->type->update(widget, context, next, sizeof(next));
    widget->statuses[index] = widget->status;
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
        return update_text(widget, &(WidgetContext){ .script = script }, 0);
    }
    uint32_t changed = 0;
    for (size_t i = 0; i < count && i < MAX_BARS; i++) {
        if (update_text(widget, &(WidgetContext){ script, monitors[i] }, i)) {
            changed |= UINT32_C(1) << i;
        }
    }
    return changed;
}
