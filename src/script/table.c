#include "script/table.h"

#include "lauxlib.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void know(Table *table, const char *key) {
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
    int type = push(table, key);
    lua_pop(table->L, 1);
    return type;
}

bool table_get(Table *table, const char *key, int type) {
    lua_State *L = table->L;
    know(table, key);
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

void table_color(Table *table, const char *key, uint32_t *out) {
    if (table_get(table, key, LUA_TSTRING)) {
        size_t        len   = 0;
        const char   *text  = lua_tolstring(table->L, -1, &len);
        char         *end   = nullptr;
        unsigned long value = text[0] == '#' && text[1] != '-' && text[1] != '+' ? strtoul(text + 1, &end, 16) : 0;
        if (end != text + len || (len != 7 && len != 9)) {
            luaL_error(table->L, "'%s%s' must look like \"#RRGGBB\" or \"#AARRGGBB\"", table->path, key);
        }
        *out = (uint32_t)value | (len == 7 ? 0xFF000000u : 0);
        lua_pop(table->L, 1);
    }
}
