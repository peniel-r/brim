#include "script/script.h"

#include "platform/launch.h"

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
        lua_sethook(L, watchdog, LUA_MASKCOUNT, 1); // Again at once, or a loop around pcall would go on
        luaL_error(L, "took too long");
    }
}

static void take_error(lua_State *L, char *error, size_t cap) {
    const char *message = lua_tostring(L, -1);
    snprintf(error, cap, "%s", message != nullptr ? message : "unknown Lua error");
    lua_pop(L, 1);
}

static int run(lua_State *L) {
    size_t      target_length = 0, arguments_length = 0;
    const char *target    = luaL_checklstring(L, 1, &target_length);
    const char *arguments = luaL_optlstring(L, 2, "", &arguments_length);
    if (!launch(str_view(target, target_length), str_view(arguments, arguments_length))) {
        return luaL_error(L, "brim.run: the text is empty or too long");
    }
    return 0;
}

// Sets a field of the table on top of the stack to nil
static void remove_field(lua_State *L, const char *name) {
    lua_pushnil(L);
    lua_setfield(L, -2, name);
}

// The time limit cannot stop a wait in C
static int refuse_wait(lua_State *L) {
    return luaL_error(L, "%s would hold up the bar; use brim.exec, or brim.run", lua_tostring(L, lua_upvalueindex(1)));
}

static void replace_wait(lua_State *L, const char *library, const char *name) {
    lua_getglobal(L, library);
    lua_pushfstring(L, "%s.%s", library, name);
    lua_pushcclosure(L, refuse_wait, 1);
    lua_setfield(L, -2, name);
    lua_pop(L, 1);
}

// What would end Brim, load machine code or lift the time limit
static void remove_dangers(lua_State *L) {
    lua_getglobal(L, LUA_OSLIBNAME);
    remove_field(L, "exit");
    lua_getglobal(L, LUA_DBLIBNAME);
    remove_field(L, "sethook");
    lua_getglobal(L, LUA_LOADLIBNAME);
    remove_field(L, "loadlib");
    remove_field(L, "cpath");
    lua_getfield(L, -1, "searchers"); // `require` asks them in turn; the last two look for DLLs
    for (lua_Integer i = luaL_len(L, -1); i > 2; i--) {
        lua_pushnil(L);
        lua_rawseti(L, -2, i);
    }
    lua_pop(L, 4);
    replace_wait(L, LUA_OSLIBNAME, "execute");
    replace_wait(L, LUA_IOLIBNAME, "popen");
}

static int open_libraries(lua_State *L) {
    luaL_openlibs(L);
    remove_dangers(L);
    lua_newtable(L);
    lua_pushcfunction(L, run);
    lua_setfield(L, -2, "run");
    lua_getfield(L, LUA_REGISTRYINDEX, LUA_LOADED_TABLE);
    lua_pushvalue(L, -2);
    lua_setfield(L, -2, "brim"); // For require("brim")
    lua_pop(L, 1);
    lua_setglobal(L, "brim");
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
