#include "script/services.h"

#include "base/json.h"
#include "platform/foreground.h"
#include "platform/media.h"
#include "platform/meter.h"
#include "platform/weather.h"

#include "lauxlib.h"

#include <stdio.h>
#include <stdlib.h>

static const char *const NAMES[] = { [SERVICE_AUDIO] = "audio",        [SERVICE_MEDIA] = "media",
                                     [SERVICE_NETWORK] = "network",    [SERVICE_NOTIFICATIONS] = "notifications",
                                     [SERVICE_FOREGROUND] = "windows", [SERVICE_POWER] = "power",
                                     [SERVICE_WEATHER] = "weather",    [SERVICE_TRAY] = nullptr };

const char *service_name(ServiceKind kind) {
    return NAMES[kind];
}

// Set fields of the table on top of the stack

static void set_text(lua_State *L, const char *key, const char *text) {
    lua_pushstring(L, text);
    lua_setfield(L, -2, key);
}

static void set_integer(lua_State *L, const char *key, lua_Integer number) {
    lua_pushinteger(L, number);
    lua_setfield(L, -2, key);
}

static void set_bool(lua_State *L, const char *key, bool value) {
    lua_pushboolean(L, value);
    lua_setfield(L, -2, key);
}

static int get_audio(lua_State *L) {
    AudioState state;
    if (!audio_get(service_audio(), &state)) {
        return 0;
    }
    lua_newtable(L);
    lua_pushnumber(L, state.level);
    lua_setfield(L, -2, "level");
    set_bool(L, "muted", state.muted);
    return 1;
}

// brim.audio.set({ level = 0.5, muted = false }): what is missing stays
static int set_audio(lua_State *L) {
    AudioState state;
    luaL_checktype(L, 1, LUA_TTABLE);
    bool has_level = lua_getfield(L, 1, "level") != LUA_TNIL, has_muted = lua_getfield(L, 1, "muted") != LUA_TNIL;
    if ((has_level && lua_type(L, -2) != LUA_TNUMBER) || (has_muted && !lua_isboolean(L, -1))) {
        return luaL_error(L, "brim.audio.set: 'level' must be a number and 'muted' true or false");
    }
    if (audio_get(service_audio(), &state)) {
        lua_Number level = has_level ? lua_tonumber(L, -2) : (lua_Number)state.level;
        state.level      = level >= 1 ? 1 : level > 0 ? (float)level : 0; // Also for what is not a number
        state.muted      = has_muted ? lua_toboolean(L, -1) : state.muted;
        audio_set(service_audio(), state);
    }
    return 0;
}

static int get_media(lua_State *L) {
    MediaState state;
    if (!media_get(&state)) {
        return 0;
    }
    lua_newtable(L);
    set_text(L, "title", state.title);
    set_text(L, "artist", state.artist);
    set_bool(L, "playing", state.playing);
    return 1;
}

// The name of a picture, for `image`
static int get_cover(lua_State *L) {
    MediaState state;
    media_want_cover();
    if (!media_get(&state) || state.cover == 0) {
        return 0;
    }
    lua_pushfstring(L, MEDIA_COVER "/%d", (int)state.cover);
    return 1;
}

static int send_media(lua_State *L) {
    static const char *const  COMMANDS[] = { "toggle", "next", "previous", nullptr };
    static const MediaCommand KINDS[]    = { MEDIA_TOGGLE, MEDIA_NEXT, MEDIA_PREVIOUS };
    media_send(KINDS[luaL_checkoption(L, 1, nullptr, COMMANDS)]);
    return 0;
}

static int get_network(lua_State *L) {
    static const char *const KINDS[] = { [NETWORK_OTHER]    = "other",
                                         [NETWORK_WIFI]     = "wifi",
                                         [NETWORK_ETHERNET] = "ethernet" };
    NetworkState             state;
    if (!network_get(&state)) {
        return 0;
    }
    lua_newtable(L);
    set_text(L, "name", state.name);
    set_text(L, "kind", KINDS[state.kind]);
    set_bool(L, "limited", state.limited);
    set_integer(L, "received", (lua_Integer)state.received);
    set_integer(L, "sent", (lua_Integer)state.sent);
    return 1;
}

static int get_notifications(lua_State *L) {
    lua_pushinteger(L, service_notifications());
    return 1;
}

static int get_window(lua_State *L) {
    char text[1024];
    HWND window = foreground_window();
    if (window == nullptr) {
        return 0;
    }
    lua_newtable(L);
    lua_pushlstring(L, text, foreground_title(window, text, sizeof(text)));
    lua_setfield(L, -2, "title");
    lua_pushlstring(L, text, foreground_app(window, text, sizeof(text)));
    lua_setfield(L, -2, "app");
    return 1;
}

static int get_power(lua_State *L) {
    SYSTEM_POWER_STATUS status;
    lua_newtable(L);
    if (GetSystemPowerStatus(&status)) {
        set_bool(L, "plugged", status.ACLineStatus == 1);
        if (battery_present(&status)) {
            set_integer(L, "percent", status.BatteryLifePercent);
            set_bool(L, "charging", battery_charges(&status));
            if (status.BatteryLifeTime != (DWORD)-1) {
                set_integer(L, "seconds", status.BatteryLifeTime);
            }
        }
    }
    return 1;
}

static void push_day(lua_State *L, const WeatherDay *day) {
    char date[40];
    snprintf(date, sizeof(date), "%04d-%02d-%02d", day->year, day->month, day->day);
    lua_newtable(L);
    set_text(L, "date", date);
    set_text(L, "condition", weather_condition(day->code));
    set_text(L, "icon", weather_icon(weather_kind(day->code, true)));
    set_integer(L, "high", day->high);
    set_integer(L, "low", day->low);
    set_integer(L, "rain", day->rain);
}

static int get_weather(lua_State *L) {
    WeatherReport report;
    if (!weather_last(&report)) {
        return 0;
    }
    lua_newtable(L);
    set_text(L, "place", report.place);
    set_text(L, "condition", weather_condition(report.code));
    set_text(L, "icon", weather_icon(weather_kind(report.code, report.daylight)));
    set_text(L, "units", report.imperial ? "imperial" : "metric");
    set_integer(L, "temperature", report.temperature);
    set_integer(L, "feels", report.feels);
    set_integer(L, "humidity", report.humidity);
    set_integer(L, "wind", report.wind);
    lua_newtable(L);
    for (size_t i = 0; i < report.day_count; i++) {
        push_day(L, &report.days[i]);
        lua_rawseti(L, -2, (lua_Integer)i + 1);
    }
    lua_setfield(L, -2, "days");
    return 1;
}

// json_parse has limited how deep it is
static void push_json(lua_State *L, JsonValue value) {
    luaL_checkstack(L, 4, nullptr);
    if (value.type == JSON_ARRAY || value.type == JSON_OBJECT) {
        JsonIterator iterator = json_iterate(value);
        String       key;
        JsonValue    item;
        lua_newtable(L);
        for (lua_Integer i = 1; json_next(&iterator, &key, &item); i++) {
            if (value.type == JSON_OBJECT) {
                lua_pushlstring(L, key.data, key.length);
            } else {
                lua_pushinteger(L, i);
            }
            push_json(L, item);
            lua_rawset(L, -3);
        }
    } else if (value.type == JSON_STRING) {
        luaL_Buffer buffer;
        size_t      cap = value.raw.length + 1; // Decoding never makes it longer
        char       *out = luaL_buffinitsize(L, &buffer, cap);
        luaL_pushresultsize(&buffer, json_text(value, out, cap));
    } else if (value.type == JSON_NUMBER) {
        // As Lua reads it: whole numbers stay whole
        char text[64];
        snprintf(text, sizeof(text), STR_FMT, STR_ARG(value.raw));
        if (lua_stringtonumber(L, text) == 0) {
            lua_pushnumber(L, json_number(value));
        }
    } else if (value.type == JSON_BOOL) {
        lua_pushboolean(L, json_bool(value));
    } else {
        lua_pushnil(L);
    }
}

// brim.json(text) returns the value, or nil and a message
static int read_json(lua_State *L) {
    size_t      length;
    const char *text = luaL_checklstring(L, 1, &length);
    JsonValue   value;
    if (!json_parse(str_view(text, length), &value)) {
        lua_pushnil(L);
        lua_pushliteral(L, "the text is not valid JSON");
        return 2;
    }
    push_json(L, value);
    return 1;
}

typedef struct {
    void (*need)(lua_State *L, void *context, ServiceKind kind);
    void         *context;
    ServiceKind   kind;
    lua_CFunction function;
} Entry;

static int use_service(lua_State *L) {
    const Entry *entry = lua_touserdata(L, lua_upvalueindex(1));
    entry->need(L, entry->context, entry->kind);
    return entry->function(L);
}

void services_add(lua_State *L, void (*need)(lua_State *L, void *context, ServiceKind kind), void *context) {
    static const struct {
        ServiceKind   kind;
        const char   *name;
        lua_CFunction function;
    } FUNCTIONS[] = {
        { SERVICE_AUDIO, "get", get_audio },
        { SERVICE_AUDIO, "set", set_audio },
        { SERVICE_MEDIA, "get", get_media },
        { SERVICE_MEDIA, "send", send_media },
        { SERVICE_MEDIA, "cover", get_cover },
        { SERVICE_NETWORK, "get", get_network },
        { SERVICE_NOTIFICATIONS, "get", get_notifications },
        { SERVICE_POWER, "get", get_power },
        { SERVICE_FOREGROUND, "get", get_window },
        { SERVICE_WEATHER, "get", get_weather },
    };
    for (size_t i = 0; i < sizeof(FUNCTIONS) / sizeof(FUNCTIONS[0]); i++) {
        if (lua_getfield(L, -1, NAMES[FUNCTIONS[i].kind]) != LUA_TTABLE) {
            lua_pop(L, 1);
            lua_newtable(L);
            lua_pushvalue(L, -1);
            lua_setfield(L, -3, NAMES[FUNCTIONS[i].kind]);
        }
        Entry *entry = lua_newuserdatauv(L, sizeof(Entry), 0);
        *entry       = (Entry){ need, context, FUNCTIONS[i].kind, FUNCTIONS[i].function };
        lua_pushcclosure(L, use_service, 1);
        lua_setfield(L, -2, FUNCTIONS[i].name);
        lua_pop(L, 1);
    }
    lua_pushcfunction(L, read_json);
    lua_setfield(L, -2, "json");
}
