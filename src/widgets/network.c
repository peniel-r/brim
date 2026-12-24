#include "widgets/widget.h"

#include <stdio.h>

constexpr uint32_t RATE_INTERVAL_MS = 2000;
constexpr uint64_t SHORTEST_MS      = 500; // Between two readings, or the rate would jump

static void put_name(Output *out, void *widget) {
    output_text(out, s(((Widget *)widget)->state.network.last.name));
}

static void put_rate(Output *out, double bytes) {
    static const char *const UNITS[] = { "B/s", "KB/s", "MB/s", "GB/s" };
    size_t                   unit    = 0;
    while (bytes >= 1000 && unit + 1 < sizeof(UNITS) / sizeof(UNITS[0])) {
        bytes /= 1024;
        unit++;
    }
    output_format(out, unit > 1 ? "%.1f %s" : "%.0f %s", bytes, UNITS[unit]);
}

static void put_down(Output *out, void *widget) {
    put_rate(out, ((Widget *)widget)->state.network.down);
}

static void put_up(Output *out, void *widget) {
    put_rate(out, ((Widget *)widget)->state.network.up);
}

static void put_widest_rate(Output *out, [[maybe_unused]] void *widget) {
    output_text(out, S("999.9 MB/s"));
}

static const Field ITEMS[] = { { "{name}", put_name, nullptr },
                               { "{down}", put_down, put_widest_rate },
                               { "{up}", put_up, put_widest_rate } };

static bool network_init(Widget *widget, const WidgetHost *host, char *error, size_t cap) {
    if (widget->config->interval_ms == 0 &&
        (format_has(widget->format, "{down}") || format_has(widget->format, "{up}"))) {
        widget->interval_ms = RATE_INTERVAL_MS;
    }
    widget->state.network.watch = network_watch(host->window, host->message, (WPARAM)widget);
    if (widget->state.network.watch == nullptr) {
        snprintf(error, cap, "network: changes cannot be watched");
        return false;
    }
    return true;
}

static void network_destroy(Widget *widget) {
    network_unwatch(widget->state.network.watch);
    widget->state.network.watch = nullptr;
}

static size_t network_update(Widget *widget, [[maybe_unused]] const WidgetContext *context, char *text, size_t cap) {
    NetworkState now;
    uint64_t     now_ms = GetTickCount64();
    Output       out    = { .data = text, .cap = cap };
    auto         state  = &widget->state.network;
    if (!network_get(&now)) {
        state->last = (NetworkState){};
        output_text(&out, S("offline"));
        return out.length;
    }
    uint64_t elapsed = now_ms - state->last_ms;
    bool same = now.index == state->last.index && now.received >= state->last.received && now.sent >= state->last.sent;
    if (!same || elapsed >= SHORTEST_MS) {
        state->down    = same ? (double)(now.received - state->last.received) * 1000 / (double)elapsed : 0;
        state->up      = same ? (double)(now.sent - state->last.sent) * 1000 / (double)elapsed : 0;
        state->last    = now;
        state->last_ms = now_ms;
    }
    format_write(&out, widget->format, widget->type->fields, widget);
    widget_reserve(widget, widget);
    return out.length;
}

// Changes wake the widget; without rates the interval is only a safety net
const WidgetType WIDGET_NETWORK = { .name        = "network",
                                    .label       = "Network",
                                    .interval_ms = 60000,
                                    .format      = "{name}",
                                    .fields      = FIELDS(ITEMS),
                                    .init        = network_init,
                                    .destroy     = network_destroy,
                                    .update      = network_update };
