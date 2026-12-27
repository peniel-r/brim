#include "panels/rows.h"
#include "platform/launch.h"

#include <stdio.h>

constexpr int   ACTION_SOURCE = 1;
constexpr float ICON_X        = 72; // In the row of a day
constexpr float RAIN_X        = 200;

static bool open_weather(Panel *panel, const PanelHost *host) {
    panel->state.weather.known = host->weather != nullptr;
    if (host->weather != nullptr) {
        panel->state.weather.report = *host->weather;
    }
    return true;
}

static void name_day(const WeatherDay *day, char *text, size_t cap) {
    wchar_t    wide[32];
    SYSTEMTIME date   = { .wYear = (WORD)day->year, .wMonth = (WORD)day->month, .wDay = (WORD)day->day };
    int        length = GetDateFormatEx(LOCALE_NAME_USER_DEFAULT, 0, &date, L"ddd", wide, 32, nullptr);
    String     name   = str_from_wide(wide, length > 1 ? (size_t)length - 1 : 0, text, cap - 1);
    text[name.length] = '\0';
}

#define WEATHER_ICON(kind, name, icon) [kind] = "weather." name,
static char *const ICONS[] = { WEATHER_KINDS(WEATHER_ICON) };
#undef WEATHER_ICON

// Puts a text over a row
static void add_cell(PanelView *view, const PanelItem *row, float x, float width, PanelRole role, bool icon,
                     char *text) {
    panel_add(view,
              (PanelItem){ .x      = row->x + x,
                           .y      = row->y,
                           .width  = width,
                           .height = row->height,
                           .role   = role,
                           .icon   = icon,
                           .indent = 6 },
              s(text));
}

static void add_day(PanelView *view, const WeatherDay *day, bool today) {
    char name[32] = "Today", text[32], spoken[sizeof(((PanelItem *)nullptr)->label)];
    if (!today) {
        name_day(day, name, sizeof(name));
    }
    PanelItem row = rows_item(view, ROWS_HEIGHT);
    row.role      = PANEL_DIM;
    snprintf(spoken, sizeof(spoken), "%s, %s, %d° to %d°, rain %d%%", name, weather_condition(day->code), day->low,
             day->high, day->rain);
    panel_label(&row, s(spoken));
    panel_add(view, row, s(name));
    add_cell(view, &row, ICON_X, 30, PANEL_TEXT, true, ICONS[weather_kind(day->code, true)]);
    snprintf(text, sizeof(text), "%d° / %d°", day->high, day->low);
    add_cell(view, &row, ROWS_VALUE_X, RAIN_X - ROWS_VALUE_X, PANEL_TEXT, false, text);
    snprintf(text, sizeof(text), "%d%%", day->rain);
    add_cell(view, &row, RAIN_X, row.width - RAIN_X, PANEL_DIM, false, text);
}

static void build(Panel *panel, PanelView *view) {
    const WeatherReport *report = &panel->state.weather.report;
    rows_begin(view);
    if (!panel->state.weather.known) {
        rows_add(view, "Weather", "not known");
    } else {
        char unit = report->imperial ? 'F' : 'C';
        rows_add(view, "Weather", "%s", weather_condition(report->code));
        if (report->place[0] != '\0') {
            rows_add(view, "Place", "%s", report->place);
        }
        rows_add(view, "Temperature", "%d°%c, feels %d°", report->temperature, unit, report->feels);
        rows_add(view, "Humidity", "%d%%", report->humidity);
        rows_add(view, "Wind", "%d %s", report->wind, report->imperial ? "mph" : "km/h");
        view->height += PANEL_PADDING;
        for (size_t i = 0; i < report->day_count; i++) {
            add_day(view, &report->days[i], i == 0);
        }
    }
    rows_button(view, S("globe"), s(weather_credit(report->provider)), ACTION_SOURCE);
}

static bool click(Panel *panel, int action, float) {
    return action != ACTION_SOURCE || !launch(s(weather_site(panel->state.weather.report.provider)), S(""));
}

const PanelType PANEL_WEATHER = { .name = "weather", .open = open_weather, .build = build, .click = click };
