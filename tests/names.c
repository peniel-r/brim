#include "panels/panel.h"
#include "script/config.h"
#include "test.h"
#include "widgets/widget.h"

#include <string.h>

// The names that people have in their files; docs/configuration.md promises that they stay. Add new ones here, but
// never rename or remove one: if this test fails, it is the change that is wrong.

static const char EVERY_SETTING[] =
    "local f = function() end\n"
    "local common = { name = 'a', interval = 2, monitor = 'primary', label = 'a', icon = 'i', icon_font = 'Arial',\n"
    "  icons = {}, alert = 'red', display = 'text', foreground = 'accent', background = 'surface', border = 'muted',\n"
    "  border_width = 1, padding = 4, radius = 3, image = 'a.svg', image_size = 20, image_radius = 2, max_width = 200, "
    "panel = 'calendar', clickable = true, on_click = "
    "f,\n"
    "  on_scroll = f, format = 'x' }\n"
    "local function widget(kind, more)\n"
    "  local w = { type = kind }\n"
    "  for k, v in pairs(common) do w[k] = v end\n"
    "  for k, v in pairs(more or {}) do w[k] = v end\n"
    "  return w\n"
    "end\n"
    "return { theme = 'nord', position = 'bottom', height = 32, margin = { left = 1, top = 1, right = 1, bottom = 1 "
    "},\n"
    "  padding = 1, spacing = 1, radius = 1, backdrop = 'none', background = 50, foreground = 'text', hover = 'blue',\n"
    "  border = 'green', border_width = 1, auto_hide = false, reserve_space = true, gpu = false, taskbar = 'show',\n"
    "  font = { family = 'Arial', size = 14, icons = 'Segoe Fluent Icons' }, colors = { mine = '#102030' },\n"
    "  icons = { font = 'Arial', power = 'p', volume = { muted = 'm' } },\n"
    "  panel = { background = 90, foreground = 'text', hover = 'yellow', accent = 'orange', control = 'surface',\n"
    "    focus = 'purple', border = 'base', border_width = 1, radius = 4 },\n"
    "  styles = { all = { padding = 2 }, cpu = { icon = 'i', icon_font = 'Arial', icons = { high = 'h' },\n"
    "    alert = 'red', display = 'telltale', foreground = 'mine', background = 'mine', border = 'mine',\n"
    "    border_width = 1, padding = 1, radius = 1, image_size = 20, image_radius = 2, max_width = 100,\n"
    "    high = { foreground = 'red', background = 'red', border = 'red' } } },\n"
    "  panels = { own = { width = 200, interval = 1, build = f } },\n"
    "  left = { widget('clock'), widget('cpu'), widget('memory'), widget('battery'), widget('volume'),\n"
    "    widget('network'), widget('title'), widget('keyboard') },\n"
    "  center = { widget('media', { image = 'media:cover' }), widget('notifications'), widget('wmstack'), "
    "widget('button'), widget('text'),\n"
    "    widget('lua', { update = f }) },\n"
    "  right = { widget('weather', { location = 'Berlin', units = 'metric', provider = 'open-meteo' }),\n"
    "    widget('weather', { latitude = 1, longitude = 1, units = 'imperial', provider = 'wttr.in' }),\n"
    "    widget('systray', { show = 'pinned' }), widget('systray', { show = 'all' }),\n"
    "    widget('systray', { show = 'none' }),\n"
    "    widget('cpu', { monitor = 'secondary', display = 'telltale' }), widget('cpu', { display = 'extended' }) } }\n";

static void loads(String source) {
    Script script;
    Config config;
    char   error[256] = {};
    Arena *arena      = arena_create(1024);
    CHECK(script_open(&script, 4 * 1024 * 1024));
    bool ok = config_load(&config, &script, arena, &(ConfigInput){ .source = source }, error, sizeof(error));
    if (!ok || config.warning[0] != '\0') {
        fprintf(stderr, "a name is gone: %s%s\n", error, ok ? config.warning : "");
    }
    CHECK(ok && config.warning[0] == '\0');
    script_close(&script);
    ArenaFree(arena);
}

static void test_values(void) {
    static const char *const SOURCES[] = {
        "return { backdrop = 'acrylic', position = 'top', margin = 8 }",
        "return { backdrop = 'glass' }",
        "return { backdrop = 'mica' }",
        "return { backdrop = 'mica_alt' }",
        "return { theme = 'default' }",
        "return { theme = 'light' }",
        "return { theme = 'system' }",
        "return { theme = 'catppuccin-latte' }",
        "return { theme = 'catppuccin-frappe' }",
        "return { theme = 'catppuccin-macchiato' }",
        "return { theme = 'catppuccin-mocha', foreground = 'mauve', hover = 'peach' }",
        "return { theme = 'nord', foreground = 'nord0', hover = 'nord15' }",
        "return { theme = 'fluent' }",
        "return { theme = 'noto-emoji' }",
        "return { theme = 'noto-color-emoji' }",
        "return { theme = 'nerd-font' }",
        "return { theme = 'oxygen' }",
        "return { icons = { files = 'mine', power = 'p' } }",
        "return { icons = 'theme' }",
        "return { theme = 'nord', icons = 'oxygen' }",
    };
    for (size_t i = 0; i < sizeof(SOURCES) / sizeof(SOURCES[0]); i++) {
        loads(s((char *)SOURCES[i]));
    }
}

static bool has_status(const WidgetType *type, String name) {
    for (size_t i = 0; i < type->statuses.count; i++) {
        if (StrEq(s(type->statuses.items[i].name), name)) {
            return true;
        }
    }
    return false;
}

static void test_widget_names(void) {
    static const struct {
        const WidgetType *type;
        char             *name, *fields, *statuses; // Statuses end with a space
    } NAMES[] = {
        { &WIDGET_BATTERY, "battery", "{percent}{state}{time}", "empty low half high full charging " },
        { &WIDGET_BUTTON, "button", "", "" },
        { &WIDGET_CLOCK, "clock", "", "" },
        { &WIDGET_CPU, "cpu", "{percent}", "normal high " },
        { &WIDGET_KEYBOARD, "keyboard", "{code}{name}", "" },
        { &WIDGET_LUA, "lua", "", "" },
        { &WIDGET_MEDIA, "media", "{title}{artist}{state}", "playing paused " },
        { &WIDGET_MEMORY, "memory", "{percent}{used}{total}", "normal high " },
        { &WIDGET_NETWORK, "network", "{name}{down}{up}",
          "wifi wifi_limited ethernet ethernet_limited other offline " },
        { &WIDGET_NOTIFICATIONS, "notifications", "{count}", "waiting " },
        { &WIDGET_SYSTRAY, "systray", "", "" },
        { &WIDGET_TEXT, "text", "", "" },
        { &WIDGET_TITLE, "title", "{title}{app}", "" },
        { &WIDGET_VOLUME, "volume", "{level}{percent}", "muted low medium high " },
        { &WIDGET_WEATHER, "weather", "{temperature}{feels}{high}{low}{humidity}{rain}{wind}{condition}{place}",
          "clear_day clear_night partly_day partly_night cloudy fog rain snow thunder unknown " },
        { &WIDGET_WMSTACK, "wmstack", "{layout}{zones}{title}{mode}", "split columns main grid uniwindow custom " },
    };
    for (size_t i = 0; i < sizeof(NAMES) / sizeof(NAMES[0]); i++) {
        const WidgetType *type = NAMES[i].type;
        CHECK(strcmp(type->name, NAMES[i].name) == 0);
        CHECK(NAMES[i].fields[0] == '\0' || format_unknown(s(NAMES[i].fields), type->fields).length == 0);
        size_t count = 0;
        for (const char *name = NAMES[i].statuses; *name != '\0'; count++) {
            size_t length = strcspn(name, " ");
            CHECK(has_status(type, str_view(name, length)));
            name += length + 1;
        }
        CHECK(count == type->statuses.count); // A new one belongs into the list above
    }
    SettingsWidget known[64];
    CHECK(widget_list(known, 64) == sizeof(NAMES) / sizeof(NAMES[0]));
}

static void test_panel_names(void) {
    static char *const PANELS[] = { "calendar", "volume",  "cpu",   "memory", "network",
                                    "battery",  "weather", "power", "systray" };
    for (size_t i = 0; i < sizeof(PANELS) / sizeof(PANELS[0]); i++) {
        PanelSource source;
        CHECK(panel_find(&(PanelList){}, s(PANELS[i]), &source));
    }
}

void test_names(void) {
    loads(str_view(EVERY_SETTING, sizeof(EVERY_SETTING) - 1));
    test_values();
    test_widget_names();
    test_panel_names();
}
