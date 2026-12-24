#include "widgets/widget.h"

#include <stdio.h>
#include <stdlib.h>
#include <time.h>

static void ignore_invalid_parameter(const wchar_t *, const wchar_t *, const wchar_t *, unsigned, uintptr_t) {}

static size_t format_time(Widget *widget, char *text, size_t cap) {
    time_t    now   = time(nullptr);
    struct tm local = {};
    if (localtime_s(&local, &now) != 0) {
        return 0;
    }
    // The C runtime ends the process on an unknown % code unless a handler says otherwise
    _invalid_parameter_handler previous = _set_invalid_parameter_handler(ignore_invalid_parameter);
    size_t                     len      = strftime(text, cap, widget->format.data, &local);
    _set_invalid_parameter_handler(previous);
    return len;
}

static bool shows_seconds(String format) {
    for (size_t i = 0; i + 1 < format.length; i++) {
        if (format.data[i] == '%') {
            char code = format.data[++i];
            if (code == 'S' || code == 'T' || code == 'X' || code == 'c' || code == 'r' || code == 's') {
                return true;
            }
        }
    }
    return false;
}

static bool clock_init(Widget *widget, [[maybe_unused]] const WidgetHost *host, char *error, size_t cap) {
    char text[WIDGET_TEXT_CAP];
    if (format_time(widget, text, sizeof(text)) == 0) {
        snprintf(error, cap, "clock: '" STR_FMT "' is not a valid time format", STR_ARG(widget->format));
        return false;
    }
    if (widget->config->interval_ms == 0 && shows_seconds(widget->format)) {
        widget->interval_ms = 1000;
    }
    return true;
}

static size_t clock_update(Widget *widget, [[maybe_unused]] const WidgetContext *context, char *text, size_t cap) {
    return format_time(widget, text, cap);
}

const WidgetType WIDGET_CLOCK = { .name        = "clock",
                                  .label       = "Clock",
                                  .interval_ms = 60000,
                                  .format      = "%H:%M",
                                  .panel       = "calendar",
                                  .init        = clock_init,
                                  .update      = clock_update };
