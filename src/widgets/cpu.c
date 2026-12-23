#include "widgets/widget.h"

#include <stdio.h>
#include <windows.h>

static uint64_t ticks(FILETIME t) {
    return ((uint64_t)t.dwHighDateTime << 32) | t.dwLowDateTime;
}

static size_t cpu_update(Widget *widget, [[maybe_unused]] const WidgetContext *context, char *text, size_t cap) {
    FILETIME idle, kernel, user;
    if (!GetSystemTimes(&idle, &kernel, &user)) {
        return 0;
    }
    uint64_t now_idle = ticks(idle), now_total = ticks(kernel) + ticks(user); // Kernel time includes idle time
    uint64_t d_idle = now_idle - widget->state.cpu.idle, d_total = now_total - widget->state.cpu.total;
    widget->state.cpu.idle  = now_idle;
    widget->state.cpu.total = now_total;

    unsigned percent = d_total > 0 && d_idle <= d_total ? (unsigned)((d_total - d_idle) * 100 / d_total) : 0;
    int      n       = snprintf(text, cap, "CPU %u%%", percent);
    return n > 0 ? (size_t)n : 0;
}

const WidgetType WIDGET_CPU = { .name = "cpu", .interval_ms = 2000, .update = cpu_update };
