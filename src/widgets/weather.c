#include "widgets/widget.h"

#include <stdio.h>
#include <string.h>

constexpr uint32_t INTERVAL_MS = 15 * 60 * 1000; // The websites have nothing new more often
constexpr uint32_t SHORTEST_MS = 5 * 60 * 1000;  // They are free: do not strain them

static void put_degrees(Output *out, const WeatherReport *report, int degrees) {
    output_format(out, "%d°%s", degrees, report->imperial ? "F" : "C");
}

static void put_temperature(Output *out, void *report) {
    put_degrees(out, report, ((WeatherReport *)report)->temperature);
}

static void put_feels(Output *out, void *report) {
    put_degrees(out, report, ((WeatherReport *)report)->feels);
}

static void put_high(Output *out, void *report) {
    put_degrees(out, report, ((WeatherReport *)report)->days[0].high);
}

static void put_low(Output *out, void *report) {
    put_degrees(out, report, ((WeatherReport *)report)->days[0].low);
}

static void put_widest_degrees(Output *out, void *report) {
    put_degrees(out, report, ((WeatherReport *)report)->imperial ? 100 : -10);
}

static void put_humidity(Output *out, void *report) {
    output_format(out, "%d%%", ((WeatherReport *)report)->humidity);
}

static void put_rain(Output *out, void *report) {
    output_format(out, "%d%%", ((WeatherReport *)report)->days[0].rain);
}

static void put_widest_share(Output *out, [[maybe_unused]] void *report) {
    output_text(out, S("100%"));
}

static void put_wind(Output *out, void *report) {
    const WeatherReport *weather = report;
    output_format(out, "%d %s", weather->wind, weather->imperial ? "mph" : "km/h");
}

static void put_widest_wind(Output *out, void *report) {
    output_text(out, ((WeatherReport *)report)->imperial ? S("99 mph") : S("99 km/h")); // More is rare
}

static void put_condition(Output *out, void *report) {
    output_text(out, s(weather_condition(((WeatherReport *)report)->code)));
}

static void put_place(Output *out, void *report) {
    output_text(out, s(((WeatherReport *)report)->place));
}

static const Field ITEMS[] = {
    { "{temperature}", put_temperature, put_widest_degrees },
    { "{feels}", put_feels, put_widest_degrees },
    { "{high}", put_high, put_widest_degrees },
    { "{low}", put_low, put_widest_degrees },
    { "{humidity}", put_humidity, put_widest_share },
    { "{rain}", put_rain, put_widest_share },
    { "{wind}", put_wind, put_widest_wind },
    { "{condition}", put_condition, nullptr },
    { "{place}", put_place, nullptr },
};

#define WEATHER_STATUS(kind, name, icon) [kind] = { name, "weather." name, false },
static const WidgetStatus STATUSES[] = { WEATHER_KINDS(WEATHER_STATUS) };
#undef WEATHER_STATUS

static bool weather_init(Widget *widget, const WidgetHost *host, char *error, size_t cap) {
    const WidgetConfig *config = widget->config;
    WeatherQuery        query  = { .has_position = config->has_position,
                                   .latitude     = (double)config->latitude,
                                   .longitude    = (double)config->longitude,
                                   .imperial     = config->imperial };
    if (config->provider.length > 0 && !weather_find_provider(config->provider, &query.provider)) {
        snprintf(error, cap, "weather: there is no provider '" STR_FMT "', only 'open-meteo' and 'wttr.in'",
                 STR_ARG(str_clip(config->provider, 40)));
        return false;
    }
    if (config->location.length == 0 && !config->has_position && !weather_finds_place(query.provider)) {
        snprintf(error, cap, "weather: the widget needs a 'location', or a 'latitude' and a 'longitude'");
        return false;
    }
    if (config->location.length >= sizeof(query.location)) {
        snprintf(error, cap, "weather: the 'location' is too long");
        return false;
    }
    if (widget->interval_ms < SHORTEST_MS) {
        snprintf(error, cap, "weather: 'interval' must be at least %u", SHORTEST_MS / 1000);
        return false;
    }
    if (config->location.length > 0) {
        memcpy(query.location, config->location.data, config->location.length);
    }
    widget->state.weather.source = weather_open(&query, host->window, host->message, (WPARAM)widget);
    if (widget->state.weather.source == nullptr) {
        snprintf(error, cap, "weather: not enough memory");
        return false;
    }
    return true;
}

static void weather_destroy(Widget *widget) {
    weather_close(widget->state.weather.source);
    widget->state.weather.source = nullptr;
}

static uint64_t wall_ms(void) {
    FILETIME t;
    GetSystemTimeAsFileTime(&t);
    return (((uint64_t)t.dwHighDateTime << 32) | t.dwLowDateTime) / 10000;
}

static size_t weather_update(Widget *widget, const WidgetContext *, char *text, size_t cap) {
    Output         out     = { .data = text, .cap = cap };
    WeatherReport *report  = &widget->state.weather.report;
    uint32_t       wait_ms = 0;
    WeatherState   state   = weather_poll(widget->state.weather.source, widget->interval_ms, report, &wait_ms);
    uint64_t       again   = wall_ms() + wait_ms;
    widget->due_ms         = again < widget->due_ms ? again : widget->due_ms; // Sooner after a failure

    widget->state.weather.known = state == WEATHER_READY;
    widget->status = state == WEATHER_READY ? (size_t)weather_kind(report->code, report->daylight) : WEATHER_UNKNOWN;
    if (state == WEATHER_READY) {
        format_write(&out, widget->format, widget->type->fields, report);
        widget_reserve(widget, report);
    } else if (state != WEATHER_WAITING) {
        output_text(&out, state == WEATHER_NO_PLACE ? S("unknown place") : S("no weather"));
    }
    return out.length;
}

const WeatherReport *widget_weather(const Widget *widget) {
    return widget->type == &WIDGET_WEATHER && widget->state.weather.known ? &widget->state.weather.report : nullptr;
}

const WidgetType WIDGET_WEATHER = { .name        = "weather",
                                    .label       = "Weather",
                                    .interval_ms = INTERVAL_MS,
                                    .needs_more  = true,
                                    .format      = "{temperature}",
                                    .extended    = "{temperature}  {condition}",
                                    .panel       = "weather",
                                    .statuses    = FIELDS(STATUSES),
                                    .fields      = FIELDS(ITEMS),
                                    .init        = weather_init,
                                    .destroy     = weather_destroy,
                                    .update      = weather_update };
