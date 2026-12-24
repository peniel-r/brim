#include "panels/calendar.h"
#include "panels/panel.h"
#include "test.h"

#include <objbase.h>
#include <string.h>

constexpr size_t FIRST_DAY = 10; // Items before it: two arrows, the title and seven weekdays

static PanelView g_view;

static bool open(Panel *panel, String name) {
    PanelSource source;
    CHECK(panel_find(&(PanelList){}, name, &source) && source.config == nullptr);
    return panel_open(panel, &source, &(PanelHost){});
}

static bool day_is(size_t cell, const char *text, PanelRole role) {
    const PanelItem *item = &g_view.items[FIRST_DAY + cell];
    return strcmp(item->text, text) == 0 && item->role == role;
}

static void check_bounds(void) {
    for (size_t i = 0; i < g_view.count; i++) {
        const PanelItem *item = &g_view.items[i];
        CHECK(item->x >= 0 && item->y >= 0 && item->width > item->indent && item->height > 0);
        CHECK(item->x + item->width <= g_view.width && item->y + item->height <= g_view.height);
    }
}

static void test_calendar(void) {
    SYSTEMTIME today = { .wYear = 2026, .wMonth = 12, .wDay = 23 };
    g_view.count     = 0;
    calendar_build(&g_view, 2026, 12, &today, 0); // Starts on a Tuesday
    CHECK(g_view.count == FIRST_DAY + 42);
    CHECK(day_is(0, "30", PANEL_DIM) && day_is(1, "1", PANEL_TEXT) && day_is(23, "23", PANEL_ACCENT));
    CHECK(day_is(31, "31", PANEL_TEXT) && day_is(32, "1", PANEL_DIM));
    check_bounds();
    g_view.count = 0;
    calendar_build(&g_view, 2026, 12, &today, 6); // Weeks from Sunday
    CHECK(day_is(1, "30", PANEL_DIM) && day_is(2, "1", PANEL_TEXT) && day_is(24, "23", PANEL_ACCENT));
    g_view.count = 0;
    calendar_build(&g_view, 2028, 2, &today, 0); // A leap year; starts on a Tuesday
    CHECK(day_is(0, "31", PANEL_DIM) && day_is(29, "29", PANEL_TEXT) && day_is(30, "1", PANEL_DIM));
    g_view.count = 0;
    calendar_build(&g_view, 2100, 2, &today, 0); // Not a leap year; starts on a Monday
    CHECK(day_is(0, "1", PANEL_TEXT) && day_is(27, "28", PANEL_TEXT) && day_is(28, "1", PANEL_DIM));
}

static int find_action(const char *text) {
    for (size_t i = 0; i < g_view.count; i++) {
        if (strcmp(g_view.items[i].text, text) == 0) {
            return g_view.items[i].action;
        }
    }
    return 0;
}

static void test_calendar_moves(void) {
    Panel panel;
    char  title[64];
    CHECK(open(&panel, S("calendar")));
    panel_build(&panel, &g_view);
    memcpy(title, g_view.items[2].text, sizeof(title));
    int previous = g_view.items[0].action, next = g_view.items[1].action, now = g_view.items[2].action;
    for (int i = 0; i < 13; i++) {
        CHECK(panel_click(&panel, next, 0));
    }
    panel_build(&panel, &g_view);
    CHECK(strcmp(title, g_view.items[2].text) != 0);
    for (int i = 0; i < 13; i++) {
        CHECK(panel_click(&panel, previous, 0));
    }
    panel_build(&panel, &g_view);
    CHECK(strcmp(title, g_view.items[2].text) == 0);
    panel_scroll(&panel, 1000 * 12); // Stops at a limit
    panel_scroll(&panel, INT16_MAX);
    panel_build(&panel, &g_view);
    check_bounds();
    CHECK(panel_click(&panel, now, 0));
    panel_build(&panel, &g_view);
    CHECK(strcmp(title, g_view.items[2].text) == 0);
    panel_close(&panel);
}

// Never clicks twice, and never on Lock or Sleep: that would really happen
static void test_power(void) {
    Panel panel;
    CHECK(open(&panel, S("power")));
    panel_build(&panel, &g_view);
    check_bounds();
    int restart = find_action("Restart"), sign_out = find_action("Sign out");
    CHECK(find_action("Lock") != 0 && restart != 0 && sign_out != 0 && find_action("Restart now?") == 0);
    CHECK(panel_click(&panel, restart, 0)); // Only asks
    panel_build(&panel, &g_view);
    CHECK(find_action("Restart now?") == restart && find_action("Restart") == 0);
    CHECK(panel_click(&panel, sign_out, 0)); // Another row asks again
    panel_build(&panel, &g_view);
    CHECK(find_action("Restart") == restart && find_action("Sign out now?") == sign_out);
    CHECK(panel_click(&panel, 99, 0));
    panel_close(&panel);
}

static void test_volume(void) {
    Panel panel;
    CHECK(SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)));
    if (open(&panel, S("volume"))) { // Fails without an audio service
        panel_build(&panel, &g_view);
        CHECK(g_view.count == 1 || g_view.count == 3);
        check_bounds();
        panel_close(&panel);
    }
    panel_close(&panel);
    CoUninitialize();
}

static const PanelItem *find_graph(size_t skip) {
    for (size_t i = 0; i < g_view.count; i++) {
        if (g_view.items[i].role == PANEL_GRAPH && skip-- == 0) {
            return &g_view.items[i];
        }
    }
    return nullptr;
}

// Never clicks on the buttons: they open programs
static void test_usage(void) {
    static char *const NAMES[] = { "cpu", "memory", "network", "battery" };
    Panel              panel;
    for (size_t i = 0; i < 4; i++) {
        CHECK(open(&panel, s(NAMES[i])) && panel.interval_ms > 0);
        for (int round = 0; round < 3; round++) {
            panel_build(&panel, &g_view);
            check_bounds();
            CHECK(panel_item(&g_view, 1) != nullptr && panel_click(&panel, 99, 0));
            panel_tick(&panel);
        }
        panel_close(&panel);
    }

    // Goes on with what a widget has measured, at the same pace
    History     measured[HISTORY_SERIES] = {};
    PanelSource source;
    history_add(&measured[0], 5000, GetTickCount64() - 5000, 12);
    CHECK(panel_find(&(PanelList){}, S("memory"), &source));
    CHECK(panel_open(&panel, &source, &(PanelHost){ .history = measured }) && panel.interval_ms == 5000);
    measured[0] = (History){}; // It has a copy
    panel_build(&panel, &g_view);
    const PanelItem *graph = find_graph(0);
    CHECK(graph != nullptr && graph->graph->count == 2 && history_at(graph->graph, 0) == 12 && graph->level == 100);
    CHECK(strcmp(graph->label, "Memory use of the last 5 minutes") == 0);
    CHECK(strncmp(g_view.items[0].label, "Memory, ", 8) == 0 && strchr(g_view.items[0].label, '%') != nullptr);
    panel_close(&panel);

    measured[0] = measured[1] = (History){};
    history_add(&measured[0], 2000, GetTickCount64() - 2000, 50 * 1024);
    history_add(&measured[1], 2000, GetTickCount64() - 2000, 20);
    CHECK(panel_find(&(PanelList){}, S("network"), &source));
    CHECK(panel_open(&panel, &source, &(PanelHost){ .history = measured }));
    panel_build(&panel, &g_view);
    if (find_graph(0) != nullptr) { // Online: both have the same scale
        CHECK(find_graph(0)->level == 50 * 1024 && find_graph(1)->level == 50 * 1024);
    }
    panel_close(&panel);
}

static void test_moves(void) {
    g_view = (PanelView){};
    CHECK(panel_move(&g_view, 0, PANEL_NEXT) == 0);
    // 1 2
    // -        does not react
    // 3 4
    static const struct {
        float x, y;
        int   action;
    } PLACES[] = { { 0, 0, 1 }, { 50, 0, 2 }, { 0, 30, 0 }, { 0, 60, 3 }, { 50, 60, 4 } };
    for (size_t i = 0; i < 5; i++) {
        panel_add(
            &g_view,
            (PanelItem){ .x = PLACES[i].x, .y = PLACES[i].y, .width = 50, .height = 30, .action = PLACES[i].action },
            S(""));
    }
    CHECK(panel_move(&g_view, 0, PANEL_NEXT) == 1 && panel_move(&g_view, 0, PANEL_PREVIOUS) == 4);
    CHECK(panel_move(&g_view, 2, PANEL_NEXT) == 3 && panel_move(&g_view, 3, PANEL_PREVIOUS) == 2);
    CHECK(panel_move(&g_view, 4, PANEL_NEXT) == 1 && panel_move(&g_view, 1, PANEL_PREVIOUS) == 4);
    CHECK(panel_move(&g_view, 1, PANEL_DOWN) == 3 && panel_move(&g_view, 4, PANEL_UP) == 2);
    CHECK(panel_move(&g_view, 3, PANEL_RIGHT) == 4 && panel_move(&g_view, 4, PANEL_LEFT) == 3);
    CHECK(panel_move(&g_view, 1, PANEL_UP) == 1 && panel_move(&g_view, 2, PANEL_RIGHT) == 2);
    CHECK(panel_item(&g_view, 3)->y == 60 && panel_item(&g_view, 0) == nullptr && panel_item(&g_view, 9) == nullptr);
}

typedef struct {
    Arena *arena;
    Script script;
    Config config;
    Panel  panel;
} LuaFixture;

static bool is_spoken(size_t index, const char *expected) {
    char text[64];
    return panel_describe(&g_view, index, text, sizeof(text)) && strcmp(text, expected) == 0;
}

static size_t count_spoken(void) {
    char   text[64];
    size_t count = 0;
    for (size_t i = 0; i < g_view.count; i++) {
        count += panel_describe(&g_view, i, text, sizeof(text));
    }
    return count;
}

static void test_describe(void) {
    Panel panel;
    CHECK(open(&panel, S("power")));
    panel_build(&panel, &g_view);
    CHECK(is_spoken(0, "Lock") && count_spoken() == 5); // Not the icons
    panel_close(&panel);

    SYSTEMTIME today = { .wYear = 2026, .wMonth = 12, .wDay = 23 };
    g_view.count     = 0;
    calendar_build(&g_view, 2026, 12, &today, 0);
    CHECK(is_spoken(0, "Previous month") && is_spoken(1, "Next month") && count_spoken() == g_view.count);
    CHECK(strstr(g_view.items[FIRST_DAY].label, "30") != nullptr && // November 30
          strstr(g_view.items[FIRST_DAY + 23].label, "2026") != nullptr);
}

static float seven_each(String text, bool icon) {
    return (icon ? 14.0f : 7.0f) * (float)text.length;
}

// `panel` is what the configuration says about the panel "p"
static void open_lua(LuaFixture *f, const char *panel) {
    char        source[2048], error[256] = {};
    PanelSource found;
    int         n =
        snprintf(source, sizeof(source), "return { colors = { sea = '#80445566' }, panels = { p = { %s } } }", panel);
    f->arena = arena_create(1024);
    CHECK(script_open(&f->script, 4 * 1024 * 1024));
    if (!config_load(&f->config, &f->script, f->arena, &(ConfigInput){ .source = str_view(source, (size_t)n) }, error,
                     sizeof(error))) {
        fprintf(stderr, "%s\n", error);
        exit(1);
    }
    CHECK(panel_find(&f->config.panels, S("p"), &found) && found.type == &PANEL_LUA);
    CHECK(panel_open(&f->panel, &found, &(PanelHost){ .script = &f->script, .measure = seven_each }));
    panel_build(&f->panel, &g_view);
}

static void close_lua(LuaFixture *f) {
    panel_close(&f->panel);
    CHECK(lua_gettop(f->script.L) == 0);
    script_close(&f->script);
    CHECK(f->script.used == 0);
    ArenaFree(f->arena);
}

static const PanelItem *find_text(const char *text) {
    for (size_t i = 0; i < g_view.count; i++) {
        if (strcmp(g_view.items[i].text, text) == 0) {
            return &g_view.items[i];
        }
    }
    return nullptr;
}

static void test_lua_describe(void) {
    static LuaFixture f;
    open_lua(&f, "width = 200, build = function() return {"
                 "  { icon = 'i', text = 'two\\nlines', on_click = print },"
                 "  { icon = 'i', label = 'Settings', on_click = print },"
                 "  { slider = 0.5, label = 'Brightness', on_change = print },"
                 "  { icon = 'i', label = 'Sunny' }, { icon = 'i' }, { text = 'plain' },"
                 "  { label = 'Group', { text = 'a' }, { text = 'b' } } } end");
    static const char *const EXPECTED[] = { "two lines", "Settings", "Brightness", "Sunny", "Group", "plain" };
    CHECK(count_spoken() == 6);
    for (size_t i = 0; i < 6; i++) {
        bool found = false;
        for (size_t k = 0; k < g_view.count; k++) {
            found = found || is_spoken(k, EXPECTED[i]);
        }
        CHECK(found);
    }
    close_lua(&f);
}

static void test_lua(void) {
    static LuaFixture f;
    open_lua(
        &f,
        "width = 200, interval = 2, build = function()"
        " return { gap = 4,"
        "  { text = 'Title', style = 'dim', align = 'center' },"
        "  { row = true, gap = 10, { icon = 'i', text = 'One', on_click = function() count = (count or 0) + 1 end },"
        "    { width = 'grow' }, { text = 'Two', foreground = '#102030' } },"
        "  { slider = level or 0.25, on_change = function(v) level = v end },"
        "  { text = tostring(count) .. ' ' .. tostring(level), background = 'sea' },"
        "  { text = 'close', style = 'accent', on_click = function() return false end },"
        "  { text = '\\nseveral words that do not fit in one line\\n\\nend' } } end");
    CHECK(f.config.panels.items[0].interval_ms == 2000 && g_view.width == 200 && g_view.height > 200);
    check_bounds();
    const PanelItem *title = find_text("Title"), *one = find_text("One"), *two = find_text("Two");
    CHECK(title != nullptr && one != nullptr && two != nullptr && find_text("i")->icon && !one->icon);
    CHECK(title->role == PANEL_DIM && title->x + title->width / 2 == 100);
    CHECK(one->y == two->y && one->y > title->y && two->foreground == 0xFF102030);
    CHECK(two->x + two->width - 1 == 200 - PANEL_PADDING); // Pushed to the right
    const PanelItem *button = panel_item(&g_view, 1), *slider = panel_item(&g_view, 2);
    CHECK(button != nullptr && button->x <= find_text("i")->x && button->x + button->width >= one->x + one->width);
    CHECK(slider != nullptr && slider->role == PANEL_SLIDER && slider->level == 0.25f && slider->width == 180);
    CHECK(find_text("nil nil") != nullptr && find_text("several words that do") != nullptr);
    CHECK(find_text("not fit in one line") != nullptr &&
          find_text("end")->y > find_text("not fit in one line")->y + 30);

    CHECK(panel_click(&f.panel, 1, 0.7f) && panel_click(&f.panel, 1, 0) && panel_click(&f.panel, 2, 0.5f));
    CHECK(panel_click(&f.panel, 99, 0) && panel_click(&f.panel, -1, 0) && panel_click(&f.panel, 0, 0));
    panel_build(&f.panel, &g_view);
    CHECK(find_text("2 0.5") != nullptr && panel_item(&g_view, 2)->level == 0.5f);
    CHECK(find_text("close")->role == PANEL_ON_ACCENT && panel_item(&g_view, 3)->role == PANEL_ACCENT);
    CHECK(!panel_click(&f.panel, 3, 0));
    size_t used = 0;
    for (int i = 0; i < 300; i++) { // Building again and again must not collect anything
        panel_build(&f.panel, &g_view);
        CHECK(find_text("2 0.5") != nullptr);
        if (i % 100 == 99) {
            lua_gc(f.script.L, LUA_GCCOLLECT);
            CHECK(used == 0 || f.script.used <= used);
            used = f.script.used;
        }
    }
    close_lua(&f);

    open_lua(&f, "build = function() return { { text = 'abcdefghij' }, { width = 30, height = 40 } } end");
    CHECK(g_view.width == 70 + 2 * PANEL_PADDING && g_view.height == 20 + 40 + 2 * PANEL_PADDING); // Fits its content
    close_lua(&f);
    open_lua(&f, "build = function() return {} end");
    CHECK(g_view.width > 0 && g_view.height > 0);
    close_lua(&f);
}

static bool g_mistake_found;

static void mistake(const char *build, const char *reason) {
    static LuaFixture f;
    char              panel[1024], shown[1024] = {};
    snprintf(panel, sizeof(panel), "build = function() %s end", build);
    open_lua(&f, panel);
    for (size_t i = 0; i < g_view.count; i++) { // The message is wrapped
        strcat(shown, g_view.items[i].text);
        strcat(shown, i > 0 ? " " : "");
    }
    g_mistake_found = strstr(shown, reason) != nullptr;
    if (!g_mistake_found) {
        fprintf(stderr, "expected '%s' in: %s (from %s; %zu items, %.0f x %.0f)\n", reason, shown, build, g_view.count,
                (double)g_view.width, (double)g_view.height);
    }
    CHECK(g_mistake_found);
    check_bounds();
    CHECK(panel_click(&f.panel, 1, 0)); // Must do nothing
    close_lua(&f);
}

static void test_lua_mistakes(void) {
    mistake("return 5", "must be a table");
    mistake("error('broken')", "broken");
    mistake("while true do end", "took too long");
    mistake("return { { txt = 'a' } }", "unknown setting 'items[1].txt'");
    mistake("return { { text = 5 } }", "must be a string");
    mistake("return { 'a' }", "'items[1]' must be a table");
    mistake("return { { slider = 2 } }", "must be between");
    mistake("return { { slider = 0/0 } }", "must be between");
    mistake("return { { width = 'wide' } }", "must be a number");
    mistake("return { { style = 'bold' } }", "cannot be");
    mistake("return { { text = 'a', { text = 'b' } } }", "both content");
    mistake("return { { text = '\\xff' } }", "not valid UTF-8");
    mistake("local t = {}; t[1] = t; return t", "nested too deeply");
    mistake("local t = {}; for i = 1, 1000 do t[i] = { text = 'a' .. i } end; return t", "too much");
    mistake("return { width = 100, { text = string.rep('a ', 3000) } }", "too much");
    mistake("return { { height = 1000 }, { height = 1000 }, { height = 1000 } }", "too much");
    mistake("return setmetatable({ {} }, { __index = function() error('asked') end, __len = function() return 1e9 end "
            "}), nothing()",
            "nothing");
    // A click that fails shows why
    static LuaFixture f;
    open_lua(&f, "build = function() return { { text = 'a', on_click = function() error('oops') end } } end");
    CHECK(panel_click(&f.panel, 1, 0));
    panel_build(&f.panel, &g_view);
    CHECK(g_view.count > 1 && strstr(g_view.items[1].text, "oops") != nullptr);
    close_lua(&f);
}

// Whatever a function returns must be shown or refused, never crash
static void test_lua_damaged(void) {
    static LuaFixture f;
    open_lua(
        &f,
        "width = 150, build = function()"
        " seed = ((seed or 7) * 1103515 + 12345) % 2147483648"
        " local function r(n) seed = (seed * 1103515 + 12345) % 2147483648; return seed // 65536 % n end"
        " local words = { 'a', 'long words here', '\\n', ' ', '', '\\n\\n x', '\u20ac\u20ac', ('w'):rep(300) }"
        " local function item(d)"
        "  local t = {}"
        "  if r(3) == 0 then t.width = r(2) == 0 and 'grow' or r(400) + 1 end"
        "  if r(4) == 0 then t.height = r(2) == 0 and 'fit' or r(90) + 1 end"
        "  if r(4) == 0 then t.padding = r(50) end"
        "  if r(3) == 0 then t.on_click = function() end end"
        "  t.align = ({ 'left', 'center', 'right' })[r(3) + 1]"
        "  if d < 5 and r(2) == 0 then t.row = r(2) == 0; t.gap = r(50); for i = 1, r(5) do t[i] = item(d + 1) end end"
        "  if #t == 0 then t.text = words[r(8) + 1]; if r(3) == 0 then t.icon = words[r(8) + 1] end end"
        "  return t"
        " end"
        " return { item(0), item(0), item(0) } end");
    for (int i = 0; i < 3000; i++) {
        panel_build(&f.panel, &g_view);
        CHECK(g_view.count > 0 && g_view.count <= PANEL_MAX_ITEMS && g_view.width > 0 && g_view.height > 0);
        CHECK(strstr(g_view.items[1 % g_view.count].text, "brim.lua") == nullptr);
        panel_click(&f.panel, 1, 0);
    }
    close_lua(&f);
}

void test_panels(void) {
    PanelSource source;
    CHECK(!panel_find(&(PanelList){}, S("calender"), &source) && !panel_find(&(PanelList){}, S(""), &source));
    test_moves();
    test_describe();
    test_lua_describe();
    test_lua();
    test_lua_mistakes();
    test_lua_damaged();
    test_calendar();
    test_calendar_moves();
    test_power();
    test_volume();
    test_usage();
    g_view.count = PANEL_MAX_ITEMS - 1;
    char long_text[200];
    memset(long_text, 'x', sizeof(long_text));
    panel_add(&g_view, (PanelItem){}, str_view(long_text, sizeof(long_text)));
    panel_add(&g_view, (PanelItem){}, S("too many"));
    CHECK(g_view.count == PANEL_MAX_ITEMS && strlen(g_view.items[PANEL_MAX_ITEMS - 1].text) == 127);
}
