#include "platform/weather_source.h"

#include "panels/panel.h"
#include "test.h"
#include "widgets/widget.h"

#include <string.h>

// Real answers, shortened. Nothing here uses the network.
static const char PLACE[] = "{\"results\":[{\"id\":2950159,\"name\":\"Berlin\",\"latitude\":52.52437,\"longitude\":"
                            "13.41053,\"country\":\"Germany\"}],\"generationtime_ms\":0.15}";
static const char ANSWER[] =
    "{\"latitude\":52.512604,\"longitude\":13.419517,\"current_units\":{\"temperature_2m\":\"°C\"},\"current\":{"
    "\"time\":\"2026-12-24T20:45\",\"interval\":900,\"temperature_2m\":-7.7,\"apparent_temperature\":4.4,"
    "\"relative_humidity_2m\":83,\"is_day\":0,\"weather_code\":2,\"wind_speed_10m\":14.5},\"daily\":{\"time\":["
    "\"2026-12-24\",\"2026-12-25\",\"2026-12-26\"],\"weather_code\":[80,71,95],\"temperature_2m_max\":[9.4,8.5,-0.3],"
    "\"temperature_2m_min\":[5.5,5.6,-8.5],\"precipitation_probability_max\":[100,43,null]}}";

static void test_urls(void) {
    char         url[512], small[40];
    WeatherQuery query = { .location = "S\u00e3o \"&x=1", .latitude = -23.5475, .longitude = -46.6361 };
    CHECK(open_meteo_place_url(&query, url, sizeof(url)) &&
          strstr(url, "name=S%C3%A3o%20%22%26x%3D1&count") != nullptr);
    CHECK(open_meteo_url(&query, url, sizeof(url)) && strstr(url, "latitude=-23.55&longitude=-46.64&") != nullptr);
    CHECK(strpbrk(url, "\" \\") == nullptr && strstr(url, "fahrenheit") == nullptr);
    query.imperial = true;
    CHECK(open_meteo_url(&query, url, sizeof(url)) && strstr(url, "fahrenheit") != nullptr);
    memset(query.location, '\xE2', sizeof(query.location) - 1); // The longest one
    CHECK(open_meteo_place_url(&query, url, sizeof(url)));
    CHECK(!open_meteo_place_url(&query, small, sizeof(small)) && !open_meteo_url(&query, small, sizeof(small)));
}

static void test_answers(void) {
    WeatherQuery  query  = {};
    WeatherReport report = {};
    CHECK(open_meteo_read_place(s((char *)PLACE), &query) == WEATHER_READY && query.has_position &&
          query.latitude > 52.52 && query.longitude < 13.42);
    query = (WeatherQuery){};
    CHECK(open_meteo_read_place(S("{\"generationtime_ms\":0.06}"), &query) == WEATHER_NO_PLACE && !query.has_position);
    CHECK(open_meteo_read_place(S("{\"results\":[{\"latitude\":520,\"longitude\":1}]}"), &query) == WEATHER_FAILED);

    CHECK(open_meteo_read(s((char *)ANSWER), &report) == WEATHER_READY && report.temperature == -8 &&
          report.feels == 4 && report.humidity == 83);
    CHECK(report.wind == 15 && report.code == 2 && !report.daylight && report.day_count == 3);
    CHECK(report.days[0].high == 9 && report.days[0].rain == 100 && report.days[1].code == 71);
    CHECK(report.days[2].day == 26 && report.days[2].high == 0 && report.days[2].low == -9 && report.days[2].rain == 0);
    CHECK(open_meteo_read(S("{\"reason\":\"Latitude must be in range\",\"error\":true}"), &report) == WEATHER_FAILED);
    CHECK(open_meteo_read(S(""), &report) == WEATHER_FAILED && open_meteo_read(S("<html>"), &report) == WEATHER_FAILED);
    CHECK(open_meteo_read(S("{\"current\":{\"temperature_2m\":1e300,\"weather_code\":0}}"), &report) == WEATHER_READY);
    CHECK(report.temperature == 0 && report.day_count == 0);

    uint32_t random = 7;
    for (int round = 0; round < 20000; round++) { // Damaged ones must not crash
        char copy[sizeof(ANSWER)];
        memcpy(copy, ANSWER, sizeof(ANSWER));
        random                                     = random * 1664525 + 1013904223;
        copy[(random >> 8) % (sizeof(ANSWER) - 1)] = (char)(random >> 24);
        open_meteo_read(str_view(copy, sizeof(ANSWER) - 1), &report);
        open_meteo_read_place(str_view(copy, (random >> 4) % sizeof(ANSWER)), &query);
        CHECK(report.day_count <= WEATHER_DAYS);
    }
}

static void test_wttr(void) {
    static const char WTTR[] =
        "{\"current_condition\":[{\"FeelsLikeC\":\"-4\",\"FeelsLikeF\":\"25\",\"humidity\":\"88\",\"temp_C\":\"-1\","
        "\"temp_F\":\"30\",\"weatherCode\":\"116\",\"weatherIconUrl\":[{\"value\":\"https://x/"
        "wsymbol_0004_night.png\"}],"
        "\"windspeedKmph\":\"18\",\"windspeedMiles\":\"11\"}],\"nearest_area\":[{\"areaName\":[{\"value\":\"Berlin\"}]"
        "}],\"weather\":[{\"date\":\"2026-12-24\",\"maxtempC\":\"8\",\"maxtempF\":\"47\",\"mintempC\":\"-5\","
        "\"mintempF\":\"23\",\"hourly\":[{\"time\":\"0\",\"weatherCode\":\"113\",\"chanceofrain\":\"70\","
        "\"chanceofsnow\":"
        "\"0\"},{\"time\":\"1200\",\"weatherCode\":\"338\",\"chanceofrain\":\"5\",\"chanceofsnow\":\"90\"},{\"time\":"
        "\"1500\",\"weatherCode\":\"113\",\"chanceofrain\":\"0\",\"chanceofsnow\":\"0\"}]},{\"date\":\"2026-12-25\"}]}";
    char          url[WEATHER_URL_CAP];
    WeatherReport report = {};
    WeatherQuery  query  = { .provider = WEATHER_WTTR };
    CHECK(wttr_url(&query, url, sizeof(url)) && strcmp(url, "https://wttr.in/?format=j1") == 0);
    memcpy(query.location, "New York", sizeof("New York"));
    CHECK(wttr_url(&query, url, sizeof(url)) && strcmp(url, "https://wttr.in/New%20York?format=j1") == 0);
    query = (WeatherQuery){ .has_position = true, .latitude = 40.7128, .longitude = -74.006 };
    CHECK(wttr_url(&query, url, sizeof(url)) && strcmp(url, "https://wttr.in/40.71,-74.01?format=j1") == 0);

    CHECK(wttr_read(s((char *)WTTR), false, &report) == WEATHER_READY && report.temperature == -1 &&
          report.feels == -4);
    CHECK(report.wind == 18 && report.humidity == 88 && report.code == 2 && !report.daylight);
    CHECK(strcmp(report.place, "Berlin") == 0 && report.day_count == 2);
    CHECK(report.days[0].high == 8 && report.days[0].low == -5 && report.days[0].rain == 90);
    CHECK(weather_kind(report.days[0].code, true) == WEATHER_SNOW); // At noon
    CHECK(weather_kind(report.days[1].code, true) == WEATHER_UNKNOWN);
    CHECK(wttr_read(s((char *)WTTR), true, &report) == WEATHER_READY && report.temperature == 30 && report.wind == 11);
    CHECK(wttr_read(S("location not found: location not found\n"), false, &report) == WEATHER_NO_PLACE);
    CHECK(wttr_read(S("<html>"), false, &report) == WEATHER_FAILED &&
          wttr_read(S(""), false, &report) == WEATHER_FAILED);
    CHECK(wttr_read(S("{}"), false, &report) == WEATHER_FAILED);

    uint32_t random = 11;
    for (int round = 0; round < 20000; round++) { // Damaged ones must not crash
        char copy[sizeof(WTTR)];
        memcpy(copy, WTTR, sizeof(WTTR));
        random                                   = random * 1664525 + 1013904223;
        copy[(random >> 8) % (sizeof(WTTR) - 1)] = (char)(random >> 24);
        wttr_read(str_view(copy, sizeof(WTTR) - 1), round % 2 == 0, &report);
        CHECK(report.day_count <= WEATHER_DAYS && strlen(report.place) < sizeof(report.place));
    }
}

static void test_kinds(void) {
    CHECK(weather_kind(0, true) == WEATHER_CLEAR_DAY && weather_kind(1, false) == WEATHER_CLEAR_NIGHT);
    CHECK(weather_kind(2, false) == WEATHER_PARTLY_NIGHT && weather_kind(3, false) == WEATHER_CLOUDY);
    CHECK(weather_kind(48, true) == WEATHER_FOG && weather_kind(82, true) == WEATHER_RAIN);
    CHECK(weather_kind(86, true) == WEATHER_SNOW && weather_kind(99, true) == WEATHER_THUNDER);
    CHECK(weather_kind(42, false) == WEATHER_UNKNOWN && weather_kind(-1, true) == WEATHER_UNKNOWN);
    CHECK(strcmp(weather_condition(71), "Snow") == 0 && strcmp(weather_condition(1000), "Unknown") == 0);
}

static bool refuses(const WidgetConfig *config, const char *reason) {
    char   error[128] = {};
    Widget widget;
    bool   refused = !widget_init(&widget, config, &(WidgetHost){}, error, sizeof(error));
    widget_destroy(&widget);
    return refused && strstr(error, reason) != nullptr;
}

static void test_widget(void) {
    char         error[128] = {}, long_name[200];
    Widget       widget;
    WidgetConfig config = { .type = S("weather"), .clickable = true };
    CHECK(refuses(&config, "needs a 'location'"));
    memset(long_name, 'x', sizeof(long_name));
    config.location = str_view(long_name, sizeof(long_name));
    CHECK(refuses(&config, "too long"));
    config.location    = S("Berlin");
    config.interval_ms = 60000;
    CHECK(refuses(&config, "at least 300"));
    config.interval_ms = 0;
    config.provider    = S("wttr");
    CHECK(refuses(&config, "no provider 'wttr'"));
    config.provider = S("wttr.in");
    config.location = S("");                                                     // It finds the place itself
    CHECK(widget_init(&widget, &config, &(WidgetHost){}, error, sizeof(error))); // Asks only when it is updated
    CHECK(StrEq(widget_panel(&widget), S("weather")) && widget_weather(&widget) == nullptr);
    widget_destroy(&widget);
}

static void test_panel(void) {
    static PanelView view;
    Panel            panel;
    PanelSource      source;
    WeatherReport    report = { .place = "Berlin", .imperial = true };
    CHECK(panel_find(&(PanelList){}, S("weather"), &source));
    CHECK(panel_open(&panel, &source, &(PanelHost){})); // Without a widget
    panel_build(&panel, &view);
    CHECK(view.count == 4 && panel_item(&view, 1) != nullptr);
    panel_close(&panel);

    CHECK(open_meteo_read(s((char *)ANSWER), &report) == WEATHER_READY &&
          panel_open(&panel, &source, &(PanelHost){ .weather = &report }));
    panel_build(&panel, &view);
    bool today = false;
    for (size_t i = 0; i < view.count; i++) {
        const PanelItem *item = &view.items[i];
        CHECK(item->x >= 0 && item->x + item->width <= view.width && item->y + item->height <= view.height);
        today = today || strcmp(item->label, "Today, Showers, 6° to 9°, rain 100%") == 0;
    }
    CHECK(today && panel_click(&panel, 99, 0)); // Never on the button: it opens a browser
    panel_close(&panel);
}

void test_weather(void) {
    test_urls();
    test_answers();
    test_wttr();
    test_kinds();
    test_widget();
    test_panel();
}
