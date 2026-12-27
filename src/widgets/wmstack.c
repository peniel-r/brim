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
    JsonValue zone;    // The selected one, or JSON_NONE if that is not on this monitor
    bool      in_use;  // Has the selected zone, or is the primary monitor while no zone is selected
    size_t    offset;  // Looks for a zone here
    size_t    zone_at; // and puts its number here
} State;

static void put_json(Output *out, JsonValue value) {
    out->length += json_text(value, out->data + out->length, out->cap - out->length);
}

static void put_layout(Output *out, void *state) {
    put_json(out, json_get(((State *)state)->monitor, S("layout")));
}

static void put_title(Output *out, void *state) {
    put_json(out, json_get(((State *)state)->zone, S("active")));
}

static void put_mode(Output *out, void *data) {
    const State *state = data;
    if (!state->in_use) {
        return;
    }
    if (json_bool(json_get(state->root, S("floating")))) {
        output_text(out, S("floating"));
    } else if (json_bool(json_get(state->root, S("fullscreen")))) {
        output_text(out, S("fullscreen"));
    }
}

static void put_zones(Output *out, void *data) {
    State       *state = data;
    JsonIterator zones = json_iterate(json_get(state->monitor, S("zones")));
    JsonValue    zone;
    for (size_t number = 1; json_next(&zones, nullptr, &zone); number++) {
        long long count = json_int(json_get(zone, S("count")));
        output_text(out, number == 1 ? S("") : S("  ")); // One space for each neighbor
        size_t start = out->length;
        output_text(out, json_bool(json_get(zone, S("selected"))) ? S("● ") : count > 0 ? S("○ ") : S("·"));
        if (count > 1) {
            output_format(out, "%lld", count);
        }
        if (state->offset != SIZE_MAX && state->offset + 1 >= start && state->offset <= out->length) {
            state->zone_at = number;
        }
    }
    output_text(out, S(" ")); // Makes the last mark as easy to hit as the others
}

static const Field ITEMS[] = { { "{layout}", put_layout, nullptr },
                               { "{zones}", put_zones, nullptr },
                               { "{title}", put_title, nullptr },
                               { "{mode}", put_mode, nullptr } };

static const FieldList ALL_FIELDS = FIELDS(ITEMS);

static const WidgetStatus LAYOUTS[LAYOUT_COUNT] = {
    [LAYOUT_SPLIT]     = { "split", "wmstack.split", false },
    [LAYOUT_COLUMNS]   = { "columns", "wmstack.columns", false },
    [LAYOUT_MAIN]      = { "main", "wmstack.main", false },
    [LAYOUT_GRID]      = { "grid", "wmstack.grid", false },
    [LAYOUT_UNIWINDOW] = { "uniwindow", "wmstack.uniwindow", false },
    [LAYOUT_CUSTOM]    = { "custom", "wmstack.custom", false },
};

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

Layout wmstack_layout(String reply, String monitor) {
    State state = {};
    if (!json_parse(reply, &state.root) || !find_monitor(&state, monitor)) {
        return LAYOUT_CUSTOM;
    }
    JsonValue id     = json_get(state.monitor, S("layout_id"));
    int64_t   number = id.type == JSON_NUMBER ? json_int(id) : LAYOUT_CUSTOM;
    return number >= 0 && number < LAYOUT_CUSTOM ? (Layout)number : LAYOUT_CUSTOM;
}

// Returns the number of the zone at `offset`, or 0
static size_t describe(String reply, String monitor, String format, size_t offset, Output *out) {
    State state = { .offset = offset };
    if (json_parse(reply, &state.root) && find_monitor(&state, monitor)) {
        format_write(out, format, ALL_FIELDS, &state);
    }
    return state.zone_at;
}

size_t wmstack_describe(String reply, String monitor, String format, char *text, size_t cap) {
    Output out = { .data = text, .cap = cap };
    describe(reply, monitor, format, SIZE_MAX, &out);
    return out.length;
}

size_t wmstack_zone_at(String reply, String monitor, String format, size_t offset) {
    char   text[WIDGET_TEXT_CAP];
    Output out = { .data = text, .cap = sizeof(text) };
    return describe(reply, monitor, format, offset, &out);
}

static bool wmstack_init(Widget *widget, const WidgetHost *host, char *error, size_t cap) {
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
    String reply   = feed_lock(widget->state.feed);
    size_t length  = wmstack_describe(reply, context->monitor, widget->format, text, cap);
    widget->status = wmstack_layout(reply, context->monitor);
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

static bool wmstack_mouse(Widget *widget, const WidgetContext *context, const MouseInput *input) {
    if (input->action != MOUSE_LEFT) {
        return false;
    }
    String reply = feed_lock(widget->state.feed);
    size_t zone  = wmstack_zone_at(reply, context->monitor, widget->format, input->offset);
    feed_unlock(widget->state.feed);
    if (zone == 0) {
        return false;
    }
    wchar_t name[64];
    Arena  *arena = arena_create(512);
    pipe_session_name(PROGRAM, name, 64);
    pipe_post(name, wmstack_select_request(arena, is_focused(context->monitor) ? S("") : context->monitor, zone));
    ArenaFree(arena);
    return true;
}

// The feed wakes the widget, so the interval hardly matters
const WidgetType WIDGET_WMSTACK = { .name         = "wmstack",
                                    .label        = "WMStack",
                                    .animated     = true,
                                    .interval_ms  = 24 * 60 * 60 * 1000,
                                    .per_monitor  = true,
                                    .init         = wmstack_init,
                                    .destroy      = wmstack_destroy,
                                    .update       = wmstack_update,
                                    .format       = "{layout}  {zones}",
                                    .extended     = "{zones}",
                                    .display      = DISPLAY_EXTENDED,
                                    .names_status = true,
                                    .statuses     = { LAYOUTS, LAYOUT_COUNT },
                                    .fields       = FIELDS(ITEMS),
                                    .mouse        = wmstack_mouse };
