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

static bool load_theme(Fixture *f, const wchar_t *folder, const wchar_t *path, const char *text, String source,
                       bool dark) {
    write_theme(path, text);
    return load_with(f, &(ConfigInput){ .source = source, .themes = folder, .look = { .dark = dark } }) &&
           f->config.warning[0] == '\0';
}

// Everything a theme may set, and the configuration on top of it
static void test_theme_settings(const wchar_t *folder, const wchar_t *path) {
    Fixture           f;
    static const char ALL[] = "position = 'bottom'\nheight = 40\nmargin = { left = 8, top = 4 }\npadding = 5\n"
                              "spacing = 6\nradius = 7\nbackdrop = 'mica_alt'\nbackground = 50\nforeground = 'accent'\n"
                              "hover = '#01020304'\nborder = 'red'\nborder_width = 2.5\n"
                              "font = { family = 'X', size = 15, icons = 'Y' }\n"
                              "[panel]\nbackground = 100\nradius = 3\n"
                              "[styles.all]\ndisplay = 'telltale'\npadding = 1\nicons = { high = 'a', wifi = 'w' }\n"
                              "[styles.all.high]\nborder = 'blue'\nforeground = 'blue'\n"
                              "[styles.cpu]\nicon = 'i'\nicons = { high = 'c', normal = 'n' }\n"
                              "[styles.cpu.high]\nbackground = 'red/30'\nforeground = 'red'\n"
                              "[styles.clock]\npadding = 2\n[styles.volume]\nbackground = 'red'\n";
    CHECK(load_theme(&f, folder, path, ALL,
                     S("return { theme = 'mine', left = { { type = 'cpu' }, { type = 'cpu', display = 'text',"
                       " icons = { high = 'z' } }, { type = 'clock' } } }"),
                     true));
    const Config       *config = &f.config;
    const WidgetConfig *in     = config->widgets[SIDE_LEFT].items;
    CHECK(config->bottom && config->height == 40 && config->margin.left == 8 && config->margin.right == 0);
    CHECK(config->padding == 5 && config->spacing == 6 && config->radius == 7 && config->border_width == 2.5f);
    CHECK(config->backdrop == BACKDROP_MICA_ALT && config->background == 0x7F141A24 && config->hover == 0x01020304);
    CHECK(StrEq(config->font_family, S("X")) && config->font_size == 15 && StrEq(config->icon_font, S("Y")));
    CHECK(config->panel.radius == 3 && config->panel.border_width == 1 && config->overridden[0] == '\0');
    CHECK(in[0].display == DISPLAY_TELLTALE && in[0].display_styled && StrEq(in[0].icon, S("i")));
    CHECK(in[1].display == DISPLAY_TEXT && !in[1].display_styled && in[2].padding == 2 && in[0].padding == 1);
    CHECK(in[0].icon_count == 3 && in[1].icon_count == 3 && in[2].icon_count == 2 && in[2].icons[0].for_all);
    for (size_t i = 0; i < 3; i++) { // The icon of the type wins over that for all, and the widget's own over both
        CHECK(!StrEq(in[0].icons[i].status, S("high")) ||
              (StrEq(in[0].icons[i].icon, S("c")) && StrEq(in[1].icons[i].icon, S("z")) && !in[0].icons[i].for_all));
    }
    CHECK(in[0].look_count == 1 && StrEq(in[0].looks[0].status, S("high")) && !in[0].looks[0].for_all);
    CHECK(in[0].looks[0].foreground == 0xFFF87171 && in[0].looks[0].background == 0x4CF87171);
    CHECK(in[0].looks[0].border == 0xFF60A5FA && in[2].looks[0].foreground == 0xFF60A5FA && in[2].looks[0].for_all);
    unload(&f);

    CHECK(load_theme(&f, folder, path, ALL,
                     S("return { theme = 'mine', position = 'top', backdrop = 'none', styles = { cpu = { high = {"
                       " background = 'green' } } }, left = { { type = 'cpu' } } }"),
                     true));
    CHECK(!config->bottom && config->backdrop == BACKDROP_NONE);
    CHECK(strcmp(config->overridden, "position, backdrop") == 0);
    in = config->widgets[SIDE_LEFT].items;
    CHECK(in[0].looks[0].background == 0xFF4ADE80 && in[0].looks[0].foreground == 0xFFF87171);
    unload(&f);
    write_theme(path, "[styles.cpu.high]\ncolour = 1\n");
    CHECK(load_with(&f, &(ConfigInput){ .source = S("return { theme = 'mine' }"), .themes = folder }));
    CHECK(strstr(f.config.warning, "'theme.styles.cpu.high.colour'") != nullptr);
    unload(&f);
}

static void test_inheritance(const wchar_t *folder, const wchar_t *path) {
    Fixture       f;
    wchar_t       other[MAX_PATH + 16];
    const Config *config = &f.config;
    String        mine   = S("return { theme = 'mine' }");
    // The colors and the look of Nord with one other color. A variant wins over the rest of its own theme.
    static const char CHILD[] = "inherits = 'nord'\nradius = 9\n[colors]\nbase = '#010203'\n[light]\nradius = 2\n"
                                "[light.colors]\nbase = '#F0F0F0'\n[dark]\nheight = 44\n";
    CHECK(load_theme(&f, folder, path, CHILD, mine, true));
    CHECK(config->background == 0xEF010203 && config->foreground == 0xFFECEFF4 && config->radius == 9);
    CHECK(config->height == 44 && config->panel.accent == 0xFF88C0D0 && config->panel.radius == 8);
    unload(&f);
    CHECK(load_theme(&f, folder, path, CHILD, mine, false));
    CHECK(config->background == 0xEFF0F0F0 && config->radius == 2 && config->height == 32);
    unload(&f);

    // From another one of the user, which has a variant and a margin
    swprintf(other, MAX_PATH + 16, L"%ls\\nord.toml", folder);
    write_theme(other, "inherits = 'nord'\nmargin = { left = 5, top = 5 }\nspacing = 1\n[dark]\nspacing = 2\n"
                       "[styles.cpu.high]\nborder = 'red'\n");
    CHECK(load_theme(&f, folder, path,
                     "inherits = 'nord'\nmargin = { right = 3 }\n[styles.cpu.high]\nforeground = 'nord15'\n",
                     S("return { theme = 'mine', left = { { type = 'cpu' } } }"), true));
    CHECK(config->margin.left == 0 && config->margin.right == 3 && config->spacing == 2);
    CHECK(config->widgets[SIDE_LEFT].items[0].looks[0].border == 0xFFBF616A);
    CHECK(config->widgets[SIDE_LEFT].items[0].looks[0].foreground == 0xFFB48EAD);
    unload(&f);

    write_theme(other, "inherits = 'mine'\n");
    rejects_theme(folder, path, "inherits = 'nord'", "inherits from too many others");
    CHECK(DeleteFileW(other));
    rejects_theme(folder, path, "inherits = 'mine'", "there is no theme 'mine'");
    rejects_theme(folder, path, "inherits = 'none'", "there is no theme 'none'");
    rejects_theme(folder, path, "inherits = 5", "'theme.inherits' must be a string");
    rejects_theme(folder, path, "light = 5", "'theme.light' must be a table");
    write_theme(path, "[light.dark]\nradius = 1\n");
    CHECK(load_with(&f, &(ConfigInput){ .source = mine, .themes = folder }) &&
          strstr(config->warning, "'theme.dark'") != nullptr);
    unload(&f);
}

// Damaged themes must be refused or loaded, never crash
static void test_damaged_themes(const wchar_t *folder, const wchar_t *path) {
    static const char GOOD[] =
        "inherits = 'nord'\nheight = 40\nmargin = { left = 1.5 }\n[colors]\na = '#102030'\n"
        "[dark.styles.cpu.high]\nborder = \"a/50\"\n[styles.cpu]\nicons = { high = '\\u0041' }\n";
    static char deep[100000];
    uint32_t    random = 54321;
    Fixture     f;
    for (int round = 0; round < 500; round++) {
        char text[sizeof(GOOD)];
        memcpy(text, GOOD, sizeof(GOOD));
        for (int change = 0; change < 3; change++) {
            random                                   = random * 1664525 + 1013904223;
            text[(random >> 8) % (sizeof(GOOD) - 1)] = (char)(random >> 24);
        }
        write_theme(path, text);
        load_with(&f, &(ConfigInput){ .source = S("return { theme = 'mine' }"), .themes = folder, .look.dark = true });
        unload(&f);
    }
    memcpy(deep, "a = ", 4);
    memset(deep + 4, '[', sizeof(deep) - 5);
    rejects_theme(folder, path, deep, "the theme 'mine': (line 1)");
    for (size_t i = 0; i + 2 < sizeof(deep); i += 2) {
        memcpy(deep + i, "a.", 2);
    }
    rejects_theme(folder, path, deep, "the theme 'mine': (line 1)");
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

    // `system` follows Windows, and any color may be the accent color
    WindowsLook night = { .dark = true, .accent = 0xFF123456 };
    CHECK(load_with(&f, &(ConfigInput){ .source = S("return { theme = 'system' }"), .look = night }));
    CHECK(f.config.foreground == 0xFFFFFFFF && f.config.hover == 0x1FFFFFFF && f.config.panel.accent == 0xFF123456);
    unload(&f);
    CHECK(load_with(&f, &(ConfigInput){ .source = S("return { colors = { mine = 'windows_accent/50' },"
                                                    " background = 'windows_accent', foreground = 'mine' }"),
                                        .look   = night }));
    CHECK(f.config.background == 0xFF123456 && f.config.foreground == 0x7F123456 && f.config.warning[0] == '\0');
    unload(&f);

    wchar_t folder[MAX_PATH], path[MAX_PATH + 16], other[MAX_PATH + 16];
    CHECK(GetTempPathW(MAX_PATH - 32, folder) > 0);
    swprintf(folder + wcslen(folder), 32, L"brim-themes-%lu", GetCurrentProcessId());
    swprintf(path, MAX_PATH + 16, L"%ls\\mine.toml", folder);
    CHECK(CreateDirectoryW(folder, nullptr));
    write_theme(path, "\xEF\xBB\xBF" // As Notepad may save it
                      "background = 'sea'\r\nheight = 50\r\n[colors]\r\nsea = '#102030' # deep\r\n");
    CHECK(load_with(&f, &(ConfigInput){ .source = S("return { theme = 'mine', height = 20 }"), .themes = folder }));
    CHECK(f.config.background == 0xFF102030 && f.config.height == 20 && f.config.warning[0] == '\0');
    unload(&f);
    CHECK(theme_list(arena, folder, names) == count + 1 && StrEq(names[count], S("mine")));
    CHECK(load_with(&f, &(ConfigInput){ .source = S("return { theme = 'mine' }"), // Another one is tried
                                        .themes = folder,
                                        .theme  = S("nord") }));
    CHECK(StrEq(f.config.theme, S("nord")) && f.config.height == 32);
    unload(&f);
    test_theme_settings(folder, path);
    test_inheritance(folder, path);

    // Themes set only the look
    write_theme(path, "left = []\nhover = '#102030'\nauto_hide = true\n");
    CHECK(load_with(&f, &(ConfigInput){ .source = S("return { theme = 'mine' }"), .themes = folder }));
    CHECK(strstr(f.config.warning, "'theme.left'") != nullptr && f.config.widgets[SIDE_LEFT].count == 2);
    CHECK(strstr(f.config.warning, "'theme.auto_hide'") != nullptr && !f.config.auto_hide);
    unload(&f);
    rejects_theme(folder, path, "height = 40\nradius = \n", "the theme 'mine': (line 2)");
    rejects_theme(folder, path, "height = 2026-12-24\n", "(line 1) no setting is a date");
    rejects_theme(folder, path, "height = 5000", "'theme.height' must be between");
    rejects_theme(folder, path, "return { height = 40 }", "the theme 'mine': (line 1)");
    rejects_theme(folder, path, "[colors]\na = 'b'", "'theme.colors.a' must look like");
    rejects_theme(folder, path, "backdrop = 'fog'", "'theme.backdrop' must be");
    rejects_theme(folder, path, "position = 'left'", "'theme.position' must be");
    rejects_theme(folder, path, "", "there is no theme 'mine'");
    CHECK(!load_with(&f, &(ConfigInput){ .source = S("return { theme = '..\\\\brim' }"), .themes = folder }));
    CHECK(strstr(f.error, "there is no theme") != nullptr);
    unload(&f);
    test_damaged_themes(folder, path);

    // Those of older versions were Lua files
    CHECK(DeleteFileW(path));
    swprintf(other, MAX_PATH + 16, L"%ls\\mine.lua", folder);
    rejects_theme(folder, other, "return {}", "rewrite mine.lua as mine.toml");
    CHECK(DeleteFileW(other) && RemoveDirectoryW(folder));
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
    CHECK(load(&f, S("return { radius = 12, backdrop = 'acrylic' }")) && f.config.radius == 12 &&
          f.config.backdrop == BACKDROP_ACRYLIC && f.config.warning[0] == '\0');
    unload(&f);
    CHECK(load(&f, S("return { backdrop = 'glass', blur = true }")) && f.config.backdrop == BACKDROP_GLASS);
    CHECK(strstr(f.config.warning, "'blur'") != nullptr); // The name it had before 1.0
    unload(&f);
    rejects(S("return { backdrop = 'blur' }"), "'backdrop' must be");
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
                     " panel = { accent = 'sea/50', radius = 3, control = 'sea', focus = '#112233' },"
                     " styles = { all = { padding = 4, radius = 9, border = 'sea' }, cpu = { padding = 6 } },"
                     " left = { { type = 'cpu' }, { type = 'cpu', padding = 7 }, { type = 'clock' } } }")));
    const WidgetConfig *in = f.config.widgets[SIDE_LEFT].items;
    CHECK(in[0].padding == 6 && in[0].radius == 9 && in[0].border == 0xFF102030 && in[0].border_width == 1);
    CHECK(in[1].padding == 7 && in[2].padding == 4 && f.config.warning[0] == '\0');
    CHECK(f.config.border == 0xFF102030 && f.config.border_width == 2 && f.config.panel.accent == 0x7F102030);
    CHECK(f.config.panel.radius == 3 && f.config.panel.background == 0);
    CHECK(f.config.panel.control == 0xFF102030 && f.config.panel.focus == 0xFF112233);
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
    CHECK(load(&f, S("return { left = { { type = 'systray' }, { type = 'systray', show = 'pinned' },"
                     " { type = 'systray', show = 'all' }, { type = 'systray', show = 'none' } } }")));
    const WidgetConfig *trays = f.config.widgets[SIDE_LEFT].items;
    CHECK(trays[0].show == SHOW_PINNED && trays[1].show == SHOW_PINNED && trays[2].show == SHOW_ALL);
    CHECK(trays[3].show == SHOW_NONE && f.config.warning[0] == '\0');
    unload(&f);
    rejects(S("return { left = { { type = 'systray', show = 'some' } } }"),
            "'left[1].show' must be \"pinned\", \"all\" or \"none\"");
    rejects(S("return { left = { { type = 'systray', show = '' } } }"), "'left[1].show' must be");
    rejects(S("return { left = { { type = 'cpu', display = 'big' } } }"), "'left[1].display' must be");
    rejects(S("return { left = { { type = 'cpu', display = '' } } }"), "'left[1].display' must be");
    rejects(S("return { left = { { type = 'cpu', clickable = 1 } } }"), "'left[1].clickable' must be a boolean");
    rejects(S("return { left = { { type = 'cpu', icons = { 'x' } } } }"), "'left[1].icons' must contain texts");
    rejects(S("return { left = { { type = 'cpu', icons = { high = 5 } } } }"), "'left[1].icons' must contain texts");
    rejects(
        S("local t = {}; for i = 1, 41 do t['i' .. i] = 'x' end; return { left = { { type = 'cpu', icons = t } } }"),
        "has more than 40");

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
    CHECK(f.config.taskbar == TASKBAR_SHOW);
    unload(&f);
    CHECK(load(&f, S("return { taskbar = 'hidden' }")) && f.config.taskbar == TASKBAR_HIDDEN);
    unload(&f);
    CHECK(load(&f, S("return { taskbar = 'auto_hide' }")) && f.config.taskbar == TASKBAR_AUTO_HIDE);
    unload(&f);
    rejects(S("return { taskbar = 'gone' }"), "'taskbar' must be");
    CHECK(load(&f, S("return {}")));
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
