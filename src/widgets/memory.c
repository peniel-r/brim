#include "widgets/widget.h"

#include <windows.h>

constexpr DWORD HIGH = 90; // Percent

enum { STATUS_NORMAL, STATUS_HIGH };

static void put_percent(Output *out, void *status) {
    output_format(out, "%lu", ((MEMORYSTATUSEX *)status)->dwMemoryLoad);
}

static void put_gigabytes(Output *out, uint64_t bytes) {
    output_format(out, "%.1f", (double)bytes / (1024.0 * 1024 * 1024));
}

static void put_used(Output *out, void *status) {
    const MEMORYSTATUSEX *memory = status;
    put_gigabytes(out, memory->ullTotalPhys - memory->ullAvailPhys);
}

static void put_total(Output *out, void *status) {
    put_gigabytes(out, ((MEMORYSTATUSEX *)status)->ullTotalPhys);
}

static const Field ITEMS[] = { { "{percent}", put_percent, put_widest_percent },
                               { "{used}", put_used, put_total },
                               { "{total}", put_total, put_total } };

static const WidgetStatus STATUSES[] = { [STATUS_NORMAL] = { "normal", "memory.normal", false },
                                         [STATUS_HIGH]   = { "high", "memory.high", true } };

static size_t memory_update(Widget *widget, [[maybe_unused]] const WidgetContext *context, char *text, size_t cap) {
    MEMORYSTATUSEX status = { .dwLength = sizeof(status) };
    Output         out    = { .data = text, .cap = cap };
    if (GlobalMemoryStatusEx(&status)) {
        format_write(&out, widget->format, widget->type->fields, &status);
        widget_reserve(widget, &status);
        widget_record(widget, 0, (float)status.dwMemoryLoad);
        widget->status = status.dwMemoryLoad >= HIGH ? STATUS_HIGH : STATUS_NORMAL;
    }
    return out.length;
}

const WidgetType WIDGET_MEMORY = { .name        = "memory",
                                   .label       = "Memory",
                                   .interval_ms = 5000,
                                   .format      = "RAM {percent}%",
                                   .extended    = "{used} / {total} GB",
                                   .panel       = "memory",
                                   .statuses    = FIELDS(STATUSES),
                                   .fields      = FIELDS(ITEMS),
                                   .update      = memory_update };
