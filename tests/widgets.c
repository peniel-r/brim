#include "test.h"
#include "widgets/widget.h"

#include "lauxlib.h"

#include <string.h>

static Script g_script;

static int lua_function(const char *source) {
    CHECK(luaL_dostring(g_script.L, source) == LUA_OK);
    return luaL_ref(g_script.L, LUA_REGISTRYINDEX);
}

static String text_of(const Widget *widget) {
    return str_view(widget->text, widget->length);
}

void test_widgets(void) {
    char   error[256] = {};
    Widget widget;
    CHECK(script_open(&g_script, 4 * 1024 * 1024));

    WidgetConfig unknown = { .type = S("nope"), .update = LUA_NOREF };
    CHECK(!widget_init(&widget, &unknown, error, sizeof(error)) && strstr(error, "nope") != nullptr);

    WidgetConfig clock = { .type = S("clock"), .format = S("fixed"), .update = LUA_NOREF };
    CHECK(widget_init(&widget, &clock, error, sizeof(error)) && widget.interval_ms == 60000);
    CHECK(widget_tick(&widget, &g_script, 90'000) && StrEq(text_of(&widget), S("fixed")));
    CHECK(widget.due_ms == 120'000); // On the minute
    CHECK(!widget_tick(&widget, &g_script, 119'999) && widget.due_ms == 120'000);
    CHECK(!widget_tick(&widget, &g_script, 120'000) && widget.due_ms == 180'000); // Due, but nothing changed
    CHECK(!widget_tick(&widget, &g_script, 5'000) && widget.due_ms == 60'000);    // The clock was set back

    clock.format = S("%H:%M:%S");
    CHECK(widget_init(&widget, &clock, error, sizeof(error)) && widget.interval_ms == 1000);
    clock.format = S("%Q");
    CHECK(!widget_init(&widget, &clock, error, sizeof(error)) && strstr(error, "%Q") != nullptr);

    WidgetConfig cpu = { .type = S("cpu"), .update = LUA_NOREF };
    CHECK(widget_init(&widget, &cpu, error, sizeof(error)) && widget_tick(&widget, &g_script, 1));
    CHECK(widget.length >= 6 && memcmp(widget.text, "CPU ", 4) == 0 && widget.text[widget.length - 1] == '%');

    WidgetConfig lua = { .type = S("lua"), .update = LUA_NOREF };
    CHECK(!widget_init(&widget, &lua, error, sizeof(error)));
    lua.update = lua_function("local n = 0; return function() n = n + 1; return 'n' .. n end");
    CHECK(widget_init(&widget, &lua, error, sizeof(error)));
    CHECK(widget_tick(&widget, &g_script, 1000) && StrEq(text_of(&widget), S("n1")));
    CHECK(widget_tick(&widget, &g_script, 2000) && StrEq(text_of(&widget), S("n2")));

    lua.update = lua_function("return function() error('broken') end");
    CHECK(widget_init(&widget, &lua, error, sizeof(error)) && widget_tick(&widget, &g_script, 1));
    CHECK(memcmp(widget.text, "error: ", 7) == 0);

    lua.update = lua_function("return function() return ('\u00f1'):rep(1000) end"); // Cut between characters
    CHECK(widget_init(&widget, &lua, error, sizeof(error)) && widget_tick(&widget, &g_script, 1));
    CHECK(widget.length == WIDGET_TEXT_CAP && (unsigned char)widget.text[widget.length - 1] == 0xB1);

    lua.update = lua_function("return function() end");
    CHECK(widget_init(&widget, &lua, error, sizeof(error)) && !widget_tick(&widget, &g_script, 1));

    CHECK(lua_gettop(g_script.L) == 0);
    script_close(&g_script);
}
