#include "widgets/widget.h"

#include <stdio.h>

constexpr uint32_t RATE_INTERVAL_MS = 2000;

enum { STATUS_OFFLINE, STATUS_WIFI, STATUS_WIFI_LIMITED, STATUS_ETHERNET, STATUS_ETHERNET_LIMITED, STATUS_OTHER };

static const WidgetStatus STATUSES[] = { [STATUS_OFFLINE]          = { "offline", "network.offline", true },
                                         [STATUS_WIFI]             = { "wifi", "network.wifi", false },
                                         [STATUS_WIFI_LIMITED]     = { "wifi_limited", "network.wifi_limited", true },
                                         [STATUS_ETHERNET]         = { "ethernet", "network.ethernet", false },
                                         [STATUS_ETHERNET_LIMITED] = { "ethernet_limited", "network.ethernet_limited",
                                                                       true },
                                         [STATUS_OTHER]            = { "other", "network.other", false } };

static void put_name(Output *out, void *widget) {
    output_text(out, s(((Widget *)widget)->state.network.meter.last.name));
}

static void put_rate(Output *out, double bytes) {
    char text[32];
    output_text(out, str_view(text, rate_text(bytes, text, sizeof(text))));
}

static void put_down(Output *out, void *widget) {
    put_rate(out, ((Widget *)widget)->state.network.meter.down);
}

static void put_up(Output *out, void *widget) {
    put_rate(out, ((Widget *)widget)->state.network.meter.up);
}

static void put_widest_rate(Output *out, [[maybe_unused]] void *widget) {
    output_text(out, S("999.9 MB/s"));
}

static const Field ITEMS[] = { { "{name}", put_name, nullptr },
                               { "{down}", put_down, put_widest_rate },
                               { "{up}", put_up, put_widest_rate } };

static bool network_init(Widget *widget, const WidgetHost *host, char *error, size_t cap) {
    bool graph = StrEq(widget_panel(widget), s(widget->type->panel)); // It shows what was measured before it opened
    if (widget->config->interval_ms == 0 &&
        (graph || format_has(widget->format, "{down}") || format_has(widget->format, "{up}"))) {
        widget->interval_ms = RATE_INTERVAL_MS;
    }
    widget->state.network.service = service_open(SERVICE_NETWORK, host->window, host->message, (WPARAM)widget);
    if (widget->state.network.service == nullptr) {
        snprintf(error, cap, "network: changes cannot be watched");
        return false;
    }
    return true;
}

static void network_destroy(Widget *widget) {
    service_close(widget->state.network.service);
    widget->state.network.service = nullptr;
}

static size_t choose_status(const NetworkState *state) {
    return state->kind == NETWORK_WIFI       ? (state->limited ? STATUS_WIFI_LIMITED : STATUS_WIFI)
           : state->kind == NETWORK_ETHERNET ? (state->limited ? STATUS_ETHERNET_LIMITED : STATUS_ETHERNET)
                                             : STATUS_OTHER;
}

static size_t network_update(Widget *widget, [[maybe_unused]] const WidgetContext *context, char *text, size_t cap) {
    Output        out   = { .data = text, .cap = cap };
    NetworkMeter *meter = &widget->state.network.meter;
    bool          first = meter->last_ms == 0; // Without a rate yet
    if (!network_measure(meter, GetTickCount64())) {
        widget->status = STATUS_OFFLINE;
        output_text(&out, S("offline"));
        return out.length;
    }
    if (!first) {
        widget_record(widget, 0, (float)meter->down);
        widget_record(widget, 1, (float)meter->up);
    }
    widget->status = choose_status(&meter->last);
    format_write(&out, widget->format, widget->type->fields, widget);
    widget_reserve(widget, widget);
    return out.length;
}
// Changes wake the widget; without rates the interval is only a safety net
const WidgetType WIDGET_NETWORK = { .name        = "network",
                                    .label       = "Network",
                                    .interval_ms = 60000,
                                    .format      = "{name}",
                                    .extended    = "\u2193 {down}  \u2191 {up}",
                                    .panel       = "network",
                                    .statuses    = FIELDS(STATUSES),
                                    .fields      = FIELDS(ITEMS),
                                    .init        = network_init,
                                    .destroy     = network_destroy,
                                    .update      = network_update };
