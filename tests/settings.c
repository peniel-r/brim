#include "panels/panel.h"
#include "platform/file.h"
#include "script/runtime.h"
#include "test.h"
#include "widgets/widget.h"

#include "lauxlib.h"

#include <stdlib.h>
#include <string.h>

// settings.toml, brim.settings and the panel that uses them

typedef struct {
    Arena   *arena;
    Script   script;
    Runtime *runtime;
    Config   config;
    char     error[256];
} Fixture;

static SettingsWidget g_widgets[32];

static bool open_with(Fixture *f, String source, String settings) {
    *f = (Fixture){ .arena = arena_create(1024) };
    CHECK(script_open(&f->script, 4 * 1024 * 1024));
    f->runtime =
        runtime_open(&f->script, &(RuntimeHost){ .widgets = g_widgets, .widget_count = widget_list(g_widgets, 32) });
    CHECK(f->runtime != nullptr && runtime_require(f->runtime, "settings", f->error, sizeof(f->error)));
    if (!config_load(&f->config, &f->script, f->arena, &(ConfigInput){ .source = source, .settings = settings },
                     f->error, sizeof(f->error))) {
        return false;
    }
    runtime_start(f->runtime);
    return true;
}

static void open(Fixture *f, String source, String settings) {
    if (!open_with(f, source, settings)) {
        fprintf(stderr, "%s\n", f->error);
        exit(1);
    }
    CHECK(f->config.warning[0] == '\0');
}

static void close(Fixture *f) {
    CHECK(lua_gettop(f->script.L) == 0);
    script_close(&f->script);
    CHECK(f->script.used == 0);
    runtime_close(f->runtime);
    ArenaFree(f->arena);
}

static bool run(Fixture *f, const char *source) {
    return script_load(&f->script, s((char *)source), "=test", f->error, sizeof(f->error)) &&
           script_call(&f->script, 0, 0, 1000, f->error, sizeof(f->error));
}

static void must_run(Fixture *f, const char *source) {
    if (!run(f, source)) {
        fprintf(stderr, "%s\n%s\n", source, f->error);
        exit(1);
    }
}

static void refuses(Fixture *f, const char *source, const char *reason) {
    if (run(f, source) || strstr(f->error, reason) == nullptr) {
        fprintf(stderr, "expected '%s' in: %s\n", reason, f->error);
        exit(1);
    }
}

static String text_of(Fixture *f) {
    String text = {};
    CHECK(settings_text(&f->script, f->arena, &text, f->error, sizeof(f->error)));
    return text;
}

// Loads the source again with what the settings are now
static void save(Fixture *f, String source) {
    static char kept[4096];
    String      text = text_of(f);
    CHECK(text.length < sizeof(kept));
    memcpy(kept, text.data, text.length + 1);
    close(f);
    open(f, source, str_view(kept, text.length));
}

static bool has(String text, const char *part) {
    return text.length > 0 && strstr(text.data, part) != nullptr;
}

static void test_order(void) {
    Fixture f;
    open(&f, S("return { theme = 'nord', position = 'top', height = 40, backdrop = 'acrylic' }"),
         S("theme = 'light'\nposition = 'bottom'\nbackdrop = 'mica'\nmargin = { left = 8, right = 9 }\nfont.size = 15\n"
           "[before]\ntheme = '\"nord\"'\nposition = '\"top\"'\nbackdrop = '\"acrylic\"'\n"));
    CHECK(StrEq(f.config.theme, S("light")) && f.config.bottom && f.config.height == 40);
    CHECK(f.config.backdrop == BACKDROP_MICA && f.config.margin.left == 8 && f.config.margin.right == 9);
    CHECK(f.config.font_size == 15 && !f.config.settings_dropped);
    CHECK(StrEq(f.config.font_family, S("Segoe UI"))); // The rest of the table stays
    close(&f);

    // Only the setting that was changed in brim.lua counts again
    open(&f, S("return { theme = 'default', position = 'top', height = 40 }"),
         S("theme = 'light'\nposition = 'bottom'\nheight = 50\n"
           "[before]\ntheme = '\"nord\"'\nposition = '\"top\"'\nheight = ''\n"));
    CHECK(StrEq(f.config.theme, S("default")) && f.config.bottom && f.config.height == 40);
    CHECK(f.config.settings_dropped);
    String text = text_of(&f);
    CHECK(has(text, "position = \"bottom\"") && !has(text, "theme") && !has(text, "height"));
    close(&f);

    // Without the file, nothing is taken from settings.toml for good
    open(&f, S(""), S("position = 'bottom'\n[before]\nposition = '\"top\"'\n"));
    CHECK(!f.config.bottom && !f.config.settings_dropped);
    close(&f);
}

static void test_changes(void) {
    const String SOURCE = S("return { position = 'top', height = 32.0 }");
    Fixture      f;
    open(&f, SOURCE, (String){});
    CHECK(text_of(&f).length == 0 && !runtime_wants_save(f.runtime));
    must_run(&f, "assert(brim.settings.get('position') == 'top' and brim.settings.get('backdrop') == 'none')\n"
                 "assert(brim.settings.get('theme') == 'default' and brim.settings.get('font.size') == 13)\n"
                 "brim.settings.set('position', 'bottom')\n"
                 "assert(brim.settings.get('position') == 'bottom' and brim.settings.changed()[1] == 'position')\n"
                 "brim.settings.set('margin', { left = 5, top = 1.5 })\nbrim.settings.set('auto_hide', true)");
    CHECK(runtime_wants_save(f.runtime) && !runtime_wants_theme(f.runtime));
    save(&f, SOURCE);
    CHECK(f.config.bottom && f.config.auto_hide && f.config.margin.left == 5 && f.config.margin.top == 1.5f);
    CHECK(!f.config.settings_dropped && !runtime_wants_save(f.runtime));

    // Back to what brim.lua says, whatever the notation of the number
    must_run(&f, "local set = brim.settings.set\nset('position', 'top'); set('height', 32); set('margin', nil)\n"
                 "set('auto_hide', nil)\nassert(#brim.settings.changed() == 0)");
    CHECK(text_of(&f).length == 0);
    settings_revert(&f.script);
    must_run(&f, "assert(brim.settings.get('position') == 'bottom' and #brim.settings.changed() == 3)");

    // What a script gets is a copy
    must_run(&f, "brim.settings.get('margin').left = 99\nassert(brim.settings.get('margin').left == 5)");

    // Texts with everything that TOML treats in its own way
    must_run(&f, "brim.settings.set('font.family', 'a\"b\\\\c\\n\\0\\127é')\nbrim.settings.set('theme', 'nord')");
    CHECK(runtime_wants_theme(f.runtime));
    save(&f, SOURCE);
    CHECK(StrEq(f.config.font_family, S("a\"b\\c\n\0\x7Fé")) && StrEq(f.config.theme, S("nord")));

    refuses(&f, "brim.settings.set('left', {})", "there is no 'left'");
    refuses(&f, "brim.settings.set('theme', print)", "cannot be saved");
    refuses(&f, "brim.settings.set('theme', '\\255')", "UTF-8");
    refuses(&f, "local t = {}; t[1] = t; brim.settings.set('widgets', t)", "cannot be saved");
    f.script.showing = true;
    refuses(&f, "brim.settings.set('theme', 'nord')", "'update' and 'build'");
    f.script.showing = false;
    close(&f);

    CHECK(!open_with(&f, S("brim.settings.set('theme', 'nord'); return {}"), (String){}));
    CHECK(strstr(f.error, "while the configuration is read") != nullptr);
    close(&f);
}

static bool side_is(const Config *config, Side side, const char *types) {
    char text[256] = "";
    for (size_t i = 0; i < config->widgets[side].count; i++) {
        snprintf(text + strlen(text), sizeof(text) - strlen(text), "%s ", config->widgets[side].items[i].type.data);
    }
    return strcmp(text, types) == 0;
}

static void test_arrangement(void) {
    const String SOURCE =
        S("brim.widget('own', { update = print, panel = 'calendar' })\n"
          "return { left = { { type = 'button', icon = 'x', panel = 'power' }, { type = 'cpu', name = 'load' } },\n"
          "  center = {}, right = { { type = 'clock' }, { type = 'clock', format = 'two' },\n"
          "  { type = 'lua', update = function() return 'x' end } } }");
    Fixture f;
    open(&f, SOURCE, (String){});
    must_run(&f,
             "local w = brim.settings.get('widgets')\n"
             "assert(table.concat(w.left, ' ') == 'button load' and #w.center == 0)\n"
             "assert(table.concat(w.right, ' ') == 'clock clock#2 lua')\n"
             "local texts = {}\n"
             "for _, c in ipairs(brim.settings.choices('widgets')) do if not c.needs_more then texts[c.value] = c.text "
             "end end\n"
             "assert(texts.button == 'button (power)' and texts.load == 'load' and texts['clock#2'] and texts.own)\n"
             "assert(texts.memory and texts.cpu)\n"
             "brim.settings.set('widgets', { left = { 'clock#2', 'own' }, center = { 'lua', 'cpu' }, right = {} })");
    save(&f, SOURCE);
    CHECK(side_is(&f.config, SIDE_LEFT, "clock own ") && side_is(&f.config, SIDE_CENTER, "lua cpu "));
    CHECK(side_is(&f.config, SIDE_RIGHT, "") && StrEq(f.config.widgets[SIDE_LEFT].items[0].format, S("two")));
    CHECK(f.config.widgets[SIDE_CENTER].items[0].update > 0 && f.config.widgets[SIDE_CENTER].items[1].clickable);
    CHECK(f.config.widgets[SIDE_LEFT].items[1].clickable);
    // What was removed can come back with all its settings
    must_run(&f, "local texts = {}\nfor _, c in ipairs(brim.settings.choices('widgets')) do texts[c.value] = true end\n"
                 "assert(texts.button and texts.load and texts.clock)");
    String saved = text_of(&f);

    // Another setting of a widget keeps the arrangement, another widget ends it
    Fixture other;
    open(&other,
         S("return { left = { { type = 'button', icon = 'y' }, { type = 'cpu', name = 'load', interval = 9 } },"
           " center = {}, right = { { type = 'clock' }, { type = 'clock' }, { type = 'lua', update = print } } }"),
         S("widgets = { left = ['load'], center = [], right = [] }\n[before]\n"
           "widgets = '{ center = [], left = [\"button\", \"load\"], right = [\"clock\", \"clock#2\", \"lua\"] }'\n"));
    CHECK(side_is(&other.config, SIDE_LEFT, "cpu ") && other.config.widgets[SIDE_LEFT].items[0].interval_ms == 9000);
    close(&other);
    open(&other, S("return { left = { { type = 'title' } } }"), saved);
    CHECK(side_is(&other.config, SIDE_LEFT, "title ") && other.config.settings_dropped);
    close(&other);
    close(&f);
}

static void rejects(String settings, const char *reason) {
    Fixture f;
    if (open_with(&f, S("return {}"), settings) || strstr(f.error, reason) == nullptr) {
        fprintf(stderr, "expected '%s' in: %s\n", reason, f.error);
        exit(1);
    }
    close(&f);
}

static void test_damaged(void) {
    rejects(S("theme = "), "line 1");
    rejects(S("\xFF\xFE"), "line 1");
    rejects(S("theme = 5"), "theme");
    rejects(S("height = 'tall'"), "height");
    rejects(S("position = 'left'"), "position");
    rejects(S("widgets = 5"), "'widgets' must be a table");
    rejects(S("widgets = { left = [1] }"), "must contain names");
    Fixture f;
    // Things that do not belong there, or have the wrong shape, change nothing
    open(&f, S("return { font = { size = 14 } }"),
         S("before = 3\nfont = 'x'\npanel = []\nleft = 1\n[unknown]\nx = 1\n"));
    CHECK(f.config.font_size == 14);
    close(&f);
    open(&f, S("return {}"), S("widgets = { left = 'cpu', center = {}, other = 1 }\n"));
    CHECK(f.config.widgets[SIDE_LEFT].count == 0);
    close(&f);
}

// The one that a screen reader calls so
static const PanelItem *item_with(const PanelView *view, const char *label) {
    char text[256];
    for (size_t i = 0; i < view->count; i++) {
        if (view->items[i].action != 0 && panel_describe(view, i, text, sizeof(text)) &&
            strstr(text, label) != nullptr) {
            return &view->items[i];
        }
    }
    fprintf(stderr, "there is no '%s'\n", label);
    exit(1);
}
static float measure(String text, bool) {
    return (float)text.length * 7;
}

static void open_panel(Fixture *f, Panel *panel, PanelView *view) {
    PanelSource source;
    CHECK(panel_find(&f->config.panels, S("settings"), &source) && source.config != nullptr);
    CHECK(panel_open(panel, &source, &(PanelHost){ .script = &f->script, .measure = measure }));
    panel_build(panel, view);
}

static void choose(Panel *panel, PanelView *view, const char *choice, const char *option) {
    CHECK(panel_click(panel, item_with(view, choice)->action, 0));
    panel_build(panel, view);
    CHECK(panel_click(panel, item_with(view, option)->action, 0));
    panel_build(panel, view);
}

static void test_panel(void) {
    static PanelView view;
    const String     SOURCE = S("return { left = { { type = 'cpu' }, { type = 'memory' } }, center = {}, right = {} }");
    Fixture          f;
    Panel            panel;
    open(&f, SOURCE, (String){});
    open_panel(&f, &panel, &view);
    CHECK(panel_click(&panel, item_with(&view, "Hide automatically")->action, 0));
    panel_build(&panel, &view);
    CHECK(panel_click(&panel, item_with(&view, "Opacity")->action, 0.5f));
    int up = item_with(&view, "Move up memory")->action;
    CHECK(panel_click(&panel, up, 0));
    panel_build(&panel, &view);
    CHECK(item_with(&view, "Move up memory")->action == up); // It keeps its number, so the keyboard stays on it
    CHECK(panel_click(&panel, item_with(&view, "Move down cpu")->action, 0));
    CHECK(panel_click(&panel, item_with(&view, "Position")->action, 0));
    panel_build(&panel, &view);
    CHECK(panel_click(&panel, item_with(&view, "Bottom")->action, 0));
    panel_close(&panel);
    save(&f, SOURCE);
    CHECK(f.config.auto_hide && f.config.bottom && (f.config.background >> 24) == 127);
    CHECK(side_is(&f.config, SIDE_LEFT, "memory ") && side_is(&f.config, SIDE_CENTER, "cpu "));

    open_panel(&f, &panel, &view);
    CHECK(item_with(&view, "Move up memory")->action == up); // Also in a new script
    CHECK(panel_click(&panel, item_with(&view, "Remove memory")->action, 0));
    CHECK(panel_click(&panel, item_with(&view, "Add a widget: Right")->action, 0));
    panel_build(&panel, &view);
    CHECK(panel_click(&panel, item_with(&view, "volume")->action, 0));
    must_run(&f, "local w = brim.settings.get('widgets')\nassert(#w.left == 0 and w.right[1] == 'volume')");
    panel_build(&panel, &view);
    CHECK(panel_click(&panel, item_with(&view, "Undo all changes")->action, 0));
    CHECK(text_of(&f).length == 0);
    panel_close(&panel);
    close(&f);
}

static void test_icons_choice(void) {
    static PanelView view;
    Panel            panel;
    Fixture          f;
    open(&f, S("return { theme = 'nerd-font' }"), (String){});
    must_run(&f, "assert(brim.settings.get('icons') == 'theme')\n"
                 "assert(table.concat(brim.settings.choices('icons'), ' ') == "
                 "'theme fluent noto-emoji noto-color-emoji nerd-font oxygen')");
    open_panel(&f, &panel, &view);
    CHECK(item_with(&view, "From the theme") == item_with(&view, "Icons"));
    choose(&panel, &view, "Icons", "Oxygen");
    panel_close(&panel);
    CHECK(has(text_of(&f), "icons = \"oxygen\""));
    save(&f, S("return { theme = 'nerd-font' }"));
    CHECK(StrEq(f.config.icons.folder, S("oxygen")) && StrEq(f.config.theme, S("nerd-font")));
    open_panel(&f, &panel, &view);
    CHECK(item_with(&view, "Oxygen") == item_with(&view, "Icons"));
    choose(&panel, &view, "Icons", "From the theme");
    panel_close(&panel);
    CHECK(text_of(&f).length == 0); // Nothing to save, as brim.lua has no `icons`
    close(&f);

    // Those listed in brim.lua can be chosen again
    const String OWN_ICONS = S("return { icons = { font = 'Mine', power = 'p', volume = { muted = 'm' } } }");
    open(&f, OWN_ICONS, (String){});
    open_panel(&f, &panel, &view);
    CHECK(item_with(&view, "Those in brim.lua") == item_with(&view, "Icons"));
    choose(&panel, &view, "Icons", "From the theme");
    panel_close(&panel);
    save(&f, OWN_ICONS);
    CHECK(f.config.icons.font.length == 0 && !f.config.settings_dropped);
    open_panel(&f, &panel, &view);
    choose(&panel, &view, "Icons", "Those in brim.lua");
    panel_close(&panel);
    CHECK(text_of(&f).length == 0);
    save(&f, OWN_ICONS);
    CHECK(StrEq(f.config.icons.font, S("Mine")));
    close(&f);
}

// Dark text for a transparent bar on a bright wallpaper. Panels are not transparent.
static void test_text_color(void) {
    static PanelView view;
    const String     SOURCE = S("return { theme = 'nord', icons = 'oxygen', background = 0 }");
    Panel            panel;
    Fixture          f;
    open(&f, SOURCE, (String){});
    uint32_t text = f.config.foreground;
    must_run(&f, "assert(table.concat(brim.settings.choices('foreground'), ' ') == 'text #FFFFFF #1A1A1A')");
    open_panel(&f, &panel, &view);
    CHECK(item_with(&view, "From the theme") == item_with(&view, "Text and icons"));
    choose(&panel, &view, "Text and icons", "Dark");
    panel_close(&panel);
    save(&f, SOURCE);
    CHECK(f.config.foreground == 0xFF1A1A1A && f.config.panel.foreground == text && f.config.warning[0] == '\0');
    open_panel(&f, &panel, &view);
    CHECK(item_with(&view, "Dark") == item_with(&view, "Text and icons"));
    choose(&panel, &view, "Text and icons", "From the theme");
    panel_close(&panel);
    CHECK(text_of(&f).length == 0);
    close(&f);

    // What brim.lua has stays, and can be chosen again
    const String OWN_COLOR = S("return { icons = 'oxygen', foreground = '#FF8800', panel = { foreground = 'red' } }");
    open(&f, OWN_COLOR, (String){});
    uint32_t red = f.config.panel.foreground;
    open_panel(&f, &panel, &view);
    CHECK(item_with(&view, "#FF8800") == item_with(&view, "Text and icons"));
    choose(&panel, &view, "Text and icons", "Light");
    panel_close(&panel);
    save(&f, OWN_COLOR);
    CHECK(f.config.foreground == 0xFFFFFFFF && f.config.panel.foreground == red);
    open_panel(&f, &panel, &view);
    choose(&panel, &view, "Text and icons", "#FF8800");
    panel_close(&panel);
    CHECK(text_of(&f).length == 0);
    close(&f);
}

// Widgets that the panel has to ask something about
static void test_forms(void) {
    static PanelView view;
    const String     SOURCE =
        S("return { left = { { type = 'button', icon = 'x', panel = 'cpu' } }, center = {}, right = {} }");
    Fixture f;
    Panel   panel;
    open(&f, SOURCE, (String){});
    open_panel(&f, &panel, &view);
    PanelPlace place = panel_place(&view, item_with(&view, "Add a widget: Right"));
    CHECK(panel_click(&panel, item_with(&view, "Add a widget: Right")->action, 0));
    panel_build(&panel, &view);
    PanelPlace option = panel_place(&view, item_with(&view, "New weather"));
    CHECK(panel_scroll_to(&view, 0, 20) && panel_place(&view, item_with(&view, "New weather")).y == option.y);
    CHECK(panel_click(&panel, item_with(&view, "New weather")->action, 0));
    panel_build(&panel, &view);
    CHECK(panel_nearest(&view, place) == item_with(&view, "Town")); // Where the keyboard goes on
    CHECK(panel_edit(&panel, item_with(&view, "Town")->action, S("São \"Paulo\""), false));
    choose(&panel, &view, "Units", "°F");
    CHECK(panel_click(&panel, item_with(&view, "Add weather")->action, 0));
    panel_close(&panel);
    save(&f, SOURCE);
    const WidgetConfig *weather = &f.config.widgets[SIDE_RIGHT].items[0];
    CHECK(f.config.widgets[SIDE_RIGHT].count == 1 && StrEq(weather->type, S("weather")) && weather->clickable);
    CHECK(StrEq(weather->location, S("São \"Paulo\"")) && weather->imperial && weather->display == DISPLAY_EXTENDED);

    // Two of a kind beside the one of brim.lua, which keep apart
    open_panel(&f, &panel, &view);
    for (int i = 0; i < 2; i++) {
        choose(&panel, &view, "Add a widget: Left", "New button");
        CHECK(panel_click(&panel, item_with(&view, "Add button")->action, 0));
        panel_build(&panel, &view);
    }
    choose(&panel, &view, "Add a widget: Center", "New text");
    CHECK(panel_edit(&panel, item_with(&view, "Name")->action, S("two words"), true));
    panel_build(&panel, &view);
    must_run(&f, "assert(#brim.settings.get('widgets').center == 0)"); // It asks again
    CHECK(panel_edit(&panel, item_with(&view, "Name")->action, S("build"), true));
    panel_build(&panel, &view);
    CHECK(panel_click(&panel, item_with(&view, "Move down weather (S")->action, 0)); // Already at the end
    CHECK(panel_click(&panel, item_with(&view, "Move up weather (S")->action, 0));
    panel_close(&panel);
    save(&f, SOURCE);
    CHECK(side_is(&f.config, SIDE_LEFT, "button button button ") && side_is(&f.config, SIDE_CENTER, "text weather "));
    CHECK(StrEq(f.config.widgets[SIDE_LEFT].items[0].panel, S("cpu")));
    CHECK(StrEq(f.config.widgets[SIDE_LEFT].items[2].panel, S("power")));
    CHECK(StrEq(f.config.widgets[SIDE_CENTER].items[0].name, S("build")));

    // Without a town, only the website that finds it
    open_panel(&f, &panel, &view);
    choose(&panel, &view, "Add a widget: Right", "New weather");
    CHECK(panel_click(&panel, item_with(&view, "Add weather")->action, 0));
    panel_close(&panel);
    save(&f, SOURCE);
    CHECK(StrEq(f.config.widgets[SIDE_RIGHT].items[0].provider, S("wttr.in")));

    refuses(&f, "brim.settings.set('widgets', { left = { 'cpu', x = 1 } })", "a list or have only names");
    refuses(&f, "brim.settings.set('margin', { ['\\255'] = 1 })", "UTF-8");
    must_run(&f, "brim.settings.set('widgets', { left = { { type = 'clock', ['a \"b'] = 1, [''] = true } } })");
    CHECK(has(text_of(&f), "[{ \"\" = true, \"a \\\"b\" = 1, type = \"clock\" }]"));
    close(&f);
    rejects(S("widgets = { left = [{ x = 1 }] }"), "every widget needs a 'type'");
}

static void test_files(void) {
    wchar_t folder[MAX_PATH], path[MAX_PATH + 32], other[MAX_PATH + 32];
    Arena  *arena = arena_create(1024);
    String  text;
    CHECK(GetTempPathW(MAX_PATH, folder) > 0);
    swprintf(folder + wcslen(folder), 32, L"brim-settings-%lu", GetCurrentProcessId());
    swprintf(path, MAX_PATH + 32, L"%ls\\settings.toml", folder);
    swprintf(other, MAX_PATH + 32, L"%ls\\settings.toml.new", folder);
    CHECK(file_write(path, (String){}));                                         // Nothing there, nothing to do
    CHECK(file_write(path, S("a long first text")) && file_write(path, S("b"))); // Makes the folder
    CHECK(file_read(arena, path, 100, &text) && StrEq(text, S("b")) && file_stamp(other) == 0);
    HANDLE held = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    CHECK(held != INVALID_HANDLE_VALUE && !file_write(path, S("c")) && file_stamp(other) == 0);
    CloseHandle(held);
    CHECK(file_read(arena, path, 100, &text) && StrEq(text, S("b"))); // The old content is still whole
    CHECK(file_write(path, (String){}) && file_stamp(path) == 0);
    CHECK(RemoveDirectoryW(folder));
    ArenaFree(arena);
}

void test_settings(void) {
    test_order();
    test_changes();
    test_arrangement();
    test_damaged();
    test_panel();
    test_icons_choice();
    test_text_color();
    test_forms();
    test_files();
}
