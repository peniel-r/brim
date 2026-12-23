#include "script/script.h"

#include "lauxlib.h"
#include "lualib.h"

#include <stdio.h>
#include <stdlib.h>
#include <windows.h>

constexpr int WATCHDOG_INSTRUCTIONS = 10000;

static void *capped_alloc(void *context, void *ptr, size_t old_size, size_t new_size) {
    Script *script = context;
    if (ptr == nullptr) {
        old_size = 0; // Lua passes the kind of object here
    }
    if (new_size == 0) {
        script->used -= old_size;
        free(ptr);
        return nullptr;
    }
    if (new_size > old_size && new_size - old_size > script->limit - script->used) {
        return nullptr;
    }
    void *result = realloc(ptr, new_size);
    if (result != nullptr) {
        script->used += new_size - old_size; // Wraps correctly when shrinking
    }
    return result;
}

static void watchdog(lua_State *L, [[maybe_unused]] lua_Debug *info) {
    void *context = nullptr;
    lua_getallocf(L, &context);
    if (GetTickCount64() >= ((Script *)context)->deadline) {
        luaL_error(L, "took too long");
    }
}

static void take_error(lua_State *L, char *error, size_t cap) {
    const char *message = lua_tostring(L, -1);
    snprintf(error, cap, "%s", message != nullptr ? message : "unknown Lua error");
    lua_pop(L, 1);
}

static int open_libraries(lua_State *L) {
    luaL_openlibs(L);
    return 0;
}

bool script_open(Script *script, size_t memory_limit) {
    *script   = (Script){ .limit = memory_limit };
    script->L = lua_newstate(capped_alloc, script);
    if (script->L == nullptr) {
        return false;
    }
    char error[1];
    lua_pushcfunction(script->L, open_libraries);
    if (!script_call(script, 0, 0, 1000, error, sizeof(error))) {
        script_close(script);
        return false;
    }
    return true;
}

void script_close(Script *script) {
    if (script->L != nullptr) {
        lua_close(script->L);
        script->L = nullptr;
    }
}

bool script_load(Script *script, String source, const char *name, char *error, size_t cap) {
    // Text only: precompiled chunks can crash Lua
    if (luaL_loadbufferx(script->L, source.data, source.length, name, "t") != LUA_OK) {
        take_error(script->L, error, cap);
        return false;
    }
    return true;
}

bool script_call(Script *script, int args, int results, uint32_t budget_ms, char *error, size_t cap) {
    script->deadline = GetTickCount64() + budget_ms;
    lua_sethook(script->L, watchdog, LUA_MASKCOUNT, WATCHDOG_INSTRUCTIONS);
    int status = lua_pcall(script->L, args, results, 0);
    lua_sethook(script->L, nullptr, 0, 0);
    if (status != LUA_OK) {
        take_error(script->L, error, cap);
        return false;
    }
    return true;
}
