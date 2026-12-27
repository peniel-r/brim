#include "widgets/battery.h"

#include "widgets/widget.h"

static void put_percent(Output *out, void *status) {
    output_format(out, "%u", ((SYSTEM_POWER_STATUS *)status)->BatteryLifePercent);
}

static void put_state(Output *out, void *status) {
    output_text(out, s(battery_state(status)));
}

static void put_time(Output *out, void *status) {
    DWORD seconds = ((SYSTEM_POWER_STATUS *)status)->BatteryLifeTime;
    if (seconds != (DWORD)-1) { // Not known yet, or not on battery
        output_format(out, "%lu:%02lu", seconds / 3600, seconds / 60 % 60);
    }
}

static void put_widest_state(Output *out, [[maybe_unused]] void *status) {
    output_text(out, S("on battery"));
}

static void put_widest_time(Output *out, [[maybe_unused]] void *status) {
    output_text(out, S("10:00"));
}

static const Field     ITEMS[]    = { { "{percent}", put_percent, put_widest_percent },
                                      { "{state}", put_state, put_widest_state },
                                      { "{time}", put_time, put_widest_time } };
static const FieldList ALL_FIELDS = FIELDS(ITEMS);

static const WidgetStatus STATUSES[] = {
    [BATTERY_EMPTY]    = { "empty", "battery.empty", true },
    [BATTERY_LOW]      = { "low", "battery.low", true },
    [BATTERY_HALF]     = { "half", "battery.half", false },
    [BATTERY_HIGH]     = { "high", "battery.high", false },
    [BATTERY_FULL]     = { "full", "battery.full", false },
    [BATTERY_CHARGING] = { "charging", "battery.charging", false },
};

BatteryStatus battery_status(const SYSTEM_POWER_STATUS *status) {
    BYTE percent = status->BatteryLifePercent;
    return battery_charges(status) ? BATTERY_CHARGING
           : percent <= 10         ? BATTERY_EMPTY
           : percent <= 20         ? BATTERY_LOW // Where Windows warns too
           : percent <= 60         ? BATTERY_HALF
           : percent <= 90         ? BATTERY_HIGH
                                   : BATTERY_FULL;
}

size_t battery_describe(const SYSTEM_POWER_STATUS *status, String format, char *text, size_t cap) {
    Output out = { .data = text, .cap = cap };
    if (!battery_present(status)) {
        return 0;
    }
    format_write(&out, format, ALL_FIELDS, (void *)status);
    return out.length;
}

static size_t battery_update(Widget *widget, [[maybe_unused]] const WidgetContext *context, char *text, size_t cap) {
    SYSTEM_POWER_STATUS status;
    if (!GetSystemPowerStatus(&status)) {
        return 0;
    }
    widget_reserve(widget, &status);
    widget->status = battery_status(&status);
    return battery_describe(&status, widget->format, text, cap);
}

// Plugging in and every percent wake the widgets; the interval keeps {time} current
const WidgetType WIDGET_BATTERY = { .name        = "battery",
                                    .label       = "Battery",
                                    .interval_ms = 60000,
                                    .format      = "BAT {percent}%",
                                    .extended    = "{percent}%",
                                    .panel       = "battery",
                                    .statuses    = FIELDS(STATUSES),
                                    .fields      = FIELDS(ITEMS),
                                    .update      = battery_update };
