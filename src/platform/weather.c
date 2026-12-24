#include "platform/service.h"
#include "platform/weather_source.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

constexpr uint32_t FIRST_RETRY_MS = 60 * 1000; // Doubles with every failure
constexpr uint64_t KEEP_MS        = 3 * 60 * 60 * 1000;

static const WeatherSource *const SOURCES[] = { [WEATHER_OPEN_METEO] = &WEATHER_SOURCE_OPEN_METEO,
                                                [WEATHER_WTTR]       = &WEATHER_SOURCE_WTTR };

struct Weather {
    SRWLOCK       lock; // For everything below except `users`
    LONG          users;
    HWND          window; // nullptr once it is closed
    UINT          message;
    WPARAM        wparam;
    WeatherQuery  asked; // As it was opened with
    WeatherQuery  query; // With the position, once that is known
    WeatherReport report;
    bool          busy, has_report, no_place;
    unsigned      failures; // Since the last answer
    uint64_t      asked_ms, answered_ms;
};

// The last answer, so that a reload does not have to ask again. Only for the main thread.
static struct {
    bool          used;
    WeatherQuery  query;
    WeatherReport report;
    uint64_t      answered_ms;
} g_last;

#define WEATHER_ICON(kind, name, icon) [kind] = icon,
static char *const ICONS[] = { WEATHER_KINDS(WEATHER_ICON) };
#undef WEATHER_ICON

static const struct {
    int         first, last; // Codes
    WeatherKind kind;        // By day
    char       *condition;
} CODES[] = {
    { 0, 0, WEATHER_CLEAR_DAY, "Clear" },
    { 1, 1, WEATHER_CLEAR_DAY, "Mostly clear" },
    { 2, 2, WEATHER_PARTLY_DAY, "Partly cloudy" },
    { 3, 3, WEATHER_CLOUDY, "Overcast" },
    { 45, 48, WEATHER_FOG, "Fog" },
    { 51, 55, WEATHER_RAIN, "Drizzle" },
    { 56, 57, WEATHER_RAIN, "Freezing drizzle" },
    { 61, 65, WEATHER_RAIN, "Rain" },
    { 66, 67, WEATHER_RAIN, "Freezing rain" },
    { 68, 69, WEATHER_SNOW, "Sleet" },
    { 71, 77, WEATHER_SNOW, "Snow" },
    { 80, 82, WEATHER_RAIN, "Showers" },
    { 85, 86, WEATHER_SNOW, "Snow showers" },
    { 95, 99, WEATHER_THUNDER, "Thunderstorm" },
};
constexpr size_t CODE_COUNT = sizeof(CODES) / sizeof(CODES[0]);

static size_t find_code(int code) {
    size_t i = 0;
    while (i < CODE_COUNT && (code < CODES[i].first || code > CODES[i].last)) {
        i++;
    }
    return i;
}

WeatherKind weather_kind(int code, bool day) {
    size_t      found = find_code(code);
    WeatherKind kind  = found < CODE_COUNT ? CODES[found].kind : WEATHER_UNKNOWN;
    return day                          ? kind
           : kind == WEATHER_CLEAR_DAY  ? WEATHER_CLEAR_NIGHT
           : kind == WEATHER_PARTLY_DAY ? WEATHER_PARTLY_NIGHT
                                        : kind;
}

char *weather_icon(WeatherKind kind) {
    return ICONS[kind];
}

char *weather_condition(int code) {
    size_t found = find_code(code);
    return found < CODE_COUNT ? CODES[found].condition : "Unknown";
}

bool weather_find_provider(String name, WeatherProvider *provider) {
    for (size_t i = 0; i < sizeof(SOURCES) / sizeof(SOURCES[0]); i++) {
        if (StrEq(s(SOURCES[i]->name), name)) {
            *provider = (WeatherProvider)i;
            return true;
        }
    }
    return false;
}

bool weather_finds_place(WeatherProvider provider) {
    return SOURCES[provider]->finds_place;
}

char *weather_credit(WeatherProvider provider) {
    return SOURCES[provider]->credit;
}

char *weather_site(WeatherProvider provider) {
    return SOURCES[provider]->site;
}

// For the sources

void weather_encode(const char *text, char *out, size_t cap) {
    size_t length = 0;
    out[0]        = '\0';
    for (; *text != '\0' && length + 4 <= cap; text++) {
        bool plain = (*text >= 'a' && *text <= 'z') || (*text >= 'A' && *text <= 'Z') || (*text >= '0' && *text <= '9');
        length += (size_t)snprintf(out + length, cap - length, plain ? "%c" : "%%%02X", (unsigned char)*text);
    }
}

bool weather_fits(int written, size_t cap) {
    return written >= 0 && (size_t)written < cap;
}

int weather_whole(JsonValue value) {
    char   text[32] = {};
    double number   = json_number(value);
    if (value.type == JSON_STRING) {
        json_text(value, text, sizeof(text) - 1);
        number = strtod(text, nullptr);
    }
    return number >= -9999 && number <= 9999 ? (int)lround(number) : 0;
}

JsonValue weather_nth(JsonValue list, size_t index) {
    JsonIterator values = json_iterate(list);
    JsonValue    value  = {};
    for (size_t i = 0; i <= index; i++) {
        if (!json_next(&values, nullptr, &value)) {
            return (JsonValue){};
        }
    }
    return value;
}

bool weather_read_date(JsonValue value, WeatherDay *day) {
    char date[16] = {};
    json_text(value, date, sizeof(date) - 1);
    return sscanf(date, "%4d-%2d-%2d", &day->year, &day->month, &day->day) == 3;
}
// Asking

static void release(Weather *weather) {
    if (InterlockedDecrement(&weather->users) == 0) {
        free(weather);
    }
}

static DWORD WINAPI run(void *context) {
    Weather      *weather = context;
    WeatherReport report  = {};
    AcquireSRWLockShared(&weather->lock);
    WeatherQuery query = weather->query;
    ReleaseSRWLockShared(&weather->lock);
    char        *text  = malloc(WEATHER_ANSWER_CAP);
    WeatherState state = text != nullptr ? SOURCES[query.provider]->ask(&query, text, &report) : WEATHER_FAILED;
    free(text);

    AcquireSRWLockExclusive(&weather->lock);
    weather->busy     = false;
    weather->no_place = state == WEATHER_NO_PLACE;
    weather->failures = state == WEATHER_READY ? 0 : weather->failures + 1;
    weather->query    = query; // With the position, so that is not asked again
    if (state == WEATHER_READY) {
        report.imperial = query.imperial;
        report.provider = query.provider;
        if (query.location[0] != '\0') { // The user knows better what it is called
            memcpy(report.place, query.location, sizeof(report.place));
        }
        weather->report      = report;
        weather->has_report  = true;
        weather->answered_ms = GetTickCount64();
    }
    if (weather->window != nullptr) {
        PostMessageW(weather->window, weather->message, weather->wparam, 0);
    }
    ReleaseSRWLockExclusive(&weather->lock);
    release(weather);
    return 0;
}

static bool same_query(const WeatherQuery *a, const WeatherQuery *b) {
    return a->provider == b->provider && strcmp(a->location, b->location) == 0 && a->has_position == b->has_position &&
           a->latitude == b->latitude && a->longitude == b->longitude && a->imperial == b->imperial;
}

Weather *weather_open(const WeatherQuery *query, HWND window, UINT message, WPARAM wparam) {
    Weather *weather = calloc(1, sizeof(Weather));
    if (weather == nullptr) {
        return nullptr;
    }
    *weather = (Weather){
        .window = window, .message = message, .wparam = wparam, .query = *query, .asked = *query, .users = 1
    };
    if (g_last.used && same_query(&g_last.query, query)) {
        weather->report      = g_last.report;
        weather->has_report  = true;
        weather->answered_ms = weather->asked_ms = g_last.answered_ms;
    }
    return weather;
}

void weather_close(Weather *weather) {
    if (weather != nullptr) {
        AcquireSRWLockExclusive(&weather->lock);
        weather->window = nullptr;
        ReleaseSRWLockExclusive(&weather->lock);
        release(weather); // Does not wait for a request
    }
}

static uint32_t retry_after(unsigned failures, uint32_t interval_ms) {
    uint64_t wait = (uint64_t)FIRST_RETRY_MS << (failures < 10 ? failures - 1 : 9);
    return wait < interval_ms ? (uint32_t)wait : interval_ms;
}

WeatherState weather_poll(Weather *weather, uint32_t interval_ms, WeatherReport *report, uint32_t *wait_ms) {
    AcquireSRWLockExclusive(&weather->lock);
    uint64_t now   = GetTickCount64();
    uint32_t pause = weather->failures > 0 ? retry_after(weather->failures, interval_ms) : interval_ms;
    // Widgets are due at multiples of their interval, and the last answer came a little after one
    bool due = weather->asked_ms == 0 || now - weather->asked_ms >= pause - pause / 4;
    if (due && !weather->busy) {
        InterlockedIncrement(&weather->users);
        HANDLE thread     = CreateThread(nullptr, 0, run, weather, 0, nullptr);
        weather->asked_ms = now;
        weather->busy     = thread != nullptr;
        if (thread != nullptr) {
            CloseHandle(thread);
        } else {
            weather->failures++;
            InterlockedDecrement(&weather->users); // Never the last one
        }
    }
    bool         fresh = weather->has_report && now - weather->answered_ms < KEEP_MS;
    WeatherState state = fresh                   ? WEATHER_READY
                         : weather->no_place     ? WEATHER_NO_PLACE
                         : weather->failures > 0 ? WEATHER_FAILED
                                                 : WEATHER_WAITING;
    *wait_ms           = weather->failures > 0 ? retry_after(weather->failures, interval_ms) : interval_ms;
    bool news          = fresh && weather->answered_ms != g_last.answered_ms;
    if (fresh) {
        *report = weather->report;
        g_last  = (typeof(g_last)){ true, weather->asked, weather->report, weather->answered_ms };
    }
    ReleaseSRWLockExclusive(&weather->lock);
    if (news) {
        service_notify(SERVICE_WEATHER);
    }
    return state;
}

bool weather_last(WeatherReport *report) {
    bool fresh = g_last.used && GetTickCount64() - g_last.answered_ms < KEEP_MS;
    if (fresh) {
        *report = g_last.report;
    }
    return fresh;
}
