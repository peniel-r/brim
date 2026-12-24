#include "script/config.h"
#include "script/theme.h"
#include "test.h"

#include <stdlib.h>
#include <string.h>

typedef struct {
    Arena *arena;
    Script script;
    Config config;
    char   error[256];
} Fixture;

static bool load_with(Fixture *f, const ConfigInput *input) {
    f->arena = arena_create(1024);
    CHECK(script_open(&f->script, 4 * 1024 * 1024));
    f->error[0] = '\0';
    return config_load(&f->config, &f->script, f->arena, input, f->error, sizeof(f->error));
}

static bool load(Fixture *f, String source) {
    return load_with(f, &(ConfigInput){ .source = source });
}

static void unload(Fixture *f) {
    CHECK(lua_gettop(f->script.L) == 0); // Nothing left on the stack, whatever happened
    script_close(&f->script);
    CHECK(f->script.used == 0); // Lua gave everything back
    ArenaFree(f->arena);
}

static void rejects(String source, const char *reason) {
    Fixture f;
    if (load(&f, source)) {
        fprintf(stderr, "expected a mistake in: " STR_FMT "\n", STR_ARG(source));
        exit(1);
    }
    if (strstr(f.error, reason) == nullptr) {
        fprintf(stderr, "expected '%s' in: %s\n", reason, f.error);
        exit(1);
    }
    unload(&f);
}

static void write_theme(const wchar_t *path, const char *text) {
    FILE *file = _wfopen(path, L"wb");
    CHECK(file != nullptr);
    fputs(text, file);
    fclose(file);
}

static void rejects_theme(const wchar_t *folder, const wchar_t *path, const char *text, const char *reason) {
    Fixture f;
    write_theme(path, text);
    CHECK(!load_with(&f, &(ConfigInput){ .source = S("return { theme = 'mine' }"), .themes = folder }));
    if (strstr(f.error, reason) == nullptr) {
        fprintf(stderr, "expected '%s' in: %s\n", reason, f.error);
        exit(1);
    }
    unload(&f);
}

static void test_themes(void) {
    Fixture     f;
    Arena      *arena = arena_create(1024);
    String      names[THEMES_MAX];
    size_t      count  = theme_list(arena, nullptr, names);
    WindowsLook bright = { .dark = false, .accent = 0xFF123456 };
    CHECK(count >= 8 && StrEq(names[0], S("default")));
    for (size_t i = 0; i < count; i++) { // Every built-in one works and has the names that all share
        CHECK(load_with(&f, &(ConfigInput){ .source = S("local w = {}; for i, c in ipairs({ 'base', 'surface', 'text',"
                                                        " 'muted', 'accent', 'red', 'orange', 'yellow', 'green',"
                                                        " 'blue', 'purple' }) do w[i] = { type = 'cpu',"
                                                        " foreground = c } end; return { left = w }"),
                                            .theme  = names[i],
                                            .look   = bright }));
        CHECK(f.config.warning[0] == '\0' && StrEq(f.config.theme, names[i]) && f.config.overridden[0] == '\0');
        unload(&f);
    }
    CHECK(load_with(
        &f, &(ConfigInput){ .source = S("return { theme = 'system', background = 'accent' }"), .look = bright }));
    CHECK(f.config.background == 0xFF123456 && f.config.foreground == 0xFF1A1A1A);
    CHECK(strcmp(f.config.overridden, "background") == 0);
    unload(&f);
    CHECK(load(&f, S("return { theme = 'nord', foreground = '#102030' }")) &&
          strcmp(f.config.overridden, "foreground") == 0);
    unload(&f);
    CHECK(load(&f, S("return { foreground = '#102030' }")) && f.config.overridden[0] == '\0');
    unload(&f);
    // A configuration can change a color that the theme uses
    CHECK(load(&f, S("return { theme = 'nord', colors = { base = '#010203' } }")) &&
          (f.config.background & 0xFFFFFF) == 0x010203);
    unload(&f);
    rejects(S("return { theme = 'none' }"), "there is no theme 'none'");
    rejects(S("return { theme = 5 }"), "'theme' must be a string");
    rejects(S("return { theme = '' .. string.rep('x', 500) }"), "there is no theme");

    wchar_t folder[MAX_PATH], path[MAX_PATH + 16];
    CHECK(GetTempPathW(MAX_PATH - 32, folder) > 0);
    swprintf(folder + wcslen(folder), 32, L"brim-themes-%lu", GetCurrentProcessId());
    swprintf(path, MAX_PATH + 16, L"%ls\\mine.lua", folder);
    CHECK(CreateDirectoryW(folder, nullptr));
    write_theme(path, "return { colors = { sea = '#102030' }, background = 'sea', height = 50 }");
    CHECK(load_with(&f, &(ConfigInput){ .source = S("return { theme = 'mine', height = 20 }"), .themes = folder }));
    CHECK(f.config.background == 0xFF102030 && f.config.height == 20 && f.config.warning[0] == '\0');
    unload(&f);
    CHECK(theme_list(arena, folder, names) == count + 1 && StrEq(names[count], S("mine")));
    CHECK(load_with(&f, &(ConfigInput){ .source = S("return { theme = 'mine' }"), // Another one is tried
                                        .themes = folder,
                                        .theme  = S("nord") }));
    CHECK(StrEq(f.config.theme, S("nord")) && f.config.height == 32);
    unload(&f);
    // Themes set only the look, and cannot reach the rest of the computer
    write_theme(path, "return { left = {}, hover = '#102030' }");
    CHECK(load_with(&f, &(ConfigInput){ .source = S("return { theme = 'mine' }"), .themes = folder }));
    CHECK(strstr(f.config.warning, "'theme.left'") != nullptr && f.config.widgets[SIDE_LEFT].count == 2);
    unload(&f);
    rejects_theme(folder, path, "brim.run('calc.exe') return {}", "nil value (global 'brim')");
    rejects_theme(folder, path, "os.exit() return {}", "nil value (global 'os')");
    rejects_theme(folder, path, "while true do end", "took too long");
    rejects_theme(folder, path, "return 5", "the theme must return a table");
    rejects_theme(folder, path, "return {", "theme:1:");
    rejects_theme(folder, path, "return { height = 5000 }", "'theme.height' must be between");
    rejects_theme(folder, path, "", "there is no theme 'mine'");
    CHECK(!load_with(&f, &(ConfigInput){ .source = S("return { theme = '..\\\\brim' }"), .themes = folder }));
    CHECK(strstr(f.error, "there is no theme") != nullptr);
    unload(&f);
    CHECK(DeleteFileW(path) && RemoveDirectoryW(folder));
    ArenaFree(arena);
}

// Damaged configurations must be refused or loaded, never crash
static void test_damaged(void) {
    static const char GOOD[] =
        "return { height = 40, colors = { a = '#102030' }, background = 'a/50', font = { family = 'X', size = 9 },"
        " left = { { type = 'lua', update = function() return 'a' end } } }";
    uint32_t random = 12345;
    for (int round = 0; round < 2000; round++) {
        char text[sizeof(GOOD)];
        memcpy(text, GOOD, sizeof(GOOD));
        for (int change = 0; change < 3; change++) {
            random                                   = random * 1664525 + 1013904223;
            text[(random >> 8) % (sizeof(GOOD) - 1)] = (char)(random >> 24);
        }
        Fixture f;
        load(&f, str_view(text, sizeof(GOOD) - 1));
        unload(&f);
    }
}

void test_config(void) {
    Fixture f;
    CHECK(load(&f, (String){}));
    CHECK(f.config.height == 32 && f.config.reserve_space && !f.config.gpu);
    CHECK(f.config.background == 0xE6141A24 && f.config.foreground == 0xFFE6EDF3);
    CHECK(f.config.widgets[SIDE_CENTER].count == 1 && StrEq(f.config.widgets[SIDE_CENTER].items[0].type, S("clock")));
    CHECK(f.config.widgets[SIDE_LEFT].count == 2 && StrEq(f.config.widgets[SIDE_LEFT].items[1].type, S("wmstack")));
    unload(&f);

    // Missing values keep their defaults, and an empty list removes the widgets
    CHECK(load(&f, S("return { height = 40, font = { size = 20 }, left = {}, right = { { type = 'cpu', interval = 0.5 "
                     "}, { type = 'cpu', interval = 0.1 } } }")));
    CHECK(f.config.height == 40 && f.config.font_size == 20 && StrEq(f.config.font_family, S("Segoe UI")));
    CHECK(f.config.widgets[SIDE_LEFT].count == 0 && f.config.widgets[SIDE_CENTER].count == 1);
    CHECK(f.config.widgets[SIDE_RIGHT].items[0].interval_ms == 500);
    CHECK(f.config.widgets[SIDE_RIGHT].items[1].interval_ms == 100); // The lowest value
    unload(&f);

    // Margins
    const Margin *margin = &f.config.margin;
    CHECK(load(&f, S("return {}")) && margin->left == 0 && margin->bottom == 0);
    unload(&f);
    CHECK(load(&f, S("return { margin = 6 }")) && margin->left == 6 && margin->top == 6 && margin->right == 6);
    CHECK(margin->bottom == 6 && f.config.warning[0] == '\0');
    unload(&f);
    CHECK(load(&f, S("return { margin = { left = 1, top = 2, right = 3, bottom = 4 } }")));
    CHECK(margin->left == 1 && margin->top == 2 && margin->right == 3 && margin->bottom == 4);
    CHECK(f.config.warning[0] == '\0');
    unload(&f);
    CHECK(load(&f, S("return { margin = { top = 9, middle = 1 } }")) && margin->top == 9 && margin->left == 0);
    CHECK(strstr(f.config.warning, "'margin.middle'") != nullptr);
    unload(&f);
    rejects(S("return { margin = '8px' }"), "'margin' must be a number, or a table");
    rejects(S("return { margin = { left = -1 } }"), "'margin.left' must be between");
    rejects(S("return { margin = 101 }"), "'margin' must be between");
    rejects(S("return { margin = { bottom = 101 } }"), "'margin.bottom' must be between");
    rejects(S("return { margin = { right = 501 } }"), "'margin.right' must be between");
    rejects(S("return { padding = 101 }"), "'padding' must be between");
    rejects(S("return { left = { { type = 'cpu', padding = 51 } } }"), "'left[1].padding' must be between");
    CHECK(load(&f, S("return { margin = { left = 500, top = 100, right = 500, bottom = 100 }, padding = 100,"
                     " left = { { type = 'cpu', padding = 50 } } }"))); // The highest values
    unload(&f);

    CHECK(load(&f, S("return {}")) && f.config.radius == 0);
    unload(&f);
    CHECK(load(&f, S("return { radius = 12, blur = true }")) && f.config.radius == 12 && f.config.blur &&
          f.config.warning[0] == '\0');
    unload(&f);
    rejects(S("return { radius = 101 }"), "'radius' must be between");

    // Named colors
    CHECK(load(&f, S("return { colors = { surface = '#102030', glass = '#80FFFFFF' }, background = 'surface/50',"
                     " foreground = '#0A0B0C/100', hover = 'glass/50',"
                     " left = { { type = 'cpu', foreground = 'glass', background = 'surface' } } }")));
    CHECK(f.config.background == 0x7F102030 && f.config.foreground == 0xFF0A0B0C && f.config.hover == 0x40FFFFFF);
    CHECK(f.config.widgets[SIDE_LEFT].items[0].foreground == 0x80FFFFFF && f.config.warning[0] == '\0');
    CHECK(f.config.widgets[SIDE_LEFT].items[0].background == 0xFF102030 && f.config.colors.count == 11 + 1);
    unload(&f);
    // A number is the opacity of `base`
    CHECK(load(&f, S("return { colors = { base = '#102030' }, background = 50, panel = { background = 100 } }")));
    CHECK(f.config.background == 0x7F102030 && f.config.panel.background == 0xFF102030 && f.config.warning[0] == '\0');
    unload(&f);
    CHECK(load(&f, S("return { colors = { base = '#102030' }, background = 0 }")) && f.config.background == 0x00102030);
    unload(&f);
    rejects(S("return { background = 101 }"), "'background' must be between");
    rejects(S("return { background = -1 }"), "'background' must be between");
    rejects(S("return { background = 0/0 }"), "'background' must be between");
    rejects(S("return { background = true }"), "'background' must be a string");
    rejects(S("return { colors = { surface = '#102030' }, background = 'surfce' }"), "'background' must look like");
    rejects(S("return { colors = { a = '#102030' }, background = 'a/101' }"), "'background' must look like");
    rejects(S("return { colors = { a = '#102030' }, background = 'a/' }"), "'background' must look like");
    rejects(S("return { colors = { a = '#102030' }, background = 'a/5x' }"), "'background' must look like");
    rejects(S("return { colors = { a = '#102030' }, background = 'a\\0' }"), "'background' must look like");
    rejects(S("return { background = '' }"), "'background' must look like");
    rejects(S("return { colors = { a = 'b', b = '#102030' } }"), "'colors.a' must look like");
    rejects(S("return { colors = { ['a/b'] = '#102030' } }"), "'a/b' cannot be the name");
    rejects(S("return { colors = { '#102030' } }"), "must contain colors with names");
    rejects(S("return { colors = 5 }"), "'colors' must be a table");
    rejects(S("local c = {}; for i = 1, 65 do c['c' .. i] = '#102030' end; return { colors = c }"), "more than 64");

    // Styles: a type wins over 'all', the user over the theme, and the widget over everything
    CHECK(load(&f, S("return { colors = { sea = '#102030' }, border = 'sea', border_width = 2,"
                     " panel = { accent = 'sea/50', radius = 3 },"
                     " styles = { all = { padding = 4, radius = 9, border = 'sea' }, cpu = { padding = 6 } },"
                     " left = { { type = 'cpu' }, { type = 'cpu', padding = 7 }, { type = 'clock' } } }")));
    const WidgetConfig *in = f.config.widgets[SIDE_LEFT].items;
    CHECK(in[0].padding == 6 && in[0].radius == 9 && in[0].border == 0xFF102030 && in[0].border_width == 1);
    CHECK(in[1].padding == 7 && in[2].padding == 4 && f.config.warning[0] == '\0');
    CHECK(f.config.border == 0xFF102030 && f.config.border_width == 2 && f.config.panel.accent == 0x7F102030);
    CHECK(f.config.panel.radius == 3 && f.config.panel.background == 0);
    unload(&f);
    CHECK(load(&f, S("return { styles = { cpu = { colour = 1 } }, panel = { x = 1 } }")));
    CHECK(strstr(f.config.warning, "'styles.cpu.colour'") != nullptr &&
          strstr(f.config.warning, "'panel.x'") != nullptr);
    unload(&f);
    rejects(S("return { styles = { cpu = 5 } }"), "'styles' must contain tables");
    rejects(S("return { styles = { { padding = 1 } } }"), "'styles' must contain tables");
    rejects(S("return { styles = { cpu = { padding = 99 } } }"), "'styles.cpu.padding' must be between");
    rejects(S("return { border_width = 11 }"), "'border_width' must be between");
    rejects(S("return { panel = { radius = 41 } }"), "'panel.radius' must be between");

    // Settings of a widget
    CHECK(load(&f, S("return { left = { { type = 'cpu', icon = '\\u{E9D9}', foreground = '#010203',"
                     " background = '#80102030', on_click = function() end },"
                     " { type = 'cpu', padding = 3, radius = 0, max_width = 90 } } }")));
    CHECK(f.config.widgets[SIDE_LEFT].items[0].max_width == 400 &&
          f.config.widgets[SIDE_LEFT].items[1].max_width == 90);
    const WidgetConfig *styled = &f.config.widgets[SIDE_LEFT].items[0];
    CHECK(styled->foreground == 0xFF010203 && styled->background == 0x80102030 && styled->padding == 8);
    CHECK(styled->on_click > 0 && styled->on_scroll <= 0 && styled->icon.length == 3);
    CHECK(styled[1].background == 0 && styled[1].padding == 3 && styled[1].radius == 0);
    CHECK(f.config.warning[0] == '\0');
    unload(&f);

    // Displays
    CHECK(load(
        &f, S("return { styles = { all = { icon_font = 'Mine', alert = 'yellow' } }, left = {"
              " { type = 'network', display = 'telltale', icons = { wifi = 'w', offline = 'o' } },"
              " { type = 'cpu', display = 'extended', clickable = true, alert = '#102030' }, { type = 'cpu' } } }")));
    const WidgetConfig *shows = f.config.widgets[SIDE_LEFT].items;
    CHECK(shows[0].display == DISPLAY_TELLTALE && shows[1].display == DISPLAY_EXTENDED && shows[1].clickable);
    CHECK(shows[2].display == DISPLAY_TEXT && !shows[2].clickable && shows[2].icon_count == 0);
    CHECK(shows[0].icon_count == 2 && shows[0].icons[0].icon.length == 1 && StrEq(shows[0].icon_font, S("Mine")));
    CHECK(shows[0].alert == 0xFFFBBF24 && shows[1].alert == 0xFF102030 && f.config.warning[0] == '\0');
    unload(&f);
    CHECK(load(&f, S("return { left = { { type = 'cpu' } } }")) &&
          f.config.widgets[SIDE_LEFT].items[0].alert == 0xFFF87171); // The theme's red
    unload(&f);
    CHECK(load(&f, S("return { left = { { type = 'weather', location = 'Berlin' },"
                     " { type = 'weather', latitude = -90, longitude = 180, units = 'imperial' } } }")));
    const WidgetConfig *at = f.config.widgets[SIDE_LEFT].items;
    CHECK(StrEq(at[0].location, S("Berlin")) && !at[0].has_position && !at[0].imperial);
    CHECK(at[1].has_position && at[1].latitude == -90 && at[1].longitude == 180 && at[1].imperial);
    CHECK(f.config.warning[0] == '\0');
    unload(&f);
    rejects(S("return { left = { { type = 'weather', latitude = 5 } } }"), "need each other");
    rejects(S("return { left = { { type = 'weather', latitude = 91, longitude = 0 } } }"), "must be between");
    rejects(S("return { left = { { type = 'weather', location = 'x', units = 'kelvin' } } }"), "'left[1].units' must");
    rejects(S("return { left = { { type = 'cpu', display = 'big' } } }"), "'left[1].display' must be");
    rejects(S("return { left = { { type = 'cpu', display = '' } } }"), "'left[1].display' must be");
    rejects(S("return { left = { { type = 'cpu', clickable = 1 } } }"), "'left[1].clickable' must be a boolean");
    rejects(S("return { left = { { type = 'cpu', icons = { 'x' } } } }"), "'left[1].icons' must contain texts");
    rejects(S("return { left = { { type = 'cpu', icons = { high = 5 } } } }"), "'left[1].icons' must contain texts");
    rejects(
        S("local t = {}; for i = 1, 17 do t['i' .. i] = 'x' end; return { left = { { type = 'cpu', icons = t } } }"),
        "has more than 16");

    // Unknown settings are named, but do not stop the bar
    CHECK(load(&f, S("return { heigth = 40, font = { siez = 9 }, left = { { type = 'cpu', colour = 1, "
                     "[5] = 2 } } }")));
    CHECK(strstr(f.config.warning, "'heigth'") != nullptr && strstr(f.config.warning, "'font.siez'") != nullptr);
    CHECK(strstr(f.config.warning, "'left[1].colour'") != nullptr && strstr(f.config.warning, "[...]") != nullptr);
    unload(&f);
    CHECK(load(&f, S("local t = {}; for i = 1, 500 do t['key' .. i] = i end; return t"))); // More than fits
    CHECK(strlen(f.config.warning) == sizeof(f.config.warning) - 1);
    unload(&f);
    CHECK(load(&f, S("local w = { type = 'cpu' }; return { left = { w, w } }"))); // One table used twice
    CHECK(f.config.widgets[SIDE_LEFT].count == 2 && f.config.warning[0] == '\0');
    unload(&f);

    rejects(S("return { left = { { type = 'cpu', on_click = 5 } } }"), "'left[1].on_click' must be a function");
    CHECK(load(&f, S("return { position = 'bottom', auto_hide = true, left = { { type = 'cpu', "
                     "monitor = 'primary', "
                     "label = 'Load' },"
                     " { type = 'cpu', monitor = 'secondary' }, { type = 'cpu', monitor = 2 }, { type "
                     "= 'cpu' } } }")));
    const WidgetConfig *on = f.config.widgets[SIDE_LEFT].items;
    CHECK(f.config.bottom && f.config.auto_hide && f.config.warning[0] == '\0');
    CHECK(StrEq(on[0].label, S("Load")) && on[1].label.length == 0);
    CHECK(on[0].monitor == MONITOR_PRIMARY && on[1].monitor == MONITOR_SECONDARY && on[2].monitor == 2);
    CHECK(on[3].monitor == MONITOR_ALL);
    unload(&f);
    CHECK(load(&f, S("return { position = 'top' }")) && !f.config.bottom && !f.config.auto_hide);
    unload(&f);
    CHECK(load(&f, S("return { panels = { one = { build = function() end }, two = { build = print, "
                     "width = 300 } } }")));
    CHECK(f.config.panels.count == 2 && f.config.warning[0] == '\0');
    unload(&f);
    CHECK(load(&f, S("return { panels = { one = { build = print, widht = 3 } } }")));
    CHECK(strstr(f.config.warning, "'panels.one.widht'") != nullptr);
    unload(&f);
    rejects(S("return { panels = { one = {} } }"), "'panels.one.build' is missing");
    rejects(S("return { panels = { { build = print } } }"), "tables with names");
    rejects(S("return { panels = { one = print } }"), "tables with names");
    rejects(S("return { position = 'left' }"), "'position' must be");
    rejects(S("return { left = { { type = 'cpu', monitor = 'third' } } }"), "'left[1].monitor' must be");
    rejects(S("return { left = { { type = 'cpu', monitor = 0 } } }"), "'left[1].monitor' must be between");
    rejects(S("return { left = { { type = 'cpu', monitor = true } } }"), "'left[1].monitor' must be a string");
    rejects(S("return { left = { { type = 'text', name = 'a b' } } }"), "'left[1].name' must not contain spaces");
    rejects(S("brim.run('')"), "brim.run: the text is empty");
    rejects(S("brim.run()"), "string expected");
    rejects(S("return {"), "expected");
    rejects(S("return 5"), "must return a table");
    rejects(S("return { height = 'tall' }"), "'height' must be a number, not a string");
    rejects(S("return { height = 5000 }"), "between");
    rejects(S("return { height = 0/0 }"), "between");
    rejects(S("return { background = 'crimson' }"), "#RRGGBB");
    rejects(S("return { background = '#12345' }"), "#RRGGBB");
    rejects(S("return { left = { {} } }"), "needs a 'type'");
    rejects(S("return { left = { 5 } }"), "table");
    rejects(S("while true do end"), "took too long");
    rejects(S("while true do pcall(function() while true do end end) end"), "took too long");
    rejects(S("local function f() while true do pcall(f) end end; f()"), "took too long");
    rejects(S("while true do pcall(coroutine.wrap(function() while true do end end)) end"), "took too long");
    // What would end Brim, load DLLs or lift the time limit is not there
    rejects(S("os.exit()"), "nil value (field 'exit')");
    rejects(S("debug.sethook()"), "nil value (field 'sethook')");
    rejects(S("package.loadlib('kernel32.dll', '*')"), "nil value (field 'loadlib')");
    rejects(S("assert(#package.searchers == 2 and not package.cpath); require('kernel32')"),
            "module 'kernel32' not found");
    rejects(S("return { x = string.rep('x', 100000000) }"), "not enough memory");
    rejects(S("\x1bLua"), "binary");
    test_themes();
    test_damaged();
}
