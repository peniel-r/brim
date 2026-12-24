#include "script/config.h"

#include "lauxlib.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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

// One table of the configuration while it is read. It remembers the names that were asked for, so
// anything else in the table must be a mistake.
typedef struct {
    lua_State  *L;
    Target     *target;
    const char *path; // Where the table is, such as "font." or "left[1]."
    const char *known[24];
    size_t      count;
} Section;

// The readers below run inside a protected call, so they report mistakes with luaL_error. Each one
// expects the table on top of the stack and leaves the value alone when the key is missing.

static bool get_field(Section *in, const char *key, int type) {
    lua_State *L = in->L;
    if (in->count < sizeof(in->known) / sizeof(in->known[0])) {
        in->known[in->count++] = key;
    }
    int found = lua_getfield(L, -1, key);
    if (found == LUA_TNIL) {
        lua_pop(L, 1);
        return false;
    }
    if (found != type) {
        luaL_error(L, "'%s%s' must be a %s, not a %s", in->path, key, lua_typename(L, type), lua_typename(L, found));
    }
    return true;
}

static void warn(Config *config, const char *path, const char *key) {
    size_t used = strlen(config->warning);
    snprintf(config->warning + used, sizeof(config->warning) - used, "%s'%s%s'", used == 0 ? "unknown setting " : ", ",
             path, key);
}

static void end_section(const Section *in) {
    lua_State *L = in->L;
    lua_pushnil(L);
    while (lua_next(L, -2) != 0) {
        lua_pop(L, 1); // Only the key matters
        const char *key   = lua_type(L, -1) == LUA_TSTRING ? lua_tostring(L, -1) : "[...]";
        bool        known = false;
        for (size_t i = 0; i < in->count && !known; i++) {
            known = strcmp(in->known[i], key) == 0;
        }
        if (!known) {
            warn(in->target->config, in->path, key);
        }
    }
}

static void read_number(Section *in, const char *key, lua_Number min, lua_Number max, float *out) {
    if (get_field(in, key, LUA_TNUMBER)) {
        lua_Number value = lua_tonumber(in->L, -1);
        if (!(value >= min && value <= max)) {
            luaL_error(in->L, "'%s%s' must be between %f and %f", in->path, key, min, max);
        }
        *out = (float)value;
        lua_pop(in->L, 1);
    }
}

static void read_bool(Section *in, const char *key, bool *out) {
    if (get_field(in, key, LUA_TBOOLEAN)) {
        *out = lua_toboolean(in->L, -1);
        lua_pop(in->L, 1);
    }
}

static void read_string(Section *in, const char *key, String *out) {
    if (get_field(in, key, LUA_TSTRING)) {
        size_t      len  = 0;
        const char *text = lua_tolstring(in->L, -1, &len);
        *out             = StrNewSize(in->target->arena, (char *)text, len);
        lua_pop(in->L, 1);
    }
}

static void read_function(Section *in, const char *key, int *out) {
    *out = get_field(in, key, LUA_TFUNCTION) ? luaL_ref(in->L, LUA_REGISTRYINDEX) : LUA_NOREF;
}

static void read_color(Section *in, const char *key, uint32_t *out) {
    if (get_field(in, key, LUA_TSTRING)) {
        size_t        len   = 0;
        const char   *text  = lua_tolstring(in->L, -1, &len);
        char         *end   = nullptr;
        unsigned long value = text[0] == '#' && text[1] != '-' && text[1] != '+' ? strtoul(text + 1, &end, 16) : 0;
        if (end != text + len || (len != 7 && len != 9)) {
            luaL_error(in->L, "'%s%s' must look like \"#RRGGBB\" or \"#AARRGGBB\"", in->path, key);
        }
        *out = (uint32_t)value | (len == 7 ? 0xFF000000u : 0);
        lua_pop(in->L, 1);
    }
}

static void read_monitor(Section *in, int *out) {
    lua_State *L = in->L;
    lua_getfield(L, -1, "monitor");
    int  type   = lua_type(L, -1);
    bool number = type == LUA_TNUMBER;
    lua_pop(L, 1);
    if (number) {
        float value = 0;
        read_number(in, "monitor", 1, 99, &value);
        *out = (int)value;
        return;
    }
    String name = {};
    read_string(in, "monitor", &name);
    if (StrEq(name, S("primary"))) {
        *out = MONITOR_PRIMARY;
    } else if (StrEq(name, S("secondary"))) {
        *out = MONITOR_SECONDARY;
    } else if (type != LUA_TNIL) {
        luaL_error(L, "'%smonitor' must be \"primary\", \"secondary\" or a number", in->path);
    }
}

static void read_widget(lua_State *L, Target *target, const char *path, WidgetConfig *widget) {
    luaL_checktype(L, -1, LUA_TTABLE);
    Section in      = { .L = L, .target = target, .path = path };
    float   seconds = 0;
    read_string(&in, "type", &widget->type);
    if (widget->type.length == 0) {
        luaL_error(L, "every widget needs a 'type'");
    }
    read_string(&in, "name", &widget->name);
    for (size_t i = 0; i < widget->name.length; i++) {
        if ((unsigned char)widget->name.data[i] <= ' ') {
            luaL_error(L, "'%sname' must not contain spaces", path);
        }
    }
    read_string(&in, "format", &widget->format);
    read_number(&in, "interval", 0.1, 86400, &seconds);
    widget->interval_ms = (uint32_t)(seconds * 1000);
    read_function(&in, "update", &widget->update);
    read_function(&in, "on_click", &widget->on_click);
    read_function(&in, "on_scroll", &widget->on_scroll);
    read_monitor(&in, &widget->monitor);
    read_string(&in, "panel", &widget->panel);
    read_string(&in, "icon", &widget->icon);
    read_color(&in, "foreground", &widget->foreground);
    read_color(&in, "background", &widget->background);
    widget->padding   = widget->background != 0 ? 8 : 0;
    widget->radius    = 5;
    widget->max_width = 400;
    read_number(&in, "padding", 0, 200, &widget->padding);
    read_number(&in, "max_width", 20, 10000, &widget->max_width);
    read_number(&in, "radius", 0, 100, &widget->radius);
    end_section(&in);
}

static void read_widgets(Section *in, const char *key, WidgetList *list) {
    lua_State *L = in->L;
    if (!get_field(in, key, LUA_TTABLE)) {
        return;
    }
    size_t count = lua_rawlen(L, -1);
    if (count > MAX_WIDGETS_PER_SIDE) {
        luaL_error(L, "'%s' has more than %d widgets", key, (int)MAX_WIDGETS_PER_SIDE);
    }
    WidgetConfig *items = arena_new(in->target->arena, WidgetConfig, count);
    for (size_t i = 0; i < count; i++) {
        char path[32];
        snprintf(path, sizeof(path), "%s[%zu].", key, i + 1);
        lua_rawgeti(L, -1, (lua_Integer)i + 1);
        read_widget(L, in->target, path, &items[i]);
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
    Section in = { .L = L, .target = target, .path = "" };
    read_number(&in, "height", 16, 200, &config->height);
    read_number(&in, "padding", 0, 200, &config->padding);
    read_number(&in, "spacing", 0, 200, &config->spacing);
    String position = {};
    read_string(&in, "position", &position);
    if (position.length > 0) {
        config->bottom = StrEq(position, S("bottom"));
        if (!config->bottom && !StrEq(position, S("top"))) {
            luaL_error(L, "'position' must be \"top\" or \"bottom\"");
        }
    }
    read_bool(&in, "auto_hide", &config->auto_hide);
    read_bool(&in, "reserve_space", &config->reserve_space);
    read_bool(&in, "gpu", &config->gpu);
    read_color(&in, "background", &config->background);
    read_color(&in, "foreground", &config->foreground);
    read_color(&in, "hover", &config->hover);
    if (get_field(&in, "font", LUA_TTABLE)) {
        Section font = { .L = L, .target = target, .path = "font." };
        read_string(&font, "family", &config->font_family);
        read_number(&font, "size", 6, 100, &config->font_size);
        read_string(&font, "icons", &config->icon_font);
        end_section(&font);
        lua_pop(L, 1);
    }
    read_widgets(&in, "left", &config->widgets[SIDE_LEFT]);
    read_widgets(&in, "center", &config->widgets[SIDE_CENTER]);
    read_widgets(&in, "right", &config->widgets[SIDE_RIGHT]);
    end_section(&in);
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
