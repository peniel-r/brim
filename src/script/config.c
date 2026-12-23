#include "script/config.h"

#include "lauxlib.h"

#include <stdlib.h>

constexpr uint32_t LOAD_BUDGET_MS       = 500;
constexpr size_t   MAX_WIDGETS_PER_SIDE = 32;

// The example is also the default, so the two cannot drift apart
static const char DEFAULT_CONFIG[] = {
#embed "../../examples/brim.lua"
};

typedef struct {
    Config *config;
    Arena  *arena;
} Target;

// The readers below run inside a protected call, so they report mistakes with luaL_error. Each one
// expects a table on top of the stack and leaves the value alone when the key is missing.

static bool get_field(lua_State *L, const char *key, int type) {
    int found = lua_getfield(L, -1, key);
    if (found == LUA_TNIL) {
        lua_pop(L, 1);
        return false;
    }
    if (found != type) {
        luaL_error(L, "'%s' must be a %s, not a %s", key, lua_typename(L, type), lua_typename(L, found));
    }
    return true;
}

static void read_number(lua_State *L, const char *key, float min, float max, float *out) {
    if (get_field(L, key, LUA_TNUMBER)) {
        lua_Number value = lua_tonumber(L, -1);
        if (!(value >= min && value <= max)) {
            luaL_error(L, "'%s' must be between %f and %f", key, (lua_Number)min, (lua_Number)max);
        }
        *out = (float)value;
        lua_pop(L, 1);
    }
}

static void read_bool(lua_State *L, const char *key, bool *out) {
    if (get_field(L, key, LUA_TBOOLEAN)) {
        *out = lua_toboolean(L, -1);
        lua_pop(L, 1);
    }
}

static void read_string(lua_State *L, Arena *arena, const char *key, String *out) {
    if (get_field(L, key, LUA_TSTRING)) {
        size_t      len  = 0;
        const char *text = lua_tolstring(L, -1, &len);
        *out             = StrNewSize(arena, (char *)text, len);
        lua_pop(L, 1);
    }
}

static void read_color(lua_State *L, const char *key, uint32_t *out) {
    if (get_field(L, key, LUA_TSTRING)) {
        size_t        len   = 0;
        const char   *text  = lua_tolstring(L, -1, &len);
        char         *end   = nullptr;
        unsigned long value = text[0] == '#' && text[1] != '-' && text[1] != '+' ? strtoul(text + 1, &end, 16) : 0;
        if (end != text + len || (len != 7 && len != 9)) {
            luaL_error(L, "'%s' must look like \"#RRGGBB\" or \"#AARRGGBB\"", key);
        }
        *out = (uint32_t)value | (len == 7 ? 0xFF000000u : 0);
        lua_pop(L, 1);
    }
}

static void read_widget(lua_State *L, Arena *arena, WidgetConfig *widget) {
    luaL_checktype(L, -1, LUA_TTABLE);
    widget->update = LUA_NOREF;
    read_string(L, arena, "type", &widget->type);
    read_string(L, arena, "format", &widget->format);
    float seconds = 0;
    read_number(L, "interval", 0.1f, 86400, &seconds);
    widget->interval_ms = (uint32_t)(seconds * 1000);
    if (get_field(L, "update", LUA_TFUNCTION)) {
        widget->update = luaL_ref(L, LUA_REGISTRYINDEX);
    }
    if (widget->type.length == 0) {
        luaL_error(L, "every widget needs a 'type'");
    }
}

static void read_widgets(lua_State *L, Arena *arena, const char *key, WidgetList *list) {
    if (!get_field(L, key, LUA_TTABLE)) {
        return;
    }
    size_t count = lua_rawlen(L, -1);
    if (count > MAX_WIDGETS_PER_SIDE) {
        luaL_error(L, "'%s' has more than %d widgets", key, (int)MAX_WIDGETS_PER_SIDE);
    }
    WidgetConfig *items = arena_new(arena, WidgetConfig, count);
    for (size_t i = 0; i < count; i++) {
        lua_rawgeti(L, -1, (lua_Integer)i + 1);
        read_widget(L, arena, &items[i]);
        lua_pop(L, 1);
    }
    *list = (WidgetList){ items, count };
    lua_pop(L, 1);
}

static int read_config(lua_State *L) {
    Target *target = lua_touserdata(L, 2);
    Config *config = target->config;
    lua_settop(L, 1);
    if (!lua_istable(L, 1)) {
        return luaL_error(L, "the configuration must return a table");
    }
    read_number(L, "height", 16, 200, &config->height);
    read_number(L, "padding", 0, 200, &config->padding);
    read_number(L, "spacing", 0, 200, &config->spacing);
    read_bool(L, "reserve_space", &config->reserve_space);
    read_bool(L, "gpu", &config->gpu);
    read_color(L, "background", &config->background);
    read_color(L, "foreground", &config->foreground);
    if (get_field(L, "font", LUA_TTABLE)) {
        read_string(L, target->arena, "family", &config->font_family);
        read_number(L, "size", 6, 100, &config->font_size);
        lua_pop(L, 1);
    }
    read_widgets(L, target->arena, "left", &config->widgets[SIDE_LEFT]);
    read_widgets(L, target->arena, "center", &config->widgets[SIDE_CENTER]);
    read_widgets(L, target->arena, "right", &config->widgets[SIDE_RIGHT]);
    return 0;
}

static bool apply(Target *target, Script *script, String source, const char *name, char *error, size_t cap) {
    lua_State *L = script->L;
    lua_pushcfunction(L, read_config);
    if (!script_load(script, source, name, error, cap) || !script_call(script, 0, 1, LOAD_BUDGET_MS, error, cap)) {
        lua_pop(L, 1);
        return false;
    }
    lua_pushlightuserdata(L, target);
    return script_call(script, 2, 0, LOAD_BUDGET_MS, error, cap);
}

bool config_load(Config *config, Script *script, Arena *arena, String source, char *error, size_t cap) {
    *config       = (Config){};
    Target target = { config, arena };
    return apply(&target, script, str_view(DEFAULT_CONFIG, sizeof(DEFAULT_CONFIG)), "=defaults", error, cap) &&
           (source.length == 0 || apply(&target, script, source, "=brim.lua", error, cap));
}
