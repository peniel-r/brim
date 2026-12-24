#include "platform/curl.h"
#include "platform/weather_source.h"

#include <stdio.h>
#include <string.h>

// https://wttr.in. Its numbers are texts, and it has three days.

// Its codes are those of World Weather Online
static const struct {
    int theirs, ours;
} CODES[] = {
    { 113, 0 },  { 116, 2 },  { 119, 3 },  { 122, 3 },  { 143, 45 }, { 176, 80 }, { 179, 85 }, { 182, 68 },
    { 185, 56 }, { 200, 95 }, { 227, 71 }, { 230, 75 }, { 248, 45 }, { 260, 48 }, { 263, 51 }, { 266, 51 },
    { 281, 56 }, { 284, 57 }, { 293, 61 }, { 296, 61 }, { 299, 63 }, { 302, 63 }, { 305, 65 }, { 308, 65 },
    { 311, 66 }, { 314, 67 }, { 317, 68 }, { 320, 69 }, { 323, 71 }, { 326, 71 }, { 329, 73 }, { 332, 73 },
    { 335, 75 }, { 338, 75 }, { 350, 69 }, { 353, 80 }, { 356, 81 }, { 359, 82 }, { 362, 68 }, { 365, 69 },
    { 368, 85 }, { 371, 86 }, { 374, 68 }, { 377, 69 }, { 386, 95 }, { 389, 95 }, { 392, 95 }, { 395, 95 },
};

static int read_code(JsonValue place) {
    int theirs = weather_whole(json_get(place, S("weatherCode")));
    for (size_t i = 0; i < sizeof(CODES) / sizeof(CODES[0]); i++) {
        if (CODES[i].theirs == theirs) {
            return CODES[i].ours;
        }
    }
    return -1;
}

bool wttr_url(const WeatherQuery *query, char *url, size_t cap) {
    char place[3 * WEATHER_LOCATION_CAP];
    if (query->has_position) { // See open_meteo_url for the decimals
        snprintf(place, sizeof(place), "%.2f,%.2f", query->latitude, query->longitude);
    } else {
        weather_encode(query->location, place, sizeof(place));
    }
    return weather_fits(snprintf(url, cap, "https://wttr.in/%s?format=j1", place), cap);
}

// Many of its values are in a list with a single object: [{ "value": "Berlin" }]
static size_t read_wrapped(JsonValue list, char *text, size_t cap) {
    return json_text(json_get(weather_nth(list, 0), S("value")), text, cap);
}

static bool read_day(JsonValue day, bool imperial, WeatherDay *out) {
    JsonIterator hours = json_iterate(json_get(day, S("hourly")));
    JsonValue    hour;
    *out = (WeatherDay){ .code = -1,
                         .high = weather_whole(json_get(day, imperial ? S("maxtempF") : S("maxtempC"))),
                         .low  = weather_whole(json_get(day, imperial ? S("mintempF") : S("mintempC"))) };
    while (json_next(&hours, nullptr, &hour)) {
        int rain  = weather_whole(json_get(hour, S("chanceofrain")));
        int snow  = weather_whole(json_get(hour, S("chanceofsnow")));
        rain      = snow > rain ? snow : rain;
        out->rain = rain > out->rain ? rain : out->rain;
        if (out->code < 0 || weather_whole(json_get(hour, S("time"))) == 1200) { // Noon stands for the day
            out->code = read_code(hour);
        }
    }
    return weather_read_date(json_get(day, S("date")), out);
}

WeatherState wttr_read(String text, bool imperial, WeatherReport *report) {
    static const char UNKNOWN[] = "location not found";
    JsonValue         root;
    if (!json_parse(text, &root)) {
        bool unknown = text.length >= sizeof(UNKNOWN) - 1 && memcmp(text.data, UNKNOWN, sizeof(UNKNOWN) - 1) == 0;
        return unknown ? WEATHER_NO_PLACE : WEATHER_FAILED;
    }
    JsonValue now         = weather_nth(json_get(root, S("current_condition")), 0);
    JsonValue temperature = json_get(now, imperial ? S("temp_F") : S("temp_C"));
    if (temperature.type != JSON_STRING) {
        return WEATHER_FAILED;
    }
    report->temperature = weather_whole(temperature);
    report->feels       = weather_whole(json_get(now, imperial ? S("FeelsLikeF") : S("FeelsLikeC")));
    report->humidity    = weather_whole(json_get(now, S("humidity")));
    report->wind        = weather_whole(json_get(now, imperial ? S("windspeedMiles") : S("windspeedKmph")));
    report->code        = read_code(now);
    // It does not say what time it is there, but the name of its picture does
    char picture[200] = {};
    read_wrapped(json_get(now, S("weatherIconUrl")), picture, sizeof(picture) - 1);
    report->daylight = strstr(picture, "_night") == nullptr;

    JsonValue area        = json_get(weather_nth(json_get(root, S("nearest_area")), 0), S("areaName"));
    size_t    length      = read_wrapped(area, report->place, sizeof(report->place) - 1);
    report->place[length] = '\0';

    JsonValue days    = json_get(root, S("weather"));
    report->day_count = 0;
    while (report->day_count < WEATHER_DAYS &&
           read_day(weather_nth(days, report->day_count), imperial, &report->days[report->day_count])) {
        report->day_count++;
    }
    return WEATHER_READY;
}

static WeatherState ask(WeatherQuery *query, char *text, WeatherReport *report) {
    char   url[WEATHER_URL_CAP];
    size_t length = 0;
    return wttr_url(query, url, sizeof(url)) && curl_get(url, text, WEATHER_ANSWER_CAP, &length)
               ? wttr_read(str_view(text, length), query->imperial, report)
               : WEATHER_FAILED;
}

const WeatherSource WEATHER_SOURCE_WTTR = {
    .name = "wttr.in", .credit = "Weather data by wttr.in", .site = "https://wttr.in/", .finds_place = true, .ask = ask
};
