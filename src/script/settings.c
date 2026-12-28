#include "script/settings.h"

#include "script/icons.h"
#include "script/theme.h"

#include "lauxlib.h"

#include <stdio.h>
#include <string.h>

constexpr uint32_t BUDGET_MS = 200;
constexpr int      MAX_DEPTH = 4;

static const char HEADER[] =
    "# Written by Brim: what you changed in a panel. It counts until you change the same setting "
    "in brim.lua.\n# Delete this file to go back to brim.lua.\n";

// The settings that can be changed. A dot leads into a table.
static const char *const KEYS[] = {
    "theme",        "position",         "height",        "margin",
    "padding",      "spacing",          "radius",        "backdrop",
    "background",   "foreground",       "hover",         "border",
    "border_width", "auto_hide",        "reserve_space", "gpu",
    "font.family",  "font.size",        "font.icons",    "panel.radius",
    "panel.accent", "panel.background", "panel.border",  "panel.foreground",
    "panel.hover",  "panel.control",    "panel.focus",   "panel.border_width",
    "icons",        "widgets",
};
constexpr size_t KEY_COUNT = sizeof(KEYS) / sizeof(KEYS[0]);

static const char *const SIDES[] = { "left", "center", "right" };

// The state is a table in the registry with these in it, each of them by the name of a setting
static const char STATE[]   = "brim.settings";
static const char SAVED[]   = "saved";   // As the configuration was loaded with
static const char PENDING[] = "pending"; // With the changes since
static const char OWN[]     = "own";     // What brim.lua has, as text
static const char BASE[]    = "base";    // What counts without settings.toml
static const char ITEMS[]   = "items";   // The widgets of brim.lua as a list with `value` and `text`

static bool is_key(const char *key) {
    for (size_t i = 0; i < KEY_COUNT; i++) {
        if (strcmp(KEYS[i], key) == 0) {
            return true;
        }
    }
    return false;
}

static void push_raw(lua_State *L, int table, const char *key) {
    table = lua_absindex(L, table);
    if (lua_istable(L, table)) {
        lua_pushstring(L, key);
        lua_rawget(L, table);
    } else {
        lua_pushnil(L);
    }
}

// Pops the value
static void set_raw(lua_State *L, int table, const char *key) {
    table = lua_absindex(L, table);
    lua_pushstring(L, key);
    lua_insert(L, -2);
    lua_rawset(L, table);
}

static void push_part(lua_State *L, const char *part) {
    luaL_getsubtable(L, LUA_REGISTRYINDEX, STATE);
    luaL_getsubtable(L, -1, part);
    lua_remove(L, -2);
}

// The value of "font.size" in a table
static void push_setting(lua_State *L, int table, const char *key) {
    const char *dot = strchr(key, '.');
    if (dot != nullptr) {
        lua_pushlstring(L, key, (size_t)(dot - key));
        push_raw(L, table, lua_tostring(L, -1));
        push_raw(L, -1, dot + 1);
        lua_replace(L, -3);
        lua_pop(L, 1);
        return;
    }
    push_raw(L, table, key);
}

// Pops the value
static void put_setting(lua_State *L, int table, const char *key) {
    const char *dot = strchr(key, '.');
    table           = lua_absindex(L, table);
    if (dot == nullptr) {
        set_raw(L, table, key);
        return;
    }
    lua_pushlstring(L, key, (size_t)(dot - key));
    luaL_getsubtable(L, table, lua_tostring(L, -1));
    lua_pushvalue(L, -3);
    set_raw(L, -2, dot + 1);
    lua_pop(L, 3);
}

// Values as text, in the notation of TOML

static void push_quoted(lua_State *L, const char *text, size_t length) {
    luaL_Buffer out;
    luaL_buffinit(L, &out);
    luaL_addchar(&out, '"');
    for (size_t i = 0; i < length; i++) {
        unsigned char c = (unsigned char)text[i];
        if (c < ' ' || c == 0x7F) {
            char escape[8];
            snprintf(escape, sizeof(escape), "\\u%04X", c);
            luaL_addstring(&out, escape);
        } else {
            if (c == '"' || c == '\\') {
                luaL_addchar(&out, '\\');
            }
            luaL_addchar(&out, (char)c);
        }
    }
    luaL_addchar(&out, '"');
    luaL_pushresult(&out);
}

static void push_text(lua_State *L, int index, int depth);

// Pushes the first name in the table after the one on top of the stack, or nil. In this order a table always gives the
// same text.
static void push_next_name(lua_State *L, int index) {
    int before = lua_gettop(L);
    lua_pushnil(L);
    int best = lua_gettop(L);
    for (lua_pushnil(L); lua_next(L, index) != 0; lua_pop(L, 1)) {
        int key = lua_gettop(L) - 1;
        if (lua_type(L, key) == LUA_TSTRING && (lua_isnil(L, before) || lua_compare(L, before, key, LUA_OPLT)) &&
            (lua_isnil(L, best) || lua_compare(L, key, best, LUA_OPLT))) {
            lua_pushvalue(L, key);
            lua_replace(L, best);
        }
    }
}

// Lists, and tables with names
static void push_table_text(lua_State *L, int index, int depth) {
    lua_Integer count = (lua_Integer)lua_rawlen(L, index);
    bool        list  = true;
    lua_pushliteral(L, "");
    int text = lua_gettop(L);
    lua_pushnil(L);
    int name = text + 1;
    for (push_next_name(L, index); count == 0 && !lua_isnil(L, -1); push_next_name(L, index)) {
        size_t      length = 0;
        const char *key    = lua_tolstring(L, -1, &length);
        lua_replace(L, name);
        push_quoted(L, key, length);
        lua_pushvalue(L, name);
        lua_rawget(L, index);
        push_text(L, lua_gettop(L), depth + 1);
        bool bare =
            length > 0 && strspn(key, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-") == length;
        lua_pushfstring(L, "%s%s%s = %s", lua_tostring(L, text), list ? "" : ", ",
                        bare ? key : lua_tostring(L, name + 1), lua_tostring(L, -1));
        lua_replace(L, text);
        lua_settop(L, name);
        list = false;
    }
    lua_settop(L, text);
    for (lua_Integer i = 1; i <= count; i++) {
        lua_rawgeti(L, index, i);
        push_text(L, lua_gettop(L), depth + 1);
        lua_pushfstring(L, "%s%s%s", lua_tostring(L, text), i > 1 ? ", " : "", lua_tostring(L, -1));
        lua_replace(L, text);
        lua_settop(L, text);
    }
    lua_pushfstring(L, list ? "[%s]" : "{ %s }", lua_tostring(L, text));
    lua_remove(L, text);
}
// Empty for nil
static void push_text(lua_State *L, int index, int depth) {
    size_t      length = 0;
    const char *text;
    char        number[40];
    luaL_checkstack(L, 10, nullptr);
    switch (lua_type(L, index)) {
        case LUA_TNIL:
            lua_pushliteral(L, "");
            break;
        case LUA_TSTRING:
            text = lua_tolstring(L, index, &length);
            push_quoted(L, text, length);
            break;
        case LUA_TNUMBER: // 14.0 and 14 are the same
            snprintf(number, sizeof(number), "%.14g", lua_tonumber(L, index));
            lua_pushstring(L, number);
            break;
        case LUA_TBOOLEAN:
            lua_pushstring(L, lua_toboolean(L, index) ? "true" : "false");
            break;
        case LUA_TTABLE:
            if (depth < MAX_DEPTH) {
                push_table_text(L, index, depth);
                break;
            }
            [[fallthrough]];
        default:
            push_quoted(L, luaL_typename(L, index), strlen(luaL_typename(L, index)));
    }
}

// Widgets

// What a user sees: several buttons need more than their type
static void push_label(lua_State *L, int widget, const char *key) {
    static const char *const HINTS[] = { "panel", "format", "label" };
    push_raw(L, widget, "name");
    push_raw(L, widget, "type");
    const char *type = lua_tostring(L, -1);
    bool        vague =
        type != nullptr && (strcmp(type, "button") == 0 || strcmp(type, "text") == 0 || strcmp(type, "lua") == 0);
    for (size_t i = 0; i < 3 && vague && !lua_isstring(L, -2); i++) {
        push_raw(L, widget, HINTS[i]);
        if (lua_type(L, -1) == LUA_TSTRING && lua_rawlen(L, -1) > 0) {
            lua_pushfstring(L, "%s (%s)", type, lua_tostring(L, -1));
            lua_replace(L, -4);
            lua_pop(L, 2);
            return;
        }
        lua_pop(L, 1);
    }
    lua_pop(L, 2);
    lua_pushstring(L, key);
}

// Pushes { left = names, center = names, right = names } and a table that has the widget for each name. A widget is
// called by its name or type, and the second one "cpu#2". Fills in ITEMS.
static void push_arrangement(lua_State *L, int defaults, int own) {
    int arrangement = lua_gettop(L) + 1, widgets = arrangement + 1, counts = arrangement + 2, items = arrangement + 3;
    lua_newtable(L);
    lua_newtable(L);
    lua_newtable(L);
    push_part(L, ITEMS);
    for (size_t side = 0; side < 3; side++) {
        lua_newtable(L);
        push_raw(L, own, SIDES[side]);
        if (lua_isnil(L, -1)) {
            lua_pop(L, 1);
            push_raw(L, defaults, SIDES[side]);
        }
        int         names = lua_gettop(L) - 1, list = names + 1;
        lua_Integer count = lua_istable(L, list) ? (lua_Integer)lua_rawlen(L, list) : 0;
        for (lua_Integer i = 1; i <= count; i++) {
            lua_rawgeti(L, list, i);
            int widget = lua_gettop(L);
            push_raw(L, widget, "name");
            if (lua_type(L, -1) != LUA_TSTRING || lua_rawlen(L, -1) == 0) {
                push_raw(L, widget, "type");
            }
            if (lua_type(L, -1) != LUA_TSTRING) { // A mistake, which config.c reports
                lua_settop(L, list);
                continue;
            }
            const char *name = lua_tostring(L, -1);
            push_raw(L, counts, name);
            int seen = (int)lua_tointeger(L, -1) + 1;
            lua_pushinteger(L, seen);
            set_raw(L, counts, name);
            const char *key = seen > 1 ? lua_pushfstring(L, "%s#%d", name, seen) : lua_pushstring(L, name);
            lua_pushvalue(L, -1);
            lua_rawseti(L, names, (lua_Integer)lua_rawlen(L, names) + 1);
            lua_pushvalue(L, widget);
            set_raw(L, widgets, key);
            lua_newtable(L);
            lua_pushstring(L, key);
            set_raw(L, -2, "value");
            push_label(L, widget, key);
            set_raw(L, -2, "text");
            lua_rawseti(L, items, (lua_Integer)lua_rawlen(L, items) + 1);
            lua_settop(L, list);
        }
        lua_pop(L, 1);
        set_raw(L, arrangement, SIDES[side]);
    }
    lua_settop(L, widgets);
}

static const SettingsHost *host_of(lua_State *L) {
    lua_getfield(L, LUA_REGISTRYINDEX, "brim.settings.host");
    const SettingsHost *host = lua_touserdata(L, -1);
    lua_pop(L, 1);
    return host;
}

// A widget that brim.lua does not have: only its type, and a click that opens its panel
static void push_new_widget(lua_State *L, const char *type) {
    const SettingsHost *host = host_of(L);
    bool                own = false, panel = false;
    lua_getfield(L, LUA_REGISTRYINDEX, SCRIPT_WIDGETS);
    push_raw(L, -1, type);
    if (lua_istable(L, -1)) {
        own = true;
        push_raw(L, -1, "panel");
        panel = !lua_isnil(L, -1);
        lua_pop(L, 1);
    }
    lua_pop(L, 2);
    for (size_t i = 0; host != nullptr && !own && i < host->widget_count; i++) {
        panel = panel || (strcmp(host->widgets[i].name, type) == 0 && host->widgets[i].has_panel);
    }
    lua_newtable(L);
    lua_pushstring(L, type);
    set_raw(L, -2, "type");
    if (panel) {
        lua_pushboolean(L, true);
        set_raw(L, -2, "clickable");
    }
}

// Turns names into the widgets they stand for, as `left`, `center` and `right` of the layer
static void put_widgets(lua_State *L, int layer, int saved, int widgets) {
    if (!lua_istable(L, saved)) {
        luaL_error(L, "'widgets' must be a table");
    }
    for (size_t side = 0; side < 3; side++) {
        push_raw(L, saved, SIDES[side]);
        lua_Integer count = lua_istable(L, -1) ? (lua_Integer)lua_rawlen(L, -1) : 0;
        lua_newtable(L);
        for (lua_Integer i = 1; i <= count; i++) {
            int type = lua_rawgeti(L, -2, i);
            if (type == LUA_TTABLE) { // Added in a panel, with settings of its own
                lua_rawseti(L, -2, i);
                continue;
            }
            if (type != LUA_TSTRING) {
                luaL_error(L, "'widgets.%s' must contain names and tables", SIDES[side]);
            }
            const char *name = lua_tostring(L, -1);
            push_raw(L, widgets, name);
            if (lua_isnil(L, -1)) {
                lua_pop(L, 1);
                push_new_widget(L, name);
            }
            lua_rawseti(L, -3, i);
            lua_pop(L, 1);
        }
        set_raw(L, layer, SIDES[side]);
        lua_pop(L, 1);
    }
}

static bool has_sides(lua_State *L, int own) {
    bool found = false;
    for (size_t side = 0; side < 3; side++) {
        push_raw(L, own, SIDES[side]);
        found = found || !lua_isnil(L, -1);
        lua_pop(L, 1);
    }
    return found;
}

bool settings_layer(lua_State *L, int defaults, int own, int saved) {
    bool dropped = false;
    luaL_checkstack(L, 30, nullptr);
    lua_pushnil(L); // Starts afresh
    lua_setfield(L, LUA_REGISTRYINDEX, STATE);
    lua_newtable(L);
    int layer = lua_gettop(L), arrangement = layer + 1, widgets = layer + 2;
    push_arrangement(L, defaults, own);
    push_part(L, OWN);
    push_part(L, SAVED);
    push_part(L, PENDING);
    push_part(L, BASE);
    push_raw(L, saved, "before");
    int texts = widgets + 1, kept = texts + 1, pending = kept + 1, base = pending + 1, before = base + 1;
    lua_pushvalue(L, arrangement);
    set_raw(L, base, "widgets");
    for (size_t i = 0; i < KEY_COUNT; i++) {
        bool is_widgets = strcmp(KEYS[i], "widgets") == 0;
        if (is_widgets && !has_sides(L, own)) { // The defaults may differ in the next version
            lua_pushnil(L);
        } else if (is_widgets) {
            lua_pushvalue(L, arrangement);
        } else {
            push_setting(L, own, KEYS[i]);
        }
        push_text(L, lua_gettop(L), 0);
        int text = lua_gettop(L);
        push_setting(L, saved, KEYS[i]);
        push_raw(L, before, KEYS[i]);
        int value = text + 1;
        if (!lua_isnil(L, value) && lua_isstring(L, value + 1) && !lua_rawequal(L, text, value + 1)) {
            dropped = true;
        } else if (!lua_isnil(L, value)) {
            lua_pushvalue(L, value);
            set_raw(L, kept, KEYS[i]);
            lua_pushvalue(L, value);
            set_raw(L, pending, KEYS[i]);
            if (is_widgets) {
                put_widgets(L, layer, value, widgets);
            } else {
                lua_pushvalue(L, value);
                put_setting(L, layer, KEYS[i]);
            }
        }
        lua_settop(L, text);
        set_raw(L, texts, KEYS[i]);
        lua_pop(L, 1);
    }
    lua_settop(L, layer);
    return dropped;
}

void settings_note(lua_State *L, int first, int last) {
    push_part(L, BASE);
    int base = lua_gettop(L);
    for (size_t i = 0; i < KEY_COUNT; i++) {
        for (int layer = last; layer >= first && strcmp(KEYS[i], "widgets") != 0; layer--) {
            push_setting(L, layer, KEYS[i]);
            if (!lua_isnil(L, -1)) {
                set_raw(L, base, KEYS[i]);
                break;
            }
            lua_pop(L, 1);
        }
    }
    // The table of a theme would not say that it comes from there
    push_setting(L, last, "icons");
    if (lua_isnil(L, -1)) {
        lua_pushliteral(L, ICONS_OF_THEME);
    }
    set_raw(L, base, "icons");
    lua_settop(L, base - 1);
}

// brim.settings

static const char *check_key(lua_State *L) {
    const char *key = luaL_checkstring(L, 1);
    if (!is_key(key)) {
        luaL_error(L, "brim.settings: there is no '%s' that can be changed", key);
    }
    return key;
}

// So that a script can change what it got
static void push_copy(lua_State *L, int index, int depth) {
    if (!lua_istable(L, index) || depth == MAX_DEPTH) {
        lua_pushvalue(L, index);
        return;
    }
    luaL_checkstack(L, 6, nullptr);
    lua_newtable(L);
    for (lua_pushnil(L); lua_next(L, index) != 0; lua_pop(L, 1)) {
        lua_pushvalue(L, -2);
        push_copy(L, lua_gettop(L) - 1, depth + 1);
        lua_rawset(L, -5);
    }
}

static int get(lua_State *L) {
    const char *key = check_key(L);
    push_part(L, PENDING);
    push_raw(L, -1, key);
    if (lua_isnil(L, -1)) {
        push_part(L, BASE);
        push_raw(L, -1, key);
    }
    push_copy(L, lua_gettop(L), 0);
    return 1;
}

static void check_text(lua_State *L, int index, int depth) {
    size_t      length = 0;
    int         type   = lua_type(L, index);
    const char *text   = type == LUA_TSTRING ? lua_tolstring(L, index, &length) : "";
    if (type == LUA_TTABLE && depth < MAX_DEPTH) {
        luaL_checkstack(L, 4, nullptr);
        bool list = lua_rawlen(L, index) > 0;
        for (lua_pushnil(L); lua_next(L, index) != 0; lua_pop(L, 1)) {
            if (list ? !lua_isinteger(L, -2) : lua_type(L, -2) != LUA_TSTRING) {
                luaL_error(L, "brim.settings.set: a table must be a list or have only names");
            }
            check_text(L, lua_gettop(L) - 1, depth + 1);
            check_text(L, lua_gettop(L), depth + 1);
        }
    } else if ((type != LUA_TSTRING && type != LUA_TNUMBER && type != LUA_TBOOLEAN) ||
               !str_is_utf8(str_view(text, length))) {
        luaL_error(L, "brim.settings.set: a %s cannot be saved",
                   type == LUA_TSTRING ? "text that is not UTF-8" : luaL_typename(L, index));
    }
}

static int set(lua_State *L) {
    const char         *key  = check_key(L);
    const SettingsHost *host = host_of(L);
    lua_settop(L, 2);
    if (!lua_isnil(L, 2)) {
        check_text(L, 2, 0);
        push_text(L, 2, 0);
        // What the theme has is also what counts without a word in brim.lua
        if (strcmp(key, "icons") == 0 || strcmp(key, "foreground") == 0) {
            push_part(L, BASE);
            push_raw(L, -1, key);
            push_text(L, lua_gettop(L), 0);
        } else {
            push_part(L, OWN);
            push_raw(L, -1, key);
        }
        if (lua_rawequal(L, 3, -1)) { // As in brim.lua again
            lua_pushnil(L);
            lua_replace(L, 2);
        }
    }
    host->changing(L, host->context, key);
    push_part(L, PENDING);
    push_copy(L, 2, 0);
    set_raw(L, -2, key);
    return 0;
}

static int list_changed(lua_State *L) {
    push_part(L, PENDING);
    lua_newtable(L);
    for (size_t i = 0; i < KEY_COUNT; i++) {
        push_raw(L, -2, KEYS[i]);
        bool there = !lua_isnil(L, -1);
        lua_pop(L, 1);
        if (there) {
            lua_pushstring(L, KEYS[i]);
            lua_rawseti(L, -2, (lua_Integer)lua_rawlen(L, -2) + 1);
        }
    }
    return 1;
}

static int push_list(lua_State *L, const char *const *texts, size_t count) {
    lua_newtable(L);
    for (size_t i = 0; i < count; i++) {
        lua_pushstring(L, texts[i]);
        lua_rawseti(L, -2, (lua_Integer)i + 1);
    }
    return 1;
}

// All; or what `icons` can name, which begins with the word for those of the theme
static int push_themes(lua_State *L, const wchar_t *folder, bool with_icons) {
    String names[THEMES_MAX];
    Arena *arena = arena_create(1024);
    size_t found = theme_list(arena, folder, names), count = 0;
    size_t used = 0;
    for (size_t i = 0; i < found; i++) {
        if (!with_icons || (!StrEq(names[i], S(ICONS_OF_THEME)) && theme_has_icons(arena, folder, names[i]))) {
            names[count++] = names[i];
        }
    }
    char *text = lua_newuserdatauv(L, THEMES_MAX * MAX_PATH, 0); // Lua may stop here, so the arena goes first
    for (size_t i = 0; i < count; i++) {
        String name = str_clip(names[i], MAX_PATH - 1);
        memcpy(text + used, name.data, name.length);
        text[used + name.length] = '\0';
        used += name.length + 1;
    }
    ArenaFree(arena);
    lua_newtable(L);
    if (with_icons) {
        lua_pushliteral(L, ICONS_OF_THEME);
        lua_rawseti(L, -2, 1);
    }
    for (size_t i = 0; i < count; i++) {
        lua_pushstring(L, text);
        text += strlen(text) + 1;
        lua_rawseti(L, -2, (lua_Integer)(i + with_icons) + 1);
    }
    return 1;
}

// What brim.lua has itself is the last one, so that a panel can go back to it
static int push_icon_sets(lua_State *L, const wchar_t *folder) {
    push_themes(L, folder, true);
    int list = lua_gettop(L);
    push_part(L, BASE);
    push_raw(L, -1, "icons");
    if (lua_istable(L, -1)) {
        push_copy(L, lua_gettop(L), 0);
        lua_rawseti(L, list, (lua_Integer)lua_rawlen(L, list) + 1);
    }
    lua_settop(L, list);
    return 1;
}

// The text of the theme, one for dark and one for bright wallpapers, and what brim.lua has if that is another color
static int push_text_colors(lua_State *L) {
    static const char *const COLORS[] = { "text", "#FFFFFF", "#1A1A1A" };
    constexpr int            COUNT    = sizeof(COLORS) / sizeof(COLORS[0]);
    lua_newtable(L);
    int list = lua_gettop(L);
    push_part(L, BASE);
    push_raw(L, -1, "foreground");
    bool other = lua_type(L, -1) == LUA_TSTRING;
    for (int i = 0; i < COUNT; i++) {
        other = other && strcmp(lua_tostring(L, list + 2), COLORS[i]) != 0;
        lua_pushstring(L, COLORS[i]);
        lua_rawseti(L, list, i + 1);
    }
    if (other) {
        lua_rawseti(L, list, COUNT + 1);
    }
    lua_settop(L, list);
    return 1;
}

static void add_widget_choice(lua_State *L, int list, int seen, const char *type, bool needs_more) {
    push_raw(L, seen, type);
    if (lua_isnil(L, -1) || needs_more) { // A new button has nothing to do with one in brim.lua
        lua_newtable(L);
        lua_pushstring(L, type);
        set_raw(L, -2, "value");
        lua_pushstring(L, type);
        set_raw(L, -2, "text");
        if (needs_more) {
            lua_pushboolean(L, true);
            set_raw(L, -2, "needs_more");
        }
        lua_rawseti(L, list, (lua_Integer)lua_rawlen(L, list) + 1);
        lua_pushboolean(L, true);
        set_raw(L, seen, type);
    }
    lua_pop(L, 1);
}

// Those of brim.lua, then the types that are not among them
static int push_widgets(lua_State *L, const SettingsHost *host) {
    push_part(L, ITEMS);
    push_copy(L, lua_gettop(L), 0);
    lua_newtable(L);
    int list = lua_gettop(L) - 1, seen = list + 1;
    for (lua_Integer i = 1, count = (lua_Integer)lua_rawlen(L, list); i <= count; i++) {
        lua_rawgeti(L, list, i);
        push_raw(L, -1, "value");
        lua_pushboolean(L, true);
        set_raw(L, seen, lua_tostring(L, -2));
        lua_pop(L, 2);
    }
    for (size_t i = 0; i < host->widget_count; i++) {
        add_widget_choice(L, list, seen, host->widgets[i].name, host->widgets[i].needs_more);
    }
    if (lua_getfield(L, LUA_REGISTRYINDEX, SCRIPT_WIDGETS) == LUA_TTABLE) {
        for (lua_pushnil(L); lua_next(L, -2) != 0; lua_pop(L, 1)) {
            add_widget_choice(L, list, seen, lua_tostring(L, -2), false);
        }
    }
    lua_pushvalue(L, list);
    return 1;
}

static int choices(lua_State *L) {
    static const char *const POSITIONS[] = { "top", "bottom" };
    static const char *const BACKDROPS[] = { "none", "acrylic", "glass", "mica", "mica_alt" };
    const char              *key         = check_key(L);
    const SettingsHost      *host        = host_of(L);
    if (strcmp(key, "theme") == 0) {
        return push_themes(L, host->themes, false);
    }
    if (strcmp(key, "icons") == 0) {
        return push_icon_sets(L, host->themes);
    }
    if (strcmp(key, "foreground") == 0) {
        return push_text_colors(L);
    }
    if (strcmp(key, "widgets") == 0) {
        return push_widgets(L, host);
    }
    return strcmp(key, "position") == 0   ? push_list(L, POSITIONS, 2)
           : strcmp(key, "backdrop") == 0 ? push_list(L, BACKDROPS, 5)
                                          : 0;
}

void settings_add(lua_State *L, const SettingsHost *host) {
    static const luaL_Reg FUNCTIONS[] = {
        { "get", get }, { "set", set }, { "changed", list_changed }, { "choices", choices }, { nullptr, nullptr }
    };
    lua_pushlightuserdata(L, (void *)host);
    lua_setfield(L, LUA_REGISTRYINDEX, "brim.settings.host");
    luaL_newlib(L, FUNCTIONS);
    lua_setfield(L, -2, "settings");
}

// The app's side

static int make_text(lua_State *L) {
    bool any = false;
    push_part(L, PENDING);
    push_part(L, OWN);
    lua_pushstring(L, HEADER);
    lua_pushliteral(L, "\n[before] # What brim.lua had then\n");
    for (size_t i = 0; i < KEY_COUNT; i++) {
        push_raw(L, 1, KEYS[i]);
        if (!lua_isnil(L, 5)) {
            push_text(L, 5, 0);
            lua_pushfstring(L, "%s%s = %s\n", lua_tostring(L, 3), KEYS[i], lua_tostring(L, 6));
            lua_replace(L, 3);
            push_raw(L, 2, KEYS[i]);
            push_text(L, lua_gettop(L), 0);
            lua_pushfstring(L, "%s\"%s\" = %s\n", lua_tostring(L, 4), KEYS[i], lua_tostring(L, -1));
            lua_replace(L, 4);
            any = true;
        }
        lua_settop(L, 4);
    }
    lua_concat(L, 2);
    if (!any) {
        lua_pushliteral(L, "");
    }
    return 1;
}

bool settings_text(Script *script, Arena *arena, String *text, char *error, size_t cap) {
    lua_pushcfunction(script->L, make_text);
    if (!script_call(script, 0, 1, BUDGET_MS, error, cap)) {
        return false;
    }
    size_t      length = 0;
    const char *data   = lua_tolstring(script->L, -1, &length);
    *text              = StrNewSize(arena, (char *)data, length);
    lua_pop(script->L, 1);
    return true;
}

static int revert(lua_State *L) {
    push_part(L, SAVED);
    luaL_getsubtable(L, LUA_REGISTRYINDEX, STATE);
    push_copy(L, 1, 0);
    lua_setfield(L, -2, PENDING);
    return 0;
}

void settings_revert(Script *script) {
    char error[128];
    lua_pushcfunction(script->L, revert);
    script_call(script, 0, 0, BUDGET_MS, error, sizeof(error));
}
