#include "widgets/widget.h"

#include "lauxlib.h"

#include <stdio.h>
#include <string.h>

constexpr uint32_t UPDATE_BUDGET_MS = 50;

static bool lua_init(Widget *widget, [[maybe_unused]] const WidgetHost *host, char *error, size_t cap) {
    if (widget->config->update == LUA_NOREF) {
        snprintf(error, cap, "lua: the widget needs an 'update' function");
        return false;
    }
    return true;
}

static size_t lua_update(Widget *widget, const WidgetContext *context, char *text, size_t cap) {
    Script    *script     = context->script;
    lua_State *L          = script->L;
    char       error[128] = {};
    lua_rawgeti(L, LUA_REGISTRYINDEX, widget->config->update);
    if (!script_call(script, 0, 1, UPDATE_BUDGET_MS, error, sizeof(error))) {
        int n = snprintf(text, cap, "error: %s", error);
        return n > 0 ? str_clip(str_view(text, (size_t)n), cap - 1).length : 0;
    }
    size_t      len    = 0;
    const char *result = lua_type(L, -1) == LUA_TSTRING ? lua_tolstring(L, -1, &len) : nullptr;
    if (result != nullptr) {
        len = str_clip(str_view(result, len), cap).length;
        memcpy(text, result, len);
    }
    lua_pop(L, 1);
    return len;
}

const WidgetType WIDGET_LUA = { .name = "lua", .interval_ms = 1000, .init = lua_init, .update = lua_update };
