#include "widgets/widget.h"

constexpr unsigned HIGH = 90; // Percent

enum { STATUS_NORMAL, STATUS_HIGH };

static void put_percent(Output *out, void *percent) {
    output_format(out, "%u", *(unsigned *)percent);
}

static const Field ITEMS[] = { { "{percent}", put_percent, put_widest_percent } };

static const WidgetStatus STATUSES[] = { [STATUS_NORMAL] = { "normal", "cpu.normal", false },
                                         [STATUS_HIGH]   = { "high", "cpu.high", true } };

static size_t cpu_update(Widget *widget, [[maybe_unused]] const WidgetContext *context, char *text, size_t cap) {
    unsigned percent = 0;
    Output   out     = { .data = text, .cap = cap };
    bool     first   = widget->state.cpu.total == 0;
    if (!cpu_measure(&widget->state.cpu, &percent)) {
        return 0;
    }
    if (!first) { // That one is the average since Windows started
        widget_record(widget, 0, (float)percent);
    }
    widget->status = percent >= HIGH ? STATUS_HIGH : STATUS_NORMAL;
    format_write(&out, widget->format, widget->type->fields, &percent);
    widget_reserve(widget, &percent);
    return out.length;
}

const WidgetType WIDGET_CPU = { .name        = "cpu",
                                .label       = "Processor",
                                .interval_ms = 2000,
                                .format      = "CPU {percent}%",
                                .extended    = "{percent}%",
                                .panel       = "cpu",
                                .statuses    = FIELDS(STATUSES),
                                .fields      = FIELDS(ITEMS),
                                .update      = cpu_update };
