#include "test.h"
#include "widgets/battery.h"
#include "widgets/widget.h"
#include "widgets/wmstack.h"

#include "lauxlib.h"

#include <objbase.h>
#include <string.h>

static Script           g_script;
static const WidgetHost HOST = {};

static int lua_function(const char *source) {
    CHECK(luaL_dostring(g_script.L, source) == LUA_OK);
    return luaL_ref(g_script.L, LUA_REGISTRYINDEX);
}

static String text_of(const Widget *widget) {
    return str_view(widget->texts[0].data, widget->texts[0].length);
}

static bool tick(Widget *widget, uint64_t now_ms) {
    return widget_tick(widget, &g_script, nullptr, 0, now_ms) != 0;
}

static bool describes(String state, String monitor, String format, String expected) {
    char   text[64];
    size_t length = wmstack_describe(state, monitor, format, text, sizeof(text));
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
    String       state = str_view(STATE, sizeof(STATE) - 1);
    const String FIRST = S("\\\\.\\DISPLAY1"), SECOND = S("\\\\.\\DISPLAY2");
    const String ALL = S("{layout} | {zones} | {title} | {mode}");
    CHECK(describes(state, FIRST, ALL, S("Uniwindow | ○ 2  |  | "))); // The selected zone is on the other one
    CHECK(describes(state, SECOND, ALL, S("3-Column | ○   ● 3  ·  | Editor | fullscreen")));
    CHECK(describes(state, S("\\\\.\\DISPLAY3"), ALL, S(""))); // Not known to WMStack
    CHECK(describes(state, SECOND, S("{layout}{layout}{layout}{layout}{layout}{layout}{layout}{layout}{layout}"),
                    S("3-Column3-Column3-Column3-Column3-Column3-Column3-Column3-Column"))); // Shortened to fit

    CHECK(wmstack_layout(state, FIRST) == LAYOUT_UNIWINDOW);
    CHECK(wmstack_layout(state, SECOND) == LAYOUT_CUSTOM && wmstack_layout(S(""), FIRST) == LAYOUT_CUSTOM);
    CHECK(wmstack_layout(S("{\"monitors\":[{\"device\":\"a\",\"layout_id\":0}]}"), S("a")) == LAYOUT_SPLIT);
    CHECK(wmstack_layout(S("{\"monitors\":[{\"device\":\"a\",\"layout_id\":5}]}"), S("a")) == LAYOUT_CUSTOM);
    CHECK(wmstack_layout(S("{\"monitors\":[{\"device\":\"a\",\"layout_id\":-1}]}"), S("a")) == LAYOUT_CUSTOM);

    // Text: "3-Column ○   ● 3  · ". The marks take three, three and two bytes
    const String CLICK = S("{layout} {zones}");
    CHECK(wmstack_zone_at(state, SECOND, CLICK, 0) == 0 && wmstack_zone_at(state, SECOND, CLICK, 7) == 0);
    CHECK(wmstack_zone_at(state, SECOND, CLICK, 8) == 1 && wmstack_zone_at(state, SECOND, CLICK, 13) == 1);
    CHECK(wmstack_zone_at(state, SECOND, CLICK, 14) == 2 && wmstack_zone_at(state, SECOND, CLICK, 20) == 2);
    CHECK(wmstack_zone_at(state, SECOND, CLICK, 21) == 3 && wmstack_zone_at(state, SECOND, CLICK, 24) == 3 &&
          wmstack_zone_at(state, SECOND, CLICK, 50) == 0);
    CHECK(wmstack_zone_at(state, SECOND, S("{layout}"), 3) == 0 && wmstack_zone_at(S(""), SECOND, CLICK, 9) == 0);

    Arena *arena = arena_create(512);
    CHECK(StrEq(wmstack_select_request(arena, S(""), 2), S("{\"cmd\":\"select_zone\",\"arg\":\"2\"}\n")));
    CHECK(StrEq(wmstack_select_request(arena, SECOND, 3),
                S("{\"cmd\":\"select_zone\",\"arg\":\"\\\\\\\\.\\\\DISPLAY2:3\"}\n")));
    ArenaFree(arena);

    // Without a selected zone, the mode goes to the primary monitor
    String none = S("{\"floating\":true,\"monitors\":[{\"device\":\"A\"},{\"device\":\"B\",\"primary\":true}]}");
    CHECK(describes(none, S("A"), S("{mode}{title}"), S("")) && describes(none, S("B"), S("{mode}"), S("floating")));
    CHECK(describes(S(""), S(""), S("x"), S("")) && describes(S("{\"ok\":false}"), S(""), S("x"), S("")));
    // Damaged replies must not crash
    uint32_t random = 99;
    for (int round = 0; round < 20000; round++) {
        char copy[sizeof(STATE)], text[64];
        memcpy(copy, STATE, sizeof(STATE));
        random                                    = random * 1664525 + 1013904223;
        copy[(random >> 8) % (sizeof(STATE) - 1)] = (char)(random >> 24);
        size_t length = wmstack_describe(str_view(copy, (random >> 4) % sizeof(STATE)), SECOND, S("{zones}{title}"),
                                         text, sizeof(text));
        CHECK(length <= sizeof(text));
        wmstack_describe(str_view(copy, sizeof(STATE) - 1), SECOND, S("{zones}{title}{layout}"), text, sizeof(text));
    }

    char         error[128] = {};
    Widget       widget;
    WidgetConfig config = { .type = S("wmstack"), .format = S("{layout} {nope}"), .update = LUA_NOREF };
    CHECK(!widget_init(&widget, &config, &HOST, error, sizeof(error)) && strstr(error, "{nope}") != nullptr);
    widget_destroy(&widget);
    config = (WidgetConfig){ .type = S("wmstack"), .update = LUA_NOREF }; // The name of the layout only if asked for
    CHECK(widget_init(&widget, &config, &HOST, error, sizeof(error)) && !widget_shows_status(&widget));
    CHECK(StrEq(widget.format, S("{layout}  {zones}")));
    widget_destroy(&widget);
    config.display_styled = true;
    CHECK(widget_init(&widget, &config, &HOST, error, sizeof(error)) && widget_shows_status(&widget));
    CHECK(StrEq(widget.format, S("{zones}")) && !StrEq(widget_icon(&widget, LAYOUT_GRID), widget_icon(&widget, 0)));
    char spoken[32];
    widget.statuses[1] = LAYOUT_GRID; // Every monitor has its own
    CHECK(StrEq(str_view(spoken, widget_describe(&widget, 1, spoken, sizeof(spoken))), S("WMStack, grid")));
    CHECK(StrEq(str_view(spoken, widget_describe(&widget, 0, spoken, sizeof(spoken))), S("WMStack, split")));
    widget_destroy(&widget);
}

static bool battery_shows(BYTE line, BYTE flag, BYTE percent, DWORD seconds, String expected) {
    SYSTEM_POWER_STATUS status = {
        .ACLineStatus = line, .BatteryFlag = flag, .BatteryLifePercent = percent, .BatteryLifeTime = seconds
    };
    char   text[64];
    size_t length = battery_describe(&status, S("{percent}% {state} {time}"), text, sizeof(text));
    return StrEq(str_view(text, length), expected);
}

static void test_battery(void) {
    CHECK(battery_shows(0, 0, 57, 5400, S("57% on battery 1:30")));
    CHECK(battery_shows(1, 8, 80, (DWORD)-1, S("80% charging ")));
    CHECK(battery_shows(1, 0, 100, (DWORD)-1, S("100% plugged in ")));
    CHECK(battery_shows(1, 128, 255, (DWORD)-1, S(""))); // A desktop
    CHECK(battery_shows(255, 255, 255, (DWORD)-1, S("")));
}

static BatteryStatus status_at(BYTE percent, BYTE flag) {
    return battery_status(&(SYSTEM_POWER_STATUS){ .BatteryFlag = flag, .BatteryLifePercent = percent });
}

static void test_battery_status(void) {
    CHECK(status_at(0, 0) == BATTERY_EMPTY && status_at(10, 0) == BATTERY_EMPTY && status_at(11, 0) == BATTERY_LOW);
    CHECK(status_at(20, 0) == BATTERY_LOW && status_at(21, 0) == BATTERY_HALF && status_at(61, 0) == BATTERY_HIGH);
    CHECK(status_at(100, 0) == BATTERY_FULL && status_at(5, 8) == BATTERY_CHARGING);
}

static bool init_fails(const WidgetConfig *config, const char *reason) {
    char   error[128] = {};
    Widget widget;
    bool   failed = !widget_init(&widget, config, &HOST, error, sizeof(error));
    widget_destroy(&widget);
    return failed && strstr(error, reason) != nullptr;
}

static void test_displays(void) {
    char         error[128] = {}, spoken[64];
    Widget       widget;
    WidgetConfig config = { .type = S("memory"), .icon = S("i") };
    CHECK(widget_init(&widget, &config, &HOST, error, sizeof(error)) && !widget_shows_status(&widget));
    CHECK(StrEq(widget_icon(&widget, 1), S("i")) && widget_panel(&widget).length == 0 && !widget_reacts(&widget));

    config.display   = DISPLAY_EXTENDED;
    config.clickable = true;
    CHECK(widget_init(&widget, &config, &HOST, error, sizeof(error)) && tick(&widget, 1000));
    CHECK(widget_shows_status(&widget) && widget_reacts(&widget) && StrEq(widget_panel(&widget), S("memory")));
    CHECK(strstr(widget.format.data, "{total}") != nullptr && widget.history[0].count == 1);
    widget.status = 0;
    CHECK(StrEq(widget_icon(&widget, 0), S("memory.normal")) && !widget_alerts(&widget, widget.status)); // Not `icon`
    widget.status = 1;
    CHECK(widget_alerts(&widget, widget.status));

    static StatusIcon ICONS[] = { { .status = S("high"), .icon = S("h") } };
    config.display            = DISPLAY_TELLTALE;
    config.icons              = ICONS;
    config.icon_count         = 1;
    config.panel              = S("power"); // Wins over the type's own
    CHECK(widget_init(&widget, &config, &HOST, error, sizeof(error)) && tick(&widget, 1000));
    CHECK(StrEq(widget_icon(&widget, 1), S("h")) && StrEq(widget_icon(&widget, 0), S("memory.normal")));
    CHECK(StrEq(widget_panel(&widget), S("power")));
    size_t length = widget_describe(&widget, 0, spoken, sizeof(spoken)); // Says what is no longer to be read
    CHECK(length > 12 && memcmp(spoken, "Memory, RAM ", 12) == 0);

    config.icons = &(StatusIcon){ .status = S("hihg"), .icon = S("h") };
    CHECK(init_fails(&config, "'hihg'"));
    // Types without statuses show their `icon`, and need something to open
    config = (WidgetConfig){ .type = S("clock"), .display = DISPLAY_TELLTALE, .clickable = true };
    CHECK(init_fails(&config, "needs an 'icon'"));
    config.icon = S("i");
    CHECK(widget_init(&widget, &config, &HOST, error, sizeof(error)) && StrEq(widget_icon(&widget, 0), S("i")));
    CHECK(StrEq(widget_panel(&widget), S("calendar")) && !widget_alerts(&widget, widget.status));
    // From a style, the display is only used where it works, and a style for all may name unknown statuses
    config = (WidgetConfig){ .type = S("clock"), .display = DISPLAY_TELLTALE, .display_styled = true };
    CHECK(widget_init(&widget, &config, &HOST, error, sizeof(error)) && widget.display == DISPLAY_TEXT);
    StatusLook looks[] = { { .status = S("wifi"), .for_all = true }, { .status = S("high"), .foreground = 1 } };
    config             = (WidgetConfig){ .type = S("cpu"), .looks = looks, .look_count = 2 };
    CHECK(widget_init(&widget, &config, &HOST, error, sizeof(error)) && widget_look(&widget, widget.status) == nullptr);
    widget.status = 1;
    CHECK(widget_look(&widget, widget.status) == &looks[1] && !widget_shows_status(&widget));
    looks[0].for_all = false;
    CHECK(init_fails(&config, "'wifi' in 'styles' is not"));
    config = (WidgetConfig){ .type = S("button"), .icon = S("i"), .clickable = true };
    CHECK(init_fails(&config, "'clickable' needs"));
}

static int g_rate;

static void put_rate(Output *out, void *state) {
    output_format(out, "%d", *(int *)state);
}

static void test_format(void) {
    static const Field ITEMS[] = { { "{rate}", put_rate, nullptr }, { "{full}", put_rate, put_widest_percent } };
    FieldList          fields  = FIELDS(ITEMS);
    char               text[12];
    Output             out = { .data = text, .cap = sizeof(text) };
    g_rate                 = 42;
    format_write(&out, S("a {rate} {rate"), fields, &g_rate);
    CHECK(StrEq(str_view(text, out.length), S("a 42 {rate")));
    CHECK(format_unknown(S("{rate}"), fields).length == 0 && StrEq(format_unknown(S("x {rat} "), fields), S("{rat}")));
    CHECK(format_has(S("a{b}{rate}"), "{rate}") && !format_has(S("rate"), "{rate}"));
    out.length = 0;
    format_write(&out, S("{rate}{rate}{rate}{rate}{rate}{rate}{rate}"), fields, &g_rate); // Shortened to fit
    CHECK(out.length == sizeof(text));
    out.length = 0;
    CHECK(format_widest(&out, S("1 {rate} {full}%"), fields, &g_rate)); // Only the value itself is replaced
    CHECK(StrEq(str_view(text, out.length), S("1 42 888%")));
    out.length = 0;
    CHECK(!format_widest(&out, S("{rate}"), fields, &g_rate));
}

static void test_widest(void) {
    static const struct {
        char *type, *format, *widest;
    } CASES[] = { { "cpu", "", "CPU 888%" }, { "memory", "", "RAM 888%" }, { "keyboard", "", "" } }; // Has no values
    for (size_t i = 0; i < sizeof(CASES) / sizeof(CASES[0]); i++) {
        char         error[128] = {};
        Widget       widget;
        WidgetConfig config = { .type = s(CASES[i].type), .format = s(CASES[i].format), .update = LUA_NOREF };
        CHECK(widget_init(&widget, &config, &HOST, error, sizeof(error)));
        for (uint64_t now_ms = 1000; now_ms < 4000; now_ms += 1000) { // The same after every update
            widget_wake(&widget);
            tick(&widget, now_ms);
            CHECK(StrEq(str_view(widget.widest.data, widget.widest.length), s(CASES[i].widest)));
        }
        widget_destroy(&widget);
    }
}

// Uses this computer's own values, so it checks only their shape
static void test_system_widgets(void) {
    static const struct {
        char *type, *format;
    } CASES[] = {
        { "memory", "{percent}% {used}/{total}" }, { "network", "{name} {down} {up}" }, { "network", "" },
        { "volume", "{level} {percent}" },         { "battery", "{percent}" },          { "title", "{app}: {title}" },
        { "keyboard", "{code} {name}" },           { "media", "{state} {title}" },      { "cpu", "{percent}" }
    };
    CHECK(SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)));
    for (size_t i = 0; i < sizeof(CASES) / sizeof(CASES[0]); i++) {
        char         error[128] = {};
        Widget       widget;
        WidgetConfig config = { .type = s(CASES[i].type), .format = s(CASES[i].format), .update = LUA_NOREF };
        if (!widget_init(&widget, &config, &HOST, error, sizeof(error))) {
            CHECK(strcmp(CASES[i].type, "volume") == 0); // No audio service, as on some servers
            printf("SKIP volume: %s\n", error);
        } else {
            tick(&widget, 1000);
            widget_wake(&widget);
            tick(&widget, 1500);
            const WidgetType *type = widget.type;
            CHECK(type->statuses.count == 0 || widget.status < type->statuses.count);
            printf("     %s: " STR_FMT " %s\n", CASES[i].type, STR_ARG(text_of(&widget)),
                   type->statuses.count > 0 ? type->statuses.items[widget.status].name : "");
        }
        AudioState state;
        if (strcmp(CASES[i].type, "volume") == 0 && service_audio() != nullptr && audio_get(service_audio(), &state)) {
            audio_set(service_audio(), state); // The same values: nobody hears the test
            AudioState again;
            CHECK(audio_get(service_audio(), &again) && again.muted == state.muted);
            CHECK(again.level > state.level - 0.01f && again.level < state.level + 0.01f);
        }
        widget_destroy(&widget);
    }
    CoUninitialize();
}

// Closing must work at any moment, also while the thread is still starting
static void test_media_close(void) {
    static const DWORD WAITS[] = { 0, 1, 5, 20, 80, 300 };
    MediaState         state;
    for (size_t i = 0; i < sizeof(WAITS) / sizeof(WAITS[0]); i++) {
        Media *media = media_open(nullptr, 0, 0);
        CHECK(media != nullptr);
        Sleep(WAITS[i]);
        media_get(&state);
        media_close(media);
    }
    media_close(nullptr);
}

static void test_one_line(void) {
    CHECK(script_open(&g_script, 4 * 1024 * 1024));
    char         error[128] = {};
    Widget       widget;
    WidgetConfig config = { .type   = S("lua"),
                            .update = lua_function("return function() return 'a\\nb\\tc \u20ac' end") };
    CHECK(widget_init(&widget, &config, &HOST, error, sizeof(error)) && tick(&widget, 1000));
    CHECK(StrEq(text_of(&widget), S("a b c \u20ac")));
    script_close(&g_script);
}

static void test_button(void) {
    char         error[128] = {};
    Widget       widget;
    WidgetConfig config = { .type = S("button") };
    CHECK(!widget_init(&widget, &config, &HOST, error, sizeof(error)) && strstr(error, "button") != nullptr);
    config.icon = S("\uE7E8");
    CHECK(widget_init(&widget, &config, &HOST, error, sizeof(error)) && !widget_reacts(&widget));
    CHECK(!tick(&widget, 1000) && widget.type->always_shown);
    config.panel = S("power");
    CHECK(widget_reacts(&widget));
}

static void test_images(void) {
    CHECK(script_open(&g_script, 4 * 1024 * 1024));
    char         error[128] = {}, long_name[IMAGE_NAME_CAP + 1];
    Widget       widget;
    WidgetConfig config = { .type = S("button"), .image = S("a.svg"), .display = DISPLAY_TELLTALE };
    CHECK(widget_init(&widget, &config, &HOST, error, sizeof(error)));
    CHECK(widget.image_changed && StrEq(widget.image, S("a.svg")) && !tick(&widget, 1000));
    config.image = S("media:cover");
    CHECK(!widget_init(&widget, &config, &HOST, error, sizeof(error)) && strstr(error, "only for") != nullptr);
    config.image = S("tray:1:1");
    CHECK(!widget_init(&widget, &config, &HOST, error, sizeof(error)) && strstr(error, "tray:1:1") != nullptr);
    memset(long_name, 'x', sizeof(long_name));
    config.image = str_view(long_name, sizeof(long_name));
    CHECK(!widget_init(&widget, &config, &HOST, error, sizeof(error)) && strstr(error, "too long") != nullptr);

    // From `update`, or that of the widget itself
    config = (WidgetConfig){ .type   = S("lua"),
                             .image  = S("own.png"),
                             .update = lua_function("return function() return { text = 'a', image = pic } end") };
    CHECK(widget_init(&widget, &config, &HOST, error, sizeof(error)));
    widget.image_changed = false;
    CHECK(tick(&widget, 1000) && !widget.image_changed && StrEq(widget.image, S("own.png")));
    CHECK(luaL_dostring(g_script.L, "pic = 'b.png'") == LUA_OK);
    CHECK(!tick(&widget, 2000) && widget.image_changed && StrEq(widget.image, S("b.png"))); // The text is the same
    CHECK(luaL_dostring(g_script.L, "pic = ''") == LUA_OK);
    CHECK(!tick(&widget, 3000) && widget.image.length == 0);
    CHECK(luaL_dostring(g_script.L, "pic = ('x'):rep(600)") == LUA_OK);
    CHECK(tick(&widget, 4000) && strstr(widget.texts[0].data, "too long") != nullptr);
    script_close(&g_script);
}

static bool is_spoken(const Widget *widget, String expected) {
    char text[64];
    return StrEq(str_view(text, widget_describe(widget, 0, text, sizeof(text))), expected);
}

static void test_describe(void) {
    char         error[128] = {}, small[8];
    Widget       widget;
    WidgetConfig config = { .type = S("button"), .icon = S("\uE7E8") };
    CHECK(widget_init(&widget, &config, &HOST, error, sizeof(error)) && is_spoken(&widget, S("button")));
    config.panel = S("power");
    CHECK(is_spoken(&widget, S("power")));
    config.label = S("Off");
    CHECK(is_spoken(&widget, S("Off")));

    config = (WidgetConfig){ .type = S("clock"), .format = S("noon") };
    CHECK(widget_init(&widget, &config, &HOST, error, sizeof(error)) && tick(&widget, 1000));
    CHECK(is_spoken(&widget, S("noon")));
    config.icon = S("\uE121"); // Has to be said, because it is not read
    CHECK(is_spoken(&widget, S("Clock, noon")));
    config.label = S("Time");
    CHECK(is_spoken(&widget, S("Time, noon")) && widget_describe(&widget, 0, small, sizeof(small)) <= sizeof(small));
}

static void test_text(void) {
    char         error[128] = {};
    Widget       widget, next, other;
    WidgetConfig config = { .type = S("text"), .format = S("waiting") };
    CHECK(!widget_init(&widget, &config, &HOST, error, sizeof(error)) && strstr(error, "name") != nullptr);
    config.name = S("build");
    CHECK(widget_init(&widget, &config, &HOST, error, sizeof(error)));
    CHECK(tick(&widget, 1000) && StrEq(text_of(&widget), S("waiting")) && !tick(&widget, 1001));
    CHECK(widget_init(&next, &config, &HOST, error, sizeof(error)));
    widget_inherit(&next, &widget); // Nothing was set yet
    CHECK(tick(&next, 1000) && StrEq(text_of(&next), S("waiting")));
    CHECK(widget_set(&widget, S("passed \u2714")) && tick(&widget, 1002) &&
          StrEq(text_of(&widget), S("passed \u2714")));
    widget_inherit(&next, &widget);
    CHECK(tick(&next, 1003) && StrEq(text_of(&next), S("passed \u2714")));
    WidgetConfig renamed = config;
    renamed.name         = S("tests");
    CHECK(widget_init(&other, &renamed, &HOST, error, sizeof(error)));
    widget_inherit(&other, &widget);
    CHECK(tick(&other, 1000) && StrEq(text_of(&other), S("waiting")));
    char long_text[2 * WIDGET_TEXT_CAP];
    memset(long_text, 'x', sizeof(long_text));
    CHECK(widget_set(&widget, str_view(long_text, sizeof(long_text))) && tick(&widget, 1004));
    CHECK(text_of(&widget).length == WIDGET_TEXT_CAP);
    CHECK(widget_set(&widget, S("")) && tick(&widget, 1005) && text_of(&widget).length == 0);
    WidgetConfig cpu = { .type = S("cpu"), .name = S("build") };
    CHECK(widget_init(&other, &cpu, &HOST, error, sizeof(error)) && !widget_set(&other, S("x")));
}

static void test_notifications(void) {
    char         error[128] = {};
    Widget       widget;
    WidgetConfig config = { .type = S("notifications"), .format = S("{count} new"), .on_click = LUA_NOREF };
    CHECK(widget_init(&widget, &config, &HOST, error, sizeof(error)));
    Sleep(300); // For the thread to ask once
    tick(&widget, 1000);
    unsigned count = service_notifications();
    CHECK((count > 0) == (text_of(&widget).length > 0)); // Hidden without any
    printf("     notifications: %u\n", count);
    widget_destroy(&widget);
    for (int i = 0; i < 20; i++) { // Closing does not wait for the thread
        CHECK(widget_init(&widget, &config, &HOST, error, sizeof(error)));
        widget_destroy(&widget);
    }
}

static bool chooses(const TrayIcon *icons, size_t count, TrayShow show, size_t on_bar, bool more) {
    TrayStrip strip   = {};
    bool      changed = systray_choose(icons, count, show, &strip);
    CHECK(changed == (on_bar > 0 || more) && !systray_choose(icons, count, show, &strip)); // The same is no news
    return strip.count == on_bar && strip.more == more;
}

// Never makes a widget of this type: that would open the tray of this computer
static void test_systray(void) {
    static TrayIcon icons[40];
    TrayStrip       strip = {};
    for (uint32_t i = 0; i < 40; i++) {
        icons[i] = (TrayIcon){ .id = i + 1, .picture = i + 1, .pinned = i % 3 == 1 };
        snprintf(icons[i].name, TRAY_NAME_CAP, "icon %u", i + 1);
    }
    CHECK(chooses(icons, 5, SHOW_PINNED, 2, true) && chooses(icons, 5, SHOW_ALL, 5, false));
    CHECK(chooses(icons, 5, SHOW_NONE, 0, true) && chooses(icons + 1, 1, SHOW_PINNED, 1, false));
    CHECK(chooses(icons, 0, SHOW_ALL, 0, false) && chooses(icons, 0, SHOW_NONE, 0, false));
    CHECK(chooses(icons, 40, SHOW_ALL, TRAY_MAX_STRIP, true)); // The others are in the panel

    CHECK(systray_choose(icons, 5, SHOW_PINNED, &strip) && strip.icons[0].id == 2 && strip.icons[1].id == 5);
    icons[4].picture = 99;
    CHECK(systray_choose(icons, 5, SHOW_PINNED, &strip) && strip.icons[1].picture == 99);
    icons[4].name[0] = 'I';
    CHECK(systray_choose(icons, 5, SHOW_PINNED, &strip) && strip.icons[1].name[0] == 'I');
    icons[0].picture = 98; // Not on the bar
    CHECK(!systray_choose(icons, 5, SHOW_PINNED, &strip));

    char text[32];
    CHECK(StrEq(str_view(text, systray_names(&strip, text, sizeof(text))), S("icon 2, Icon 5")));
    CHECK(StrEq(str_view(text, systray_names(&strip, text, 9)), S("icon 2, I"))); // Shortened to fit
    systray_choose(icons, 5, SHOW_NONE, &strip);
    CHECK(StrEq(str_view(text, systray_names(&strip, text, sizeof(text))), S("Tray icons")));
    systray_choose(icons, 0, SHOW_NONE, &strip);
    CHECK(systray_names(&strip, text, sizeof(text)) == 0); // Hides the widget

    WidgetConfig config = {};
    Widget       widget = { .type = &WIDGET_SYSTRAY, .config = &config };
    CHECK(StrEq(widget_panel(&widget), S("systray")) && widget_reacts(&widget)); // Without `clickable`
}

static void test_mouse(void) {
    CHECK(script_open(&g_script, 4 * 1024 * 1024));
    char          error[256] = {};
    Widget        widget;
    WidgetContext context = { .script = &g_script };
    WidgetConfig  config  = { .type = S("lua"), .update = lua_function("return function() return seen end") };
    CHECK(widget_init(&widget, &config, &HOST, error, sizeof(error)) && !widget_reacts(&widget));
    widget_mouse(&widget, &context, &(MouseInput){ .action = MOUSE_LEFT }, error, sizeof(error)); // Nothing to do
    config.on_click  = lua_function("return function(button) seen = button end");
    config.on_scroll = lua_function("return function(steps) seen = 's' .. steps end");
    CHECK(widget_reacts(&widget) && !tick(&widget, 1000));
    widget_mouse(&widget, &context, &(MouseInput){ .action = MOUSE_RIGHT }, error, sizeof(error));
    CHECK(tick(&widget, 1001) && StrEq(text_of(&widget), S("right"))); // Due at once
    widget_mouse(&widget, &context, &(MouseInput){ .action = MOUSE_SCROLL, .steps = -2 }, error, sizeof(error));
    CHECK(tick(&widget, 1002) && StrEq(text_of(&widget), S("s-2")) && error[0] == '\0');
    config.on_click = lua_function("return function() error('oops') end");
    widget_mouse(&widget, &context, &(MouseInput){ .action = MOUSE_LEFT }, error, sizeof(error));
    CHECK(strstr(error, "oops") != nullptr && lua_gettop(g_script.L) == 0);
    script_close(&g_script);
}

static size_t echo_monitor(Widget *, const WidgetContext *context, char *text, size_t cap) {
    String name = str_clip(context->monitor, cap);
    memcpy(text, name.data, name.length);
    return name.length;
}

static void test_per_monitor(void) {
    static const WidgetType ECHO        = { .name = "echo", .per_monitor = true, .update = echo_monitor };
    Widget                  widget      = { .type = &ECHO, .interval_ms = 1000 };
    String                  monitors[3] = { S("one"), S("two"), S("three") };
    CHECK(widget_tick(&widget, &g_script, monitors, 2, 1000) == 0b11);
    CHECK(widget_tick(&widget, &g_script, monitors, 3, 1500) == 0); // Not due
    widget_wake(&widget);
    monitors[0] = S("new");
    CHECK(widget_tick(&widget, &g_script, monitors, 3, 1500) == 0b101);
    const WidgetText *second = &widget.texts[widget_text_index(&widget, 1)];
    CHECK(StrEq(str_view(second->data, second->length), S("two")));
}

void test_widgets(void) {
    test_per_monitor();
    test_format();
    test_widest();
    test_battery();
    test_battery_status();
    test_displays();
    test_system_widgets();
    test_media_close();
    test_one_line();
    test_button();
    test_images();
    test_describe();
    test_text();
    test_notifications();
    test_systray();
    test_mouse();
    test_wmstack();
    char   error[256] = {};
    Widget widget;
    CHECK(script_open(&g_script, 4 * 1024 * 1024));

    WidgetConfig unknown = { .type = S("nope"), .update = LUA_NOREF };
    CHECK(!widget_init(&widget, &unknown, &HOST, error, sizeof(error)) && strstr(error, "nope") != nullptr);

    WidgetConfig clock = { .type = S("clock"), .format = S("fixed"), .update = LUA_NOREF };
    CHECK(widget_init(&widget, &clock, &HOST, error, sizeof(error)) && widget.interval_ms == 60000);
    CHECK(tick(&widget, 90'000) && StrEq(text_of(&widget), S("fixed")));
    CHECK(widget.due_ms == 120'000); // On the minute
    CHECK(!tick(&widget, 119'999) && widget.due_ms == 120'000);
    CHECK(!tick(&widget, 120'000) && widget.due_ms == 180'000); // Due, but nothing changed
    CHECK(!tick(&widget, 5'000) && widget.due_ms == 60'000);    // The clock was set back

    clock.format = S("%H:%M:%S");
    CHECK(widget_init(&widget, &clock, &HOST, error, sizeof(error)) && widget.interval_ms == 1000);
    clock.format = S("%Q");
    CHECK(!widget_init(&widget, &clock, &HOST, error, sizeof(error)) && strstr(error, "%Q") != nullptr);

    WidgetConfig cpu = { .type = S("cpu"), .update = LUA_NOREF };
    CHECK(widget_init(&widget, &cpu, &HOST, error, sizeof(error)) && tick(&widget, 1));
    CHECK(text_of(&widget).length >= 6 && memcmp(text_of(&widget).data, "CPU ", 4) == 0 &&
          text_of(&widget).data[text_of(&widget).length - 1] == '%');

    WidgetConfig lua = { .type = S("lua"), .update = LUA_NOREF };
    CHECK(!widget_init(&widget, &lua, &HOST, error, sizeof(error)));
    lua.update = lua_function("local n = 0; return function() n = n + 1; return 'n' .. n end");
    CHECK(widget_init(&widget, &lua, &HOST, error, sizeof(error)));
    CHECK(tick(&widget, 1000) && StrEq(text_of(&widget), S("n1")));
    CHECK(tick(&widget, 2000) && StrEq(text_of(&widget), S("n2")));

    lua.update = lua_function("return function() error('broken') end");
    CHECK(widget_init(&widget, &lua, &HOST, error, sizeof(error)) && tick(&widget, 1));
    CHECK(memcmp(text_of(&widget).data, "error: ", 7) == 0);

    lua.update = lua_function("return function() return ('\u00f1'):rep(1000) end"); // Cut between characters
    CHECK(widget_init(&widget, &lua, &HOST, error, sizeof(error)) && tick(&widget, 1));
    CHECK(text_of(&widget).length == WIDGET_TEXT_CAP &&
          (unsigned char)text_of(&widget).data[text_of(&widget).length - 1] == 0xB1);

    lua.update = lua_function("return function() end");
    CHECK(widget_init(&widget, &lua, &HOST, error, sizeof(error)) && !tick(&widget, 1));

    CHECK(lua_gettop(g_script.L) == 0);
    script_close(&g_script);
}
