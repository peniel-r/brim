#include "widgets/widget.h"

#include "lauxlib.h"

#include <stdio.h>
#include <string.h>

constexpr uint32_t UPDATE_BUDGET_MS = 50;

static bool lua_init(Widget *widget, char *error, size_t cap) {
    if (widget->config->update == LUA_NOREF) {
        snprintf(error, cap, "lua: the widget needs an 'update' function");
        return false;
    }
    return true;
}

// Shortens to `cap` bytes without splitting a UTF-8 character
static size_t clip_utf8(const char *text, size_t len, size_t cap) {
    if (len > cap) {
        len = cap;
        while (len > 0 && ((unsigned char)text[len] & 0xC0) == 0x80) {
            len--;
        }
    }
    return len;
}

static size_t lua_update(Widget *widget, Script *script, char *text, size_t cap) {
    lua_State *L          = script->L;
    char       error[128] = {};
    lua_rawgeti(L, LUA_REGISTRYINDEX, widget->config->update);
    if (!script_call(script, 0, 1, UPDATE_BUDGET_MS, error, sizeof(error))) {
        int n = snprintf(text, cap, "error: %s", error);
        return n > 0 ? clip_utf8(text, (size_t)n, cap - 1) : 0;
    }
    size_t      len    = 0;
    const char *result = lua_type(L, -1) == LUA_TSTRING ? lua_tolstring(L, -1, &len) : nullptr;
    if (result != nullptr) {
        len = clip_utf8(result, len, cap);
        memcpy(text, result, len);
    }
    lua_pop(L, 1);
    return len;
}

const WidgetType WIDGET_LUA = { .name = "lua", .interval_ms = 1000, .init = lua_init, .update = lua_update };
