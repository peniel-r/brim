#ifndef BRIM_TABLE_H
#define BRIM_TABLE_H

#include "base/text.h"

#include "lua.h"

// Reads the settings in one Lua table and notices the ones that nobody asked for. Everything here
// runs inside a protected call, reports mistakes with luaL_error, expects the table on top of the
// stack, and leaves a value alone when its key is missing.
typedef struct {
    lua_State  *L;
    const char *path;    // Where the table is, such as "font." or "left[1]."
    Arena      *arena;   // Texts are copied to it. nullptr: they stay in Lua and live as long as the table
    char       *warning; // Collects unknown settings. nullptr: they are mistakes
    size_t      warning_cap;
    bool        list; // It may also have values without a name
    const char *known[24];
    size_t      count;
} Table;

bool table_get(Table *table, const char *key, int type); // Pushes the value if it is there
void table_number(Table *table, const char *key, lua_Number min, lua_Number max, float *out);
void table_bool(Table *table, const char *key, bool *out);
void table_string(Table *table, const char *key, String *out);
void table_color(Table *table, const char *key, uint32_t *out);
void table_function(Table *table, const char *key, int *out); // A reference, or LUA_NOREF if it is missing
int  table_type(Table *table, const char *key);               // For settings of more than one type
void table_end(const Table *table);                           // Call it last: looks for unknown settings

#endif
