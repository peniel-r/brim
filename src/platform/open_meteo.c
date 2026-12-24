#include "platform/curl.h"
#include "platform/weather_source.h"

#include <stdio.h>

// https://open-meteo.com: finds a place by its name first, then asks for its position

bool open_meteo_place_url(const WeatherQuery *query, char *url, size_t cap) {
    char name[3 * WEATHER_LOCATION_CAP];
    weather_encode(query->location, name, sizeof(name));
    return weather_fits(
        snprintf(url, cap, "https://geocoding-api.open-meteo.com/v1/search?name=%s&count=1&language=en&format=json",
                 name),
        cap);
}

// Two decimals are about a kilometer: enough for a forecast, and it says less about where the user is
bool open_meteo_url(const WeatherQuery *query, char *url, size_t cap) {
    return weather_fits(snprintf(url, cap,
                                 "https://api.open-meteo.com/v1/forecast?latitude=%.2f&longitude=%.2f"
                                 "&current=temperature_2m,apparent_temperature,relative_humidity_2m,is_day,"
                                 "weather_code,wind_speed_10m&daily=weather_code,temperature_2m_max,"
                                 "temperature_2m_min,precipitation_probability_max&timezone=auto&forecast_days=%d%s",
                                 query->latitude, query->longitude, (int)WEATHER_DAYS,
                                 query->imperial ? "&temperature_unit=fahrenheit&wind_speed_unit=mph" : ""),
                        cap);
}

static bool in_range(JsonValue value, double limit) {
    double number = json_number(value);
    return value.type == JSON_NUMBER && number >= -limit && number <= limit;
}

WeatherState open_meteo_read_place(String json, WeatherQuery *query) {
    JsonValue root, place = {};
    if (!json_parse(json, &root) || root.type != JSON_OBJECT || json_get(root, S("error")).type != JSON_NONE) {
        return WEATHER_FAILED;
    }
    JsonIterator places = json_iterate(json_get(root, S("results")));
    if (!json_next(&places, nullptr, &place)) {
        return WEATHER_NO_PLACE;
    }
    JsonValue latitude = json_get(place, S("latitude")), longitude = json_get(place, S("longitude"));
    if (!in_range(latitude, 90) || !in_range(longitude, 180)) {
        return WEATHER_FAILED;
    }
    query->latitude     = json_number(latitude);
    query->longitude    = json_number(longitude);
    query->has_position = true;
    return WEATHER_READY;
}

static bool read_day(JsonValue daily, size_t index, WeatherDay *day) {
    *day =
        (WeatherDay){ .code = weather_whole(weather_nth(json_get(daily, S("weather_code")), index)),
                      .high = weather_whole(weather_nth(json_get(daily, S("temperature_2m_max")), index)),
                      .low  = weather_whole(weather_nth(json_get(daily, S("temperature_2m_min")), index)),
                      .rain = weather_whole(weather_nth(json_get(daily, S("precipitation_probability_max")), index)) };
    return weather_read_date(weather_nth(json_get(daily, S("time")), index), day);
}

WeatherState open_meteo_read(String json, WeatherReport *report) {
    JsonValue root;
    if (!json_parse(json, &root)) {
        return WEATHER_FAILED;
    }
    JsonValue now = json_get(root, S("current")), temperature = json_get(now, S("temperature_2m"));
    if (temperature.type != JSON_NUMBER || json_get(now, S("weather_code")).type != JSON_NUMBER) {
        return WEATHER_FAILED;
    }
    report->temperature = weather_whole(temperature);
    report->feels       = weather_whole(json_get(now, S("apparent_temperature")));
    report->humidity    = weather_whole(json_get(now, S("relative_humidity_2m")));
    report->wind        = weather_whole(json_get(now, S("wind_speed_10m")));
    report->code        = weather_whole(json_get(now, S("weather_code")));
    report->daylight    = weather_whole(json_get(now, S("is_day"))) != 0;
    report->day_count   = 0;
    while (report->day_count < WEATHER_DAYS &&
           read_day(json_get(root, S("daily")), report->day_count, &report->days[report->day_count])) {
        report->day_count++;
    }
    return WEATHER_READY;
}

static WeatherState ask(WeatherQuery *query, char *text, WeatherReport *report) {
    char   url[WEATHER_URL_CAP];
    size_t length = 0;
    if (!query->has_position) {
        bool answered =
            open_meteo_place_url(query, url, sizeof(url)) && curl_get(url, text, WEATHER_ANSWER_CAP, &length);
        WeatherState found = answered ? open_meteo_read_place(str_view(text, length), query) : WEATHER_FAILED;
        if (found != WEATHER_READY) {
            return found;
        }
    }
    return open_meteo_url(query, url, sizeof(url)) && curl_get(url, text, WEATHER_ANSWER_CAP, &length)
               ? open_meteo_read(str_view(text, length), report)
               : WEATHER_FAILED;
}

const WeatherSource WEATHER_SOURCE_OPEN_METEO = {
    .name = "open-meteo", .credit = "Weather data by Open-Meteo.com", .site = "https://open-meteo.com/", .ask = ask
};
