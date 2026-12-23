#include "test.h"
#include "widgets/widget.h"
#include "widgets/wmstack.h"

#include "lauxlib.h"

#include <string.h>

static Script           g_script;
static const WidgetHost HOST = {};

static int lua_function(const char *source) {
    CHECK(luaL_dostring(g_script.L, source) == LUA_OK);
    return luaL_ref(g_script.L, LUA_REGISTRYINDEX);
}

static String text_of(const Widget *widget) {
    return str_view(widget->text, widget->length);
}

static bool describes(String state, String format, String expected) {
    char   text[64];
    size_t length = wmstack_describe(state, format, text, sizeof(text));
    return StrEq(str_view(text, length), expected);
}

static void test_wmstack(void) {
    // A real reply, with a second monitor added
    static const char STATE[] =
        "{\"floating\":false,\"fullscreen\":true,\"monitors\":[{\"device\":\"\\\\\\\\.\\\\DISPLAY1\",\"primary\":true,"
        "\"layout_id\":4,\"resized\":false,\"layout\":\"Uniwindow\",\"zones\":[{\"count\":2,\"active_index\":1,"
        "\"active\":\"Termica\",\"selected\":false}]},{\"device\":\"\\\\\\\\.\\\\DISPLAY2\",\"primary\":false,"
        "\"layout\":\"3-Column\",\"zones\":[{\"count\":1,\"active\":\"a \\\"b\\\"\",\"selected\":false},"
        "{\"count\":3,\"active\":\"Editor\",\"selected\":true},{\"count\":0,\"active\":\"\",\"selected\":false}]}]}";
    String state = str_view(STATE, sizeof(STATE) - 1);
    CHECK(describes(state, S("{layout} | {zones} | {title} | {mode}"), S("3-Column | ○ ●3 · | Editor | fullscreen")));
    CHECK(describes(state, S("{layout}{layout}{layout}{layout}{layout}{layout}{layout}{layout}{layout}"),
                    S("3-Column3-Column3-Column3-Column3-Column3-Column3-Column3-Column"))); // Shortened to fit

    // No selection: the primary monitor, and no title
    CHECK(describes(S("{\"monitors\":[{\"layout\":\"A\"},{\"layout\":\"B\",\"primary\":true}]}"), S("{layout}{title}"),
                    S("B")));
    CHECK(describes(S(""), S("x"), S("")) && describes(S("{\"ok\":false}"), S("x"), S("")));

    // Damaged replies must not crash
    uint32_t random = 99;
    for (int round = 0; round < 20000; round++) {
        char copy[sizeof(STATE)], text[64];
        memcpy(copy, STATE, sizeof(STATE));
        random                                    = random * 1664525 + 1013904223;
        copy[(random >> 8) % (sizeof(STATE) - 1)] = (char)(random >> 24);
        size_t length =
            wmstack_describe(str_view(copy, (random >> 4) % sizeof(STATE)), S("{zones}{title}"), text, sizeof(text));
        CHECK(length <= sizeof(text));
        wmstack_describe(str_view(copy, sizeof(STATE) - 1), S("{zones}{title}{layout}"), text, sizeof(text));
    }

    char         error[128] = {};
    Widget       widget;
    WidgetConfig config = { .type = S("wmstack"), .format = S("{layout} {nope}"), .update = LUA_NOREF };
    CHECK(!widget_init(&widget, &config, &HOST, error, sizeof(error)) && strstr(error, "{nope}") != nullptr);
    widget_destroy(&widget);
}

void test_widgets(void) {
    test_wmstack();
    char   error[256] = {};
    Widget widget;
    CHECK(script_open(&g_script, 4 * 1024 * 1024));

    WidgetConfig unknown = { .type = S("nope"), .update = LUA_NOREF };
    CHECK(!widget_init(&widget, &unknown, &HOST, error, sizeof(error)) && strstr(error, "nope") != nullptr);

    WidgetConfig clock = { .type = S("clock"), .format = S("fixed"), .update = LUA_NOREF };
    CHECK(widget_init(&widget, &clock, &HOST, error, sizeof(error)) && widget.interval_ms == 60000);
    CHECK(widget_tick(&widget, &g_script, 90'000) && StrEq(text_of(&widget), S("fixed")));
    CHECK(widget.due_ms == 120'000); // On the minute
    CHECK(!widget_tick(&widget, &g_script, 119'999) && widget.due_ms == 120'000);
    CHECK(!widget_tick(&widget, &g_script, 120'000) && widget.due_ms == 180'000); // Due, but nothing changed
    CHECK(!widget_tick(&widget, &g_script, 5'000) && widget.due_ms == 60'000);    // The clock was set back

    clock.format = S("%H:%M:%S");
    CHECK(widget_init(&widget, &clock, &HOST, error, sizeof(error)) && widget.interval_ms == 1000);
    clock.format = S("%Q");
    CHECK(!widget_init(&widget, &clock, &HOST, error, sizeof(error)) && strstr(error, "%Q") != nullptr);

    WidgetConfig cpu = { .type = S("cpu"), .update = LUA_NOREF };
    CHECK(widget_init(&widget, &cpu, &HOST, error, sizeof(error)) && widget_tick(&widget, &g_script, 1));
    CHECK(widget.length >= 6 && memcmp(widget.text, "CPU ", 4) == 0 && widget.text[widget.length - 1] == '%');

    WidgetConfig lua = { .type = S("lua"), .update = LUA_NOREF };
    CHECK(!widget_init(&widget, &lua, &HOST, error, sizeof(error)));
    lua.update = lua_function("local n = 0; return function() n = n + 1; return 'n' .. n end");
    CHECK(widget_init(&widget, &lua, &HOST, error, sizeof(error)));
    CHECK(widget_tick(&widget, &g_script, 1000) && StrEq(text_of(&widget), S("n1")));
    CHECK(widget_tick(&widget, &g_script, 2000) && StrEq(text_of(&widget), S("n2")));

    lua.update = lua_function("return function() error('broken') end");
    CHECK(widget_init(&widget, &lua, &HOST, error, sizeof(error)) && widget_tick(&widget, &g_script, 1));
    CHECK(memcmp(widget.text, "error: ", 7) == 0);

    lua.update = lua_function("return function() return ('\u00f1'):rep(1000) end"); // Cut between characters
    CHECK(widget_init(&widget, &lua, &HOST, error, sizeof(error)) && widget_tick(&widget, &g_script, 1));
    CHECK(widget.length == WIDGET_TEXT_CAP && (unsigned char)widget.text[widget.length - 1] == 0xB1);

    lua.update = lua_function("return function() end");
    CHECK(widget_init(&widget, &lua, &HOST, error, sizeof(error)) && !widget_tick(&widget, &g_script, 1));

    CHECK(lua_gettop(g_script.L) == 0);
    script_close(&g_script);
}
