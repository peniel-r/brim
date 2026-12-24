#include "script/table.h"

#include "lauxlib.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void table_know(Table *table, const char *key) {
    if (table->count < sizeof(table->known) / sizeof(table->known[0])) {
        table->known[table->count++] = key;
    }
}

static int push(const Table *table, const char *key) {
    if (table->arena != nullptr) {
        return lua_getfield(table->L, -1, key);
    }
    // Without a copy the text has to be in the table itself, not made up by a metatable
    lua_pushstring(table->L, key);
    return lua_rawget(table->L, -2);
}

int table_type(Table *table, const char *key) {
    table_know(table, key);
    int type = push(table, key);
    lua_pop(table->L, 1);
    return type;
}

bool table_get(Table *table, const char *key, int type) {
    lua_State *L = table->L;
    table_know(table, key);
    int found = push(table, key);
    if (found == LUA_TNIL) {
        lua_pop(L, 1);
        return false;
    }
    if (found != type) {
        luaL_error(L, "'%s%s' must be a %s, not a %s", table->path, key, lua_typename(L, type), lua_typename(L, found));
    }
    return true;
}

static void report(const Table *table, const char *key) {
    if (table->warning == nullptr) {
        luaL_error(table->L, "unknown setting '%s%s'", table->path, key);
        return;
    }
    size_t used = strlen(table->warning);
    snprintf(table->warning + used, table->warning_cap - used, "%s'%s%s'", used == 0 ? "unknown setting " : ", ",
             table->path, key);
}

void table_end(const Table *table) {
    lua_State *L = table->L;
    lua_pushnil(L);
    while (lua_next(L, -2) != 0) {
        lua_pop(L, 1); // Only the key matters
        const char *key   = lua_type(L, -1) == LUA_TSTRING ? lua_tostring(L, -1) : "[...]";
        bool        known = table->list && lua_isinteger(L, -1);
        for (size_t i = 0; i < table->count && !known; i++) {
            known = strcmp(table->known[i], key) == 0;
        }
        if (!known) {
            report(table, key);
        }
    }
}

void table_number(Table *table, const char *key, lua_Number min, lua_Number max, float *out) {
    if (table_get(table, key, LUA_TNUMBER)) {
        lua_Number value = lua_tonumber(table->L, -1);
        if (!(value >= min && value <= max)) {
            luaL_error(table->L, "'%s%s' must be between %f and %f", table->path, key, min, max);
        }
        *out = (float)value;
        lua_pop(table->L, 1);
    }
}

void table_bool(Table *table, const char *key, bool *out) {
    if (table_get(table, key, LUA_TBOOLEAN)) {
        *out = lua_toboolean(table->L, -1);
        lua_pop(table->L, 1);
    }
}

void table_string(Table *table, const char *key, String *out) {
    if (table_get(table, key, LUA_TSTRING)) {
        size_t      len  = 0;
        const char *text = lua_tolstring(table->L, -1, &len);
        *out             = table->arena != nullptr ? StrNewSize(table->arena, (char *)text, len) : str_view(text, len);
        lua_pop(table->L, 1);
    }
}

void table_function(Table *table, const char *key, int *out) {
    *out = table_get(table, key, LUA_TFUNCTION) ? luaL_ref(table->L, LUA_REGISTRYINDEX) : LUA_NOREF;
}

static NamedColor *find_own(const Palette *palette, String name) {
    for (size_t i = 0; palette != nullptr && i < palette->count; i++) {
        if (StrEq(palette->items[i].name, name)) {
            return &palette->items[i];
        }
    }
    return nullptr;
}

static const NamedColor *find_color(const Palette *palette, String name) {
    const NamedColor *own = find_own(palette, name);
    return own != nullptr || palette == nullptr || !StrEq(palette->windows.name, name) ? own : &palette->windows;
}

uint32_t palette_color(const Palette *palette, String name, uint32_t otherwise) {
    const NamedColor *named = find_color(palette, name);
    return named != nullptr ? named->color : otherwise;
}

// "#RRGGBB", "#AARRGGBB" or a name, and after a slash the opacity in percent
static bool parse_color(const char *text, size_t length, const Palette *palette, uint32_t *out) {
    char         *end   = nullptr;
    const char   *slash = memchr(text, '/', length);
    unsigned long share = 100;
    if (slash != nullptr) {
        share = slash[1] >= '0' && slash[1] <= '9' ? strtoul(slash + 1, &end, 10) : 101;
        if (share > 100 || end != text + length) {
            return false;
        }
        length = (size_t)(slash - text);
    }
    if (text[0] == '#') {
        unsigned long value = text[1] != '-' && text[1] != '+' ? strtoul(text + 1, &end, 16) : 0;
        if (end != text + length || (length != 7 && length != 9)) {
            return false;
        }
        *out = (uint32_t)value | (length == 7 ? 0xFF000000u : 0);
    } else {
        const NamedColor *named = find_color(palette, str_view(text, length));
        if (named == nullptr) {
            return false;
        }
        *out = named->color;
    }
    *out = (*out & 0xFFFFFF) | (uint32_t)((*out >> 24) * share / 100) << 24;
    return true;
}

void table_color(Table *table, const char *key, uint32_t *out) {
    if (table_get(table, key, LUA_TSTRING)) {
        size_t      length = 0;
        const char *text   = lua_tolstring(table->L, -1, &length);
        if (!parse_color(text, length, table->palette, out)) {
            luaL_error(table->L, "'%s%s' must look like \"#RRGGBB\" or \"#AARRGGBB\", or be a name from 'colors'",
                       table->path, key);
        }
        lua_pop(table->L, 1);
    }
}

void table_background(Table *table, const char *key, uint32_t *out) {
    if (table_type(table, key) != LUA_TNUMBER) {
        table_color(table, key, out);
        return;
    }
    float             percent = 0;
    const NamedColor *base    = find_color(table->palette, S("base"));
    table_number(table, key, 0, 100, &percent);
    if (base == nullptr) {
        luaL_error(table->L, "'%s%s' needs a color with the name 'base'", table->path, key);
        return;
    }
    *out = (base->color & 0xFFFFFF) | (uint32_t)((float)(base->color >> 24) * percent / 100) << 24;
}

void table_palette(Table *table, const char *key, Arena *arena, size_t max, Palette *out) {
    lua_State *L = table->L;
    if (!table_get(table, key, LUA_TTABLE)) {
        return;
    }
    if (out->items == nullptr) {
        out->items = arena_new(arena, NamedColor, max);
    }
    Palette given = { .windows = out->windows };
    for (lua_pushnil(L); lua_next(L, -2) != 0; lua_pop(L, 1)) {
        if (lua_type(L, -2) != LUA_TSTRING || lua_type(L, -1) != LUA_TSTRING) {
            luaL_error(L, "'%s%s' must contain colors with names", table->path, key);
        }
        size_t      name_length = 0, length = 0;
        const char *name = lua_tolstring(L, -2, &name_length), *text = lua_tolstring(L, -1, &length);
        uint32_t    color = 0;
        if (name_length == 0 || name[0] == '#' || memchr(name, '/', name_length) != nullptr) {
            luaL_error(L, "'%s' cannot be the name of a color", name);
        }
        if (!parse_color(text, length, &given, &color)) {
            luaL_error(L, "'%s%s.%s' must look like \"#RRGGBB\" or \"#AARRGGBB\"", table->path, key, name);
        }
        NamedColor *named = find_own(out, str_view(name, name_length));
        if (named == nullptr) {
            if (out->count == max) {
                luaL_error(L, "'%s%s' has more than %d names", table->path, key, (int)max);
            }
            named       = &out->items[out->count++];
            named->name = StrNewSize(arena, (char *)name, name_length);
        }
        named->color = color;
    }
    lua_pop(L, 1);
}
