#ifndef BRIM_WEATHER_SOURCE_H
#define BRIM_WEATHER_SOURCE_H

#include "base/json.h"
#include "platform/weather.h"

// A website that knows the weather. To add one: write its WeatherSource in a file of its own, add it to
// WeatherProvider and list it in weather.c.

constexpr size_t WEATHER_ANSWER_CAP = 128 * 1024; // Those of wttr.in have about 40 KB
constexpr size_t WEATHER_URL_CAP    = 512;

typedef struct {
    char *name; // For the setting `provider`
    char *credit;
    char *site;
    bool  finds_place; // Without a location it uses the one of the IP address
    // Asks the website and waits for the answer. `text` has room for WEATHER_ANSWER_CAP bytes. May note
    // the position in `query`.
    WeatherState (*ask)(WeatherQuery *query, char *text, WeatherReport *report);
} WeatherSource;

extern const WeatherSource WEATHER_SOURCE_OPEN_METEO;
extern const WeatherSource WEATHER_SOURCE_WTTR;

// For sources. The first one makes a text safe for a URL, shortened to fit.
void      weather_encode(const char *text, char *out, size_t cap);
bool      weather_fits(int written, size_t cap); // For the result of snprintf
int       weather_whole(JsonValue value);        // Of a number, or a text with one. 0 if it makes no sense
JsonValue weather_nth(JsonValue list, size_t index);
bool      weather_read_date(JsonValue value, WeatherDay *day); // Such as "2026-12-24"

// The steps of the requests, for tests. Those for a URL return false if it does not fit.
bool         open_meteo_place_url(const WeatherQuery *query, char *url, size_t cap);
bool         open_meteo_url(const WeatherQuery *query, char *url, size_t cap);
WeatherState open_meteo_read_place(String json, WeatherQuery *query); // Sets the position
WeatherState open_meteo_read(String json, WeatherReport *report);
bool         wttr_url(const WeatherQuery *query, char *url, size_t cap);
WeatherState wttr_read(String text, bool imperial, WeatherReport *report);

#endif
