#include "widgets/widget.h"

#include <stdio.h>

static void put_title(Output *out, void *window) {
    char text[WIDGET_TEXT_CAP];
    output_text(out, str_view(text, foreground_title(window, text, sizeof(text))));
}

static void put_app(Output *out, void *window) {
    char text[WIDGET_TEXT_CAP];
    output_text(out, str_view(text, foreground_app(window, text, sizeof(text))));
}

static const Field ITEMS[] = { { "{title}", put_title, nullptr }, { "{app}", put_app, nullptr } };

static bool title_init(Widget *widget, const WidgetHost *host, char *error, size_t cap) {
    widget->state.service = service_open(SERVICE_FOREGROUND, host->window, host->message, (WPARAM)widget);
    if (widget->state.service == nullptr) {
        snprintf(error, cap, "title: windows cannot be watched");
        return false;
    }
    return true;
}

static void title_destroy(Widget *widget) {
    service_close(widget->state.service);
    widget->state.service = nullptr;
}

static size_t title_update(Widget *widget, [[maybe_unused]] const WidgetContext *context, char *text, size_t cap) {
    Output out    = { .data = text, .cap = cap };
    HWND   window = foreground_window();
    if (window != nullptr && GetWindowTextLengthW(window) > 0) {
        format_write(&out, widget->format, widget->type->fields, window);
    }
    return out.length;
}

const WidgetType WIDGET_TITLE = { .name        = "title",
                                  .label       = "Window",
                                  .animated    = true,
                                  .interval_ms = 60000, // Changes wake the widget
                                  .format      = "{title}",
                                  .fields      = FIELDS(ITEMS),
                                  .init        = title_init,
                                  .destroy     = title_destroy,
                                  .update      = title_update };
