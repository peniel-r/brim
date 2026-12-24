#include "script/toml.h"

#include "lauxlib.h"
#include "tomlc17.h"

#include <limits.h>
#include <stdio.h>

constexpr uint32_t CONVERT_BUDGET_MS = 500;

// tomlc17 allows few levels of nesting, so this cannot go deep
static void push(lua_State *L, const toml_datum_t *value) {
    luaL_checkstack(L, 4, nullptr);
    switch (value->type) {
        case TOML_STRING:
            lua_pushlstring(L, value->u.str.ptr, (size_t)value->u.str.len);
            break;
        case TOML_INT64:
            lua_pushinteger(L, value->u.int64);
            break;
        case TOML_FP64:
            lua_pushnumber(L, value->u.fp64);
            break;
        case TOML_BOOLEAN:
            lua_pushboolean(L, value->u.boolean);
            break;
        case TOML_ARRAY:
            lua_createtable(L, value->u.arr.size, 0);
            for (int32_t i = 0; i < value->u.arr.size; i++) {
                push(L, &value->u.arr.elem[i]);
                lua_rawseti(L, -2, i + 1);
            }
            break;
        case TOML_TABLE:
            lua_createtable(L, 0, value->u.tab.size);
            for (int32_t i = 0; i < value->u.tab.size; i++) {
                lua_pushlstring(L, value->u.tab.key[i], (size_t)value->u.tab.len[i]);
                push(L, &value->u.tab.value[i]);
                lua_rawset(L, -3);
            }
            break;
        default:
            luaL_error(L, "(line %d) no setting is a date or a time", value->lineno);
    }
}

static int push_document(lua_State *L) {
    push(L, lua_touserdata(L, 1));
    return 1;
}

bool toml_push(Script *script, String source, char *error, size_t cap) {
    if (source.length > INT_MAX) {
        snprintf(error, cap, "too long");
        return false;
    }
    toml_result_t result = toml_parse(source.data, (int)source.length);
    bool          ok     = result.ok;
    if (ok) {
        lua_pushcfunction(script->L, push_document);
        lua_pushlightuserdata(script->L, &result.toptab);
        ok = script_call(script, 1, 1, CONVERT_BUDGET_MS, error, cap);
    } else {
        snprintf(error, cap, "%s", result.errmsg);
    }
    toml_free(result);
    return ok;
}
