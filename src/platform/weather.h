#ifndef BRIM_WEATHER_H
#define BRIM_WEATHER_H

#include "base/text.h"

#include <stdint.h>
#include <windows.h>

// The weather at one place, from a website. That only gets the place, and only when asked.

// Kinds of weather with their names for users and their icons, which are in both of Windows' icon
// fonts. Those have no snowflake.
#define WEATHER_KINDS(X)                                                                                               \
    X(WEATHER_CLEAR_DAY, "clear_day", "\uE706")                                                                        \
    X(WEATHER_CLEAR_NIGHT, "clear_night", "\uE708")                                                                    \
    X(WEATHER_PARTLY_DAY, "partly_day", "\uE793")                                                                      \
    X(WEATHER_PARTLY_NIGHT, "partly_night", "\uEC46")                                                                  \
    X(WEATHER_CLOUDY, "cloudy", "\uE753")                                                                              \
    X(WEATHER_FOG, "fog", "\uE81E")                                                                                    \
    X(WEATHER_RAIN, "rain", "\uEB42")                                                                                  \
    X(WEATHER_SNOW, "snow", "\uE9CA")                                                                                  \
    X(WEATHER_THUNDER, "thunder", "\uE945")                                                                            \
    X(WEATHER_UNKNOWN, "unknown", "\uE9CE")

#define WEATHER_NAME(kind, name, icon) kind,
typedef enum { WEATHER_KINDS(WEATHER_NAME) } WeatherKind;
#undef WEATHER_NAME

// `code` is one of the WMO's, as Open-Meteo uses them
WeatherKind weather_kind(int code, bool day);
char       *weather_icon(WeatherKind kind);
char       *weather_condition(int code); // In words

constexpr size_t WEATHER_DAYS         = 5;
constexpr size_t WEATHER_LOCATION_CAP = 100;

typedef enum { WEATHER_OPEN_METEO, WEATHER_WTTR } WeatherProvider;

bool  weather_find_provider(String name, WeatherProvider *provider);
bool  weather_finds_place(WeatherProvider provider); // From the IP address, without a location
char *weather_credit(WeatherProvider provider);      // Their terms ask to show it
char *weather_site(WeatherProvider provider);

typedef struct {
    WeatherProvider provider;
    char            location[WEATHER_LOCATION_CAP]; // The name of a place to look up; not needed with a position
    bool            has_position;
    double          latitude, longitude;
    bool            imperial; // Degrees Fahrenheit and miles
} WeatherQuery;

typedef struct {
    int year, month, day;
    int code, high, low;
    int rain; // Its probability in percent
} WeatherDay;

typedef struct {
    char            place[WEATHER_LOCATION_CAP]; // Empty if it is not known
    WeatherProvider provider;
    bool            imperial, daylight;
    int             code, temperature, feels, humidity, wind;
    size_t          day_count;
    WeatherDay      days[WEATHER_DAYS]; // From today on
} WeatherReport;

typedef struct Weather Weather;

// Sends `message` with `wparam` to `window` after an answer or a failure. nullptr on failure.
Weather *weather_open(const WeatherQuery *query, HWND window, UINT message, WPARAM wparam);
void     weather_close(Weather *weather); // Accepts nullptr. No message is sent afterwards

typedef enum { WEATHER_WAITING, WEATHER_READY, WEATHER_FAILED, WEATHER_NO_PLACE } WeatherState;

// Asks again, in a thread, if the last answer is as old as `interval_ms`; sooner after a failure. Sets
// `wait_ms` to when to call it again. A report stays for some hours if there is no newer one.
WeatherState weather_poll(Weather *weather, uint32_t interval_ms, WeatherReport *report, uint32_t *wait_ms);

// The last answer to any of them, unless it is too old. Only for the main thread. Those who use SERVICE_WEATHER
// are told of a new one.
bool weather_last(WeatherReport *report);

#endif
