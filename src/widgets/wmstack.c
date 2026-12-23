#include "widgets/wmstack.h"

#include "base/json.h"
#include "platform/monitor.h"
#include "platform/pipe.h"
#include "widgets/widget.h"

#include <stdio.h>
#include <string.h>

static const wchar_t PROGRAM[] = L"wmstack";

typedef struct {
    JsonValue root, monitor;
    JsonValue zone;   // The selected one, or JSON_NONE if that is not on this monitor
    bool      in_use; // Has the selected zone, or is the primary monitor while no zone is selected
} State;

typedef struct {
    char  *data;
    size_t cap;
    size_t length;
    size_t offset; // Looks for the zone here
    size_t zone;   // and puts its number here
} Output;

static void put(Output *out, String text) {
    size_t count = str_clip(text, out->cap - out->length).length;
    if (count > 0) {
        memcpy(out->data + out->length, text.data, count);
        out->length += count;
    }
}

static void put_json(Output *out, JsonValue value) {
    out->length += json_text(value, out->data + out->length, out->cap - out->length);
}

static void put_layout(Output *out, const State *state) {
    put_json(out, json_get(state->monitor, S("layout")));
}

static void put_title(Output *out, const State *state) {
    put_json(out, json_get(state->zone, S("active")));
}

static void put_mode(Output *out, const State *state) {
    if (!state->in_use) {
        return;
    }
    if (json_bool(json_get(state->root, S("floating")))) {
        put(out, S("floating"));
    } else if (json_bool(json_get(state->root, S("fullscreen")))) {
        put(out, S("fullscreen"));
    }
}

static void put_zones(Output *out, const State *state) {
    JsonIterator zones = json_iterate(json_get(state->monitor, S("zones")));
    JsonValue    zone;
    for (size_t number = 1; json_next(&zones, nullptr, &zone); number++) {
        long long count = json_int(json_get(zone, S("count")));
        put(out, number == 1 ? S("") : S("  ")); // One space for each neighbor
        size_t start = out->length;
        put(out, json_bool(json_get(zone, S("selected"))) ? S("●") : count > 0 ? S("○") : S("·"));
        if (count > 1) {
            char digits[24];
            snprintf(digits, sizeof(digits), "%lld", count);
            put(out, s(digits));
        }
        if (out->offset + 1 >= start && out->offset <= out->length) {
            out->zone = number;
        }
    }
    put(out, S(" ")); // Makes the last mark as easy to hit as the others
}

static const struct {
    char *name;
    void (*put)(Output *out, const State *state);
} FIELDS[] = { { "{layout}", put_layout }, { "{zones}", put_zones }, { "{title}", put_title }, { "{mode}", put_mode } };

// Splits the next part off `format`: a field, or the text before one. Returns the index of the field,
// -1 for text, or -2 for a field that does not exist.
static int next_part(String *format, String *part) {
    const char *brace = memchr(format->data, '{', format->length);
    int         kind  = -1;
    *part             = str_view(format->data, brace != nullptr ? (size_t)(brace - format->data) : format->length);
    if (brace == format->data) {
        const char *end = memchr(brace, '}', format->length);
        *part           = str_view(brace, end != nullptr ? (size_t)(end - brace) + 1 : format->length);
        kind            = -2;
        for (size_t i = 0; i < sizeof(FIELDS) / sizeof(FIELDS[0]); i++) {
            kind = StrEq(s(FIELDS[i].name), *part) ? (int)i : kind;
        }
    }
    *format = str_view(format->data + part->length, format->length - part->length);
    return kind;
}

static JsonValue selected_zone(JsonValue monitor) {
    JsonIterator zones = json_iterate(json_get(monitor, S("zones")));
    JsonValue    zone;
    while (json_next(&zones, nullptr, &zone)) {
        if (json_bool(json_get(zone, S("selected")))) {
            return zone;
        }
    }
    return (JsonValue){};
}

static bool find_monitor(State *state, String name) {
    JsonIterator monitors = json_iterate(json_get(state->root, S("monitors")));
    JsonValue    monitor;
    bool         selected_elsewhere = false;
    while (json_next(&monitors, nullptr, &monitor)) {
        char      device[MONITOR_NAME_CAP];
        size_t    length = json_text(json_get(monitor, S("device")), device, sizeof(device));
        JsonValue zone   = selected_zone(monitor);
        if (StrEq(str_view(device, length), name)) {
            state->monitor = monitor;
            state->zone    = zone;
        } else if (zone.type != JSON_NONE) {
            selected_elsewhere = true;
        }
    }
    state->in_use =
        state->zone.type != JSON_NONE || (!selected_elsewhere && json_bool(json_get(state->monitor, S("primary"))));
    return state->monitor.type == JSON_OBJECT;
}

static void describe(String reply, String monitor, String format, Output *out) {
    State state = {};
    if (!json_parse(reply, &state.root) || !find_monitor(&state, monitor)) {
        return;
    }
    while (format.length > 0) {
        String part;
        int    field = next_part(&format, &part);
        if (field >= 0) {
            FIELDS[field].put(out, &state);
        } else {
            put(out, part);
        }
    }
}

size_t wmstack_describe(String reply, String monitor, String format, char *text, size_t cap) {
    Output out = { .data = text, .cap = cap, .offset = SIZE_MAX - 1 };
    describe(reply, monitor, format, &out);
    return out.length;
}

size_t wmstack_zone_at(String reply, String monitor, String format, size_t offset) {
    char   text[WIDGET_TEXT_CAP];
    Output out = { .data = text, .cap = sizeof(text), .offset = offset };
    describe(reply, monitor, format, &out);
    return out.zone;
}

static String format_of(const Widget *widget) {
    return widget->config->format.length > 0 ? widget->config->format : S("{layout}  {zones}");
}

static bool wmstack_init(Widget *widget, const WidgetHost *host, char *error, size_t cap) {
    String format = format_of(widget);
    while (format.length > 0) {
        String part;
        if (next_part(&format, &part) == -2) {
            snprintf(error, cap, "wmstack: '" STR_FMT "' is not a known field", STR_ARG(part));
            return false;
        }
    }
    wchar_t name[64];
    pipe_session_name(PROGRAM, name, 64);
    widget->state.feed = feed_open(&(FeedOptions){
        .pipe_name = name,
        .request   = S("{\"cmd\":\"subscribe\"}\n"),
        .window    = host->window,
        .message   = host->message,
        .wparam    = (WPARAM)widget,
    });
    if (widget->state.feed == nullptr) {
        snprintf(error, cap, "wmstack: the connection could not be set up");
        return false;
    }
    return true;
}

static void wmstack_destroy(Widget *widget) {
    feed_close(widget->state.feed);
    widget->state.feed = nullptr;
}

static size_t wmstack_update(Widget *widget, const WidgetContext *context, char *text, size_t cap) {
    String reply  = feed_lock(widget->state.feed);
    size_t length = wmstack_describe(reply, context->monitor, format_of(widget), text, cap);
    feed_unlock(widget->state.feed);
    return length;
}

String wmstack_select_request(Arena *arena, String monitor, size_t zone) {
    char argument[MONITOR_NAME_CAP + 24];
    snprintf(argument, sizeof(argument), STR_FMT "%s%zu", STR_ARG(monitor), monitor.length > 0 ? ":" : "", zone);
    return F(arena, "{\"cmd\":\"select_zone\",\"arg\":%s}\n", json_quote(arena, s(argument)).data);
}

static bool is_focused(String monitor) {
    char buffer[MONITOR_NAME_CAP];
    return StrEq(monitor_name(MonitorFromWindow(GetForegroundWindow(), MONITOR_DEFAULTTONEAREST), buffer), monitor);
}

static void wmstack_click(Widget *widget, const WidgetContext *context, size_t offset) {
    String reply = feed_lock(widget->state.feed);
    size_t zone  = wmstack_zone_at(reply, context->monitor, format_of(widget), offset);
    feed_unlock(widget->state.feed);
    if (zone == 0) {
        return;
    }
    wchar_t name[64];
    Arena  *arena = arena_create(512);
    pipe_session_name(PROGRAM, name, 64);
    pipe_post(name, wmstack_select_request(arena, is_focused(context->monitor) ? S("") : context->monitor, zone));
    ArenaFree(arena);
}
// The feed wakes the widget, so the interval hardly matters
const WidgetType WIDGET_WMSTACK = { .name        = "wmstack",
                                    .interval_ms = 24 * 60 * 60 * 1000,
                                    .per_monitor = true,
                                    .init        = wmstack_init,
                                    .destroy     = wmstack_destroy,
                                    .update      = wmstack_update,
                                    .click       = wmstack_click };
