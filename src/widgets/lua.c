#include "base/log.h"
#include "widgets/widget.h"

#include "lauxlib.h"

#include <stdio.h>
#include <string.h>

constexpr uint32_t UPDATE_BUDGET_MS = 50;

typedef struct {
    Widget *widget;
    char   *text;
    size_t  cap;
    size_t  length;
} Update;

static bool lua_init(Widget *widget, [[maybe_unused]] const WidgetHost *host, char *error, size_t cap) {
    if (widget->config->update == LUA_NOREF) {
        snprintf(error, cap, "%s: the widget needs an 'update' function", widget->type->name);
        return false;
    }
    return true;
}

// Pushes a text of the table on top of the stack, which keeps it. No text if there is none.
static String get_text(lua_State *L, const char *key) {
    lua_pushstring(L, key);
    int type = lua_rawget(L, -2);
    if (type == LUA_TNIL) {
        return (String){};
    }
    if (type != LUA_TSTRING && type != LUA_TNUMBER) {
        luaL_error(L, "'update' returned a '%s' that is not a text", key);
    }
    size_t      length;
    const char *text = lua_tolstring(L, -1, &length);
    return str_view(text, length);
}

static size_t find_status(lua_State *L, const WidgetType *type, String name) {
    for (size_t i = 0; i < type->statuses.count; i++) {
        if (StrEq(s(type->statuses.items[i].name), name)) {
            return i;
        }
    }
    return (size_t)luaL_error(L, "'update' returned the status '%s', which is not in 'statuses'", name.data);
}

static void copy_text(String from, char *to, size_t cap, size_t *length) {
    from    = str_clip(from, cap);
    *length = from.length;
    if (from.length > 0) {
        memcpy(to, from.data, from.length);
    }
}

// `update` returns a text, or { text = , extended = , status = , widest = , image = }. Runs inside a protected call.
static int call_update(lua_State *L) {
    Update *update  = lua_touserdata(L, 1);
    Widget *widget  = update->widget;
    bool    has_own = widget->config->settings > 0;
    String  text = {}, extended = {}, status = {}, widest = {}, image = widget->config->image;
    lua_rawgeti(L, LUA_REGISTRYINDEX, widget->config->update);
    if (has_own) {
        lua_rawgeti(L, LUA_REGISTRYINDEX, widget->config->settings);
    }
    lua_call(L, has_own ? 1 : 0, 1);
    int result = lua_gettop(L);
    if (lua_type(L, result) == LUA_TSTRING) {
        size_t      length;
        const char *data = lua_tolstring(L, result, &length);
        text             = str_view(data, length);
    } else if (lua_istable(L, result)) {
        String *const     TARGETS[] = { &text, &extended, &status, &widest };
        const char *const KEYS[]    = { "text", "extended", "status", "widest" };
        for (size_t i = 0; i < 4; i++) {
            lua_pushvalue(L, result);
            *TARGETS[i] = get_text(L, KEYS[i]); // Stays on the stack, and so do the texts
        }
        lua_pushvalue(L, result);
        String own = get_text(L, "image");
        image      = own.data != nullptr ? own : image;
        if (image.length > sizeof(widget->image_data) || !str_is_utf8(image)) {
            luaL_error(L, "'update' returned an 'image' that is too long or not valid UTF-8");
        }
    }
    if (widget->display == DISPLAY_EXTENDED && extended.data != nullptr) {
        text = extended;
    }
    widget->status = status.data != nullptr ? find_status(L, widget->type, status) : 0;
    widget_show_image(widget, image);
    copy_text(widest, widget->widest.data, sizeof(widget->widest.data), &widget->widest.length);
    copy_text(text, update->text, update->cap, &update->length);
    return 0;
}

static size_t lua_update(Widget *widget, const WidgetContext *context, char *text, size_t cap) {
    Script *script     = context->script;
    char    error[200] = {};
    Update  update     = { .widget = widget, .text = text, .cap = cap };
    lua_pushcfunction(script->L, call_update);
    lua_pushlightuserdata(script->L, &update);
    script->showing = true;
    bool ok         = script_call(script, 1, 0, UPDATE_BUDGET_MS, error, sizeof(error));
    script->showing = false;
    if (ok) {
        return update.length;
    }
    Output            out  = { .data = text, .cap = cap };
    const WidgetText *last = &widget->texts[0];
    output_text(&out, S("error: "));
    output_text(&out, s(error));
    if (!StrEq(str_view(text, out.length), str_view(last->data, last->length))) { // Once, not every second
        log_add(s(error));
    }
    return out.length;
}

const WidgetType WIDGET_LUA = {
    .name = "lua", .interval_ms = 1000, .needs_more = true, .init = lua_init, .update = lua_update
};
