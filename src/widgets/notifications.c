#include "platform/launch.h"
#include "widgets/widget.h"

#include <stdio.h>

static void put_count(Output *out, void *count) {
    output_format(out, "%u", *(unsigned *)count);
}

static void put_widest_count(Output *out, [[maybe_unused]] void *count) {
    output_text(out, S("99")); // More are rare
}

static const Field ITEMS[] = { { "{count}", put_count, put_widest_count } };

static const WidgetStatus STATUSES[] = { { "waiting", "\uEA8F", false } }; // It is hidden otherwise

static bool notifications_init(Widget *widget, const WidgetHost *host, char *error, size_t cap) {
    widget->state.notifications = notifications_open(host->window, host->message, (WPARAM)widget);
    if (widget->state.notifications == nullptr) {
        snprintf(error, cap, "notifications: the thread could not be started");
        return false;
    }
    return true;
}

static void notifications_destroy(Widget *widget) {
    notifications_close(widget->state.notifications);
    widget->state.notifications = nullptr;
}

static size_t notifications_update(Widget *widget, const WidgetContext *, char *text, size_t cap) {
    unsigned count = notifications_count(widget->state.notifications);
    Output   out   = { .data = text, .cap = cap };
    if (count > 0) {
        format_write(&out, widget->format, widget->type->fields, &count);
        widget_reserve(widget, &count);
    }
    return out.length;
}

static bool notifications_mouse(Widget *widget, const WidgetContext *, const MouseInput *input) {
    if (input->action != MOUSE_LEFT || widget->config->on_click > 0) {
        return false;
    }
    launch(S("ms-actioncenter:"), S("")); // Windows' notification center
    return true;
}

const WidgetType WIDGET_NOTIFICATIONS = { .name        = "notifications",
                                          .label       = "Notifications",
                                          .interval_ms = 24 * 60 * 60 * 1000, // Changes wake the widget
                                          .animated    = true,
                                          .format      = "{count}",
                                          .statuses    = FIELDS(STATUSES),
                                          .fields      = FIELDS(ITEMS),
                                          .init        = notifications_init,
                                          .destroy     = notifications_destroy,
                                          .update      = notifications_update,
                                          .mouse       = notifications_mouse };
