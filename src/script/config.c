#include "script/config.h"

#include "lauxlib.h"

#include <stdio.h>
#include <string.h>

constexpr uint32_t LOAD_BUDGET_MS       = 500;
constexpr size_t   MAX_WIDGETS_PER_SIDE = 32;
constexpr size_t   MAX_PANELS           = 32;
constexpr size_t   MAX_COLORS           = 64;
constexpr float    MAX_MARGIN           = 100; // Above and below the bar, and for all sides at once
constexpr float    MAX_SIDE_MARGIN      = 500; // Enough for a short bar in the middle of a wide screen
constexpr float    MAX_PADDING          = 100;
constexpr float    MAX_WIDGET_PADDING   = 50;

// The example is also the default, so the two cannot drift apart
static const char DEFAULT_CONFIG[] = {
#embed "../../examples/brim.lua"
};

typedef struct {
    Config *config;
    Arena  *arena;
} Target;

static Table table_at(lua_State *L, Target *target, const char *path) {
    return (Table){ .L           = L,
                    .path        = path,
                    .arena       = target->arena,
                    .palette     = &target->config->colors,
                    .warning     = target->config->warning,
                    .warning_cap = sizeof(target->config->warning) };
}
// A number for all sides, or a table with some of them
static void read_margin(Table *in, Target *target, Margin *margin) {
    int type = table_type(in, "margin");
    if (type == LUA_TNUMBER) {
        float all = 0;
        table_number(in, "margin", 0, MAX_MARGIN, &all);
        *margin = (Margin){ all, all, all, all };
        return;
    }
    if (type != LUA_TNIL && type != LUA_TTABLE) {
        luaL_error(in->L, "'margin' must be a number, or a table with left, top, right and bottom");
    }
    if (table_get(in, "margin", LUA_TTABLE)) {
        Table sides = table_at(in->L, target, "margin.");
        *margin     = (Margin){};
        table_number(&sides, "left", 0, MAX_SIDE_MARGIN, &margin->left);
        table_number(&sides, "top", 0, MAX_MARGIN, &margin->top);
        table_number(&sides, "right", 0, MAX_SIDE_MARGIN, &margin->right);
        table_number(&sides, "bottom", 0, MAX_MARGIN, &margin->bottom);
        table_end(&sides);
        lua_pop(in->L, 1);
    }
}

static void read_monitor(Table *in, int *out) {
    lua_State *L    = in->L;
    int        type = table_type(in, "monitor");
    if (type == LUA_TNUMBER) {
        float value = 0;
        table_number(in, "monitor", 1, 99, &value);
        *out = (int)value;
        return;
    }
    String name = {};
    table_string(in, "monitor", &name);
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
    Table in      = table_at(L, target, path);
    float seconds = 0;
    table_string(&in, "type", &widget->type);
    if (widget->type.length == 0) {
        luaL_error(L, "every widget needs a 'type'");
    }
    table_string(&in, "name", &widget->name);
    for (size_t i = 0; i < widget->name.length; i++) {
        if ((unsigned char)widget->name.data[i] <= ' ') {
            luaL_error(L, "'%sname' must not contain spaces", path);
        }
    }
    table_string(&in, "format", &widget->format);
    table_number(&in, "interval", 0.1, 86400, &seconds);
    widget->interval_ms = (uint32_t)(seconds * 1000);
    table_function(&in, "update", &widget->update);
    table_function(&in, "on_click", &widget->on_click);
    table_function(&in, "on_scroll", &widget->on_scroll);
    read_monitor(&in, &widget->monitor);
    table_string(&in, "panel", &widget->panel);
    table_string(&in, "icon", &widget->icon);
    table_string(&in, "label", &widget->label);
    table_color(&in, "foreground", &widget->foreground);
    table_color(&in, "background", &widget->background);
    widget->padding   = widget->background != 0 ? 8 : 0;
    widget->radius    = 5;
    widget->max_width = 400;
    table_number(&in, "padding", 0, MAX_WIDGET_PADDING, &widget->padding);
    table_number(&in, "max_width", 20, 10000, &widget->max_width);
    table_number(&in, "radius", 0, 100, &widget->radius);
    table_end(&in);
}

static void read_widgets(Table *in, Target *target, const char *key, WidgetList *list) {
    lua_State *L = in->L;
    if (!table_get(in, key, LUA_TTABLE)) {
        return;
    }
    size_t count = lua_rawlen(L, -1);
    if (count > MAX_WIDGETS_PER_SIDE) {
        luaL_error(L, "'%s' has more than %d widgets", key, (int)MAX_WIDGETS_PER_SIDE);
    }
    WidgetConfig *items = arena_new(target->arena, WidgetConfig, count);
    for (size_t i = 0; i < count; i++) {
        char path[32];
        snprintf(path, sizeof(path), "%s[%zu].", key, i + 1);
        lua_rawgeti(L, -1, (lua_Integer)i + 1);
        read_widget(L, target, path, &items[i]);
        lua_pop(L, 1);
    }
    *list = (WidgetList){ items, count };
    lua_pop(L, 1);
}

// panels = { name = { build = function } }
static void read_panels(Table *in, Target *target, PanelList *list) {
    lua_State *L     = in->L;
    size_t     count = 0;
    if (!table_get(in, "panels", LUA_TTABLE)) {
        return;
    }
    for (lua_pushnil(L); lua_next(L, -2) != 0; lua_pop(L, 1)) {
        count++;
        if (lua_type(L, -2) != LUA_TSTRING || !lua_istable(L, -1)) {
            luaL_error(L, "'panels' must contain tables with names");
        }
    }
    if (count > MAX_PANELS) {
        luaL_error(L, "there are more than %d 'panels'", (int)MAX_PANELS);
    }
    *list = (PanelList){ arena_new(target->arena, PanelConfig, count), 0 };
    for (lua_pushnil(L); lua_next(L, -2) != 0; lua_pop(L, 1)) {
        PanelConfig *panel = &list->items[list->count++];
        size_t       length;
        const char  *name     = lua_tolstring(L, -2, &length);
        float        seconds  = 0;
        char         path[64] = {};
        snprintf(path, sizeof(path), "panels.%.40s.", name);
        Table table   = table_at(L, target, path);
        panel->name   = StrNewSize(target->arena, (char *)name, length);
        panel->colors = &target->config->colors;
        table_function(&table, "build", &panel->build);
        if (panel->build == LUA_NOREF) {
            luaL_error(L, "'%sbuild' is missing: a panel needs that function", path);
        }
        table_number(&table, "width", 40, 1000, &panel->width);
        table_number(&table, "interval", 0.1, 86400, &seconds);
        panel->interval_ms = (uint32_t)(seconds * 1000);
        table_end(&table);
    }
    lua_pop(L, 1);
}

// From the table on top of the stack
static void read_layer(lua_State *L, Target *target) {
    Config *config = target->config;
    Table   in     = table_at(L, target, "");
    table_type(&in, "colors"); // Known; read_layers has read them
    table_number(&in, "height", 16, 200, &config->height);
    read_margin(&in, target, &config->margin);
    table_number(&in, "padding", 0, MAX_PADDING, &config->padding);
    table_number(&in, "spacing", 0, 200, &config->spacing);
    table_number(&in, "radius", 0, 100, &config->radius);
    String position = {};
    table_string(&in, "position", &position);
    if (position.length > 0) {
        config->bottom = StrEq(position, S("bottom"));
        if (!config->bottom && !StrEq(position, S("top"))) {
            luaL_error(L, "'position' must be \"top\" or \"bottom\"");
        }
    }
    table_bool(&in, "auto_hide", &config->auto_hide);
    table_bool(&in, "reserve_space", &config->reserve_space);
    table_bool(&in, "gpu", &config->gpu);
    table_color(&in, "background", &config->background);
    table_color(&in, "foreground", &config->foreground);
    table_color(&in, "hover", &config->hover);
    if (table_get(&in, "font", LUA_TTABLE)) {
        Table font = table_at(L, target, "font.");
        table_string(&font, "family", &config->font_family);
        table_number(&font, "size", 6, 100, &config->font_size);
        table_string(&font, "icons", &config->icon_font);
        table_end(&font);
        lua_pop(L, 1);
    }
    read_widgets(&in, target, "left", &config->widgets[SIDE_LEFT]);
    read_widgets(&in, target, "center", &config->widgets[SIDE_CENTER]);
    read_widgets(&in, target, "right", &config->widgets[SIDE_RIGHT]);
    read_panels(&in, target, &config->panels);
    table_end(&in);
}

// Takes the target and then one table per layer; a later one wins
static int read_layers(lua_State *L) {
    Target *target = lua_touserdata(L, 1);
    int     last   = lua_gettop(L);
    for (int i = 2; i <= last; i++) { // The colors of all first, so that every layer can use and change them
        if (!lua_istable(L, i)) {
            return luaL_error(L, "the configuration must return a table");
        }
        lua_pushvalue(L, i);
        Table in = { .L = L, .path = "", .arena = target->arena };
        table_palette(&in, "colors", target->arena, MAX_COLORS, &target->config->colors);
        lua_pop(L, 1);
    }
    for (int i = 2; i <= last; i++) {
        lua_pushvalue(L, i);
        read_layer(L, target);
        lua_pop(L, 1);
    }
    return 0;
}

// Leaves the result of the source text on the stack
static bool evaluate(Script *script, String source, const char *name, char *error, size_t cap) {
    return script_load(script, source, name, error, cap) && script_call(script, 0, 1, LOAD_BUDGET_MS, error, cap);
}

bool config_load(Config *config, Script *script, Arena *arena, String source, char *error, size_t cap) {
    *config           = (Config){};
    Target     target = { config, arena };
    lua_State *L      = script->L;
    int        top    = lua_gettop(L);
    lua_pushcfunction(L, read_layers);
    lua_pushlightuserdata(L, &target);
    bool ok = evaluate(script, str_view(DEFAULT_CONFIG, sizeof(DEFAULT_CONFIG)), "=defaults", error, cap) &&
              (source.length == 0 || evaluate(script, source, "=brim.lua", error, cap)) &&
              script_call(script, lua_gettop(L) - top - 1, 0, LOAD_BUDGET_MS, error, cap);
    lua_settop(L, top);
    return ok;
}
