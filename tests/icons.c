#include "script/icons.h"
#include "script/config.h"
#include "test.h"

#include <string.h>
#include <windows.h>

// The names in themes and configurations; docs/themes.md promises that they stay. Add new ones here, but never rename
// or remove one.
static const char NAMES[] =
    "up down left right check close undo refresh delete edit search error download list calendar clock palette globe "
    "computer folder terminal calculator tasks settings power lock sleep sign_out restart speaker play pause stop "
    "previous next "
    "battery.empty battery.low battery.half battery.high battery.full battery.charging cpu.normal cpu.high "
    "media.playing media.paused memory.normal memory.high network.wifi network.wifi_limited network.ethernet "
    "network.ethernet_limited network.other network.offline notifications.waiting volume.muted volume.low "
    "volume.medium volume.high weather.clear_day weather.clear_night weather.partly_day weather.partly_night "
    "weather.cloudy weather.fog weather.rain weather.snow weather.thunder weather.unknown wmstack.split "
    "wmstack.columns wmstack.main wmstack.grid wmstack.uniwindow wmstack.custom ";

typedef struct {
    Script script;
    Config config;
    Arena *arena;
} Fixture;

static void load(Fixture *f, const ConfigInput *input) {
    char error[256] = {};
    f->arena        = arena_create(1024);
    CHECK(script_open(&f->script, 4 * 1024 * 1024));
    if (!config_load(&f->config, &f->script, f->arena, input, error, sizeof(error))) {
        fprintf(stderr, "%s\n", error);
        exit(1);
    }
}

static void unload(Fixture *f) {
    script_close(&f->script);
    ArenaFree(f->arena);
}

static bool finds(const Fixture *f, String icon, String own_font, String text, String font) {
    Icon found = icons_find(&f->config.icons, icon, own_font);
    return StrEq(found.text, text) && StrEq(found.font, font);
}

static void test_list(void) {
    size_t count = 0;
    for (const char *name = NAMES; *name != '\0'; count++) {
        size_t length = strcspn(name, " ");
        CHECK(StrEq(icons_name(count), str_view(name, length)));
        CHECK(!StrEq(icons_name(count), S("font")) && !StrEq(icons_name(count), S("files"))); // Settings beside them
        name += length + 1;
    }
    CHECK(icons_name(count).length == 0);
}

// Windows 10 has only one of the two fonts
static void test_glyphs(const wchar_t *font) {
    Fixture f;
    load(&f, &(ConfigInput){});
    HDC     dc     = CreateCompatibleDC(nullptr);
    HFONT   handle = CreateFontW(20, 0, 0, 0, 0, 0, 0, 0, DEFAULT_CHARSET, 0, 0, 0, 0, font);
    HGDIOBJ old    = SelectObject(dc, handle);
    wchar_t face[LF_FACESIZE];
    GetTextFaceW(dc, LF_FACESIZE, face);
    for (size_t i = 0; wcscmp(face, font) == 0 && icons_name(i).length > 0; i++) {
        WideString wide  = str_to_wide(f.arena, icons_find(&f.config.icons, icons_name(i), (String){}).text);
        WORD       glyph = 0xFFFF;
        CHECK(wcslen(wide.data) == 1 && GetGlyphIndicesW(dc, wide.data, 1, &glyph, GGI_MARK_NONEXISTING_GLYPHS) == 1);
        if (glyph == 0xFFFF) {
            fprintf(stderr, "%ls has no '%s'\n", font, icons_name(i).data);
            exit(1);
        }
    }
    SelectObject(dc, old);
    DeleteObject(handle);
    DeleteDC(dc);
    unload(&f);
}

static void test_find(void) {
    Fixture f;
    String  fluent = S(ICONS_WINDOWS), old = S(ICONS_FALLBACK);
    load(&f, &(ConfigInput){});
    CHECK(finds(&f, S("power"), S(""), S("\uE7E8"), fluent) && finds(&f, S("power"), old, S("\uE7E8"), old));
    CHECK(finds(&f, S("volume.muted"), S("Mine"), S("\uE74F"), fluent)); // Its codes mean something else in that font
    CHECK(finds(&f, S("\uE7E8"), S("Mine"), S("\uE7E8"), S("Mine")) && finds(&f, S("muted"), S(""), S("muted"), S("")));
    unload(&f);

    load(&f, &(ConfigInput){ .source = S("return { font = { icons = 'Mine' } }") });
    CHECK(finds(&f, S("power"), S(""), S("\uE7E8"), fluent) && finds(&f, S("x"), S(""), S("x"), S("")));
    unload(&f);
    load(&f, &(ConfigInput){ .source = S("return { font = { icons = 'Segoe MDL2 Assets' } }") });
    CHECK(finds(&f, S("power"), S(""), S("\uE7E8"), old) && !icons_need_font(&f.config.icons));
    unload(&f);

    load(&f, &(ConfigInput){ .source = S("return { icons = { font = 'Mine', power = 'p', up = '', volume = { muted = "
                                         "'m' }, sun = 's', cpu = { hot = 'h' } } }") });
    CHECK(finds(&f, S("power"), S("Other"), S("p"), S("Mine")) &&
          finds(&f, S("volume.muted"), S(""), S("m"), S("Mine")));
    CHECK(finds(&f, S("up"), S(""), S("\uE70E"), fluent) && finds(&f, S("volume.low"), S(""), S("\uE993"), fluent));
    CHECK(icons_need_font(&f.config.icons) && strstr(f.config.warning, "'icons.sun'") != nullptr &&
          strstr(f.config.warning, "'icons.cpu.hot'") != nullptr);
    unload(&f);
}

static void test_layers(void) {
    Fixture f;
    String  symbols = S("Symbols Nerd Font");
    // On top of a theme: one more icon keeps the others, but another font does not fit them
    load(&f, &(ConfigInput){ .source = S("return { theme = 'nerd-font', icons = { power = 'p' } }") });
    CHECK(finds(&f, S("power"), S(""), S("p"), symbols) && finds(&f, S("lock"), S(""), S("\U000F033E"), symbols));
    unload(&f);
    load(&f, &(ConfigInput){ .source = S("return { theme = 'nerd-font', icons = { font = 'Mine', power = 'p' } }") });
    CHECK(finds(&f, S("power"), S(""), S("p"), S("Mine")) &&
          finds(&f, S("lock"), S(""), S("\uE72E"), S(ICONS_WINDOWS)));
    unload(&f);
}

// The same for a theme that inherits
static void test_inheritance(void) {
    wchar_t folder[MAX_PATH], path[MAX_PATH + 16];
    Fixture f;
    CHECK(GetTempPathW(MAX_PATH - 40, folder) > 0);
    swprintf(folder + wcslen(folder), 40, L"brim-icons-%lu", GetCurrentProcessId());
    CHECK(CreateDirectoryW(folder, nullptr));
    swprintf(path, MAX_PATH + 16, L"%ls\\mine.toml", folder);
    static const char *const FONTS[] = { "", "font = 'Mine'\n" };
    for (size_t i = 0; i < 2; i++) {
        FILE *file = _wfopen(path, L"wb");
        CHECK(file != nullptr);
        fprintf(file, "inherits = 'nerd-font'\n[icons]\n%spower = 'p'\n", FONTS[i]);
        fclose(file);
        load(&f, &(ConfigInput){ .source = S("return { theme = 'mine' }"), .themes = folder });
        CHECK(f.config.warning[0] == '\0');
        CHECK(finds(&f, S("power"), S(""), S("p"), i == 0 ? S("Symbols Nerd Font") : S("Mine")));
        CHECK(finds(&f, S("lock"), S(""), i == 0 ? S("\U000F033E") : S("\uE72E"),
                    i == 0 ? S("Symbols Nerd Font") : S(ICONS_WINDOWS)));
        unload(&f);
    }
    CHECK(DeleteFileW(path) && RemoveDirectoryW(folder));
}

static void test_themes(void) {
    static const struct {
        char *source, *font;
        bool  complete; // Has an icon for every name
    } THEMES[] = { { "return { theme = 'fluent', font = { icons = 'Mine' } }", ICONS_WINDOWS, false },
                   { "return { theme = 'noto-emoji' }", "Noto Emoji", false },
                   { "return { theme = 'noto-color-emoji' }", "Noto Color Emoji", false },
                   { "return { theme = 'nerd-font' }", "Symbols Nerd Font", true } };
    for (size_t t = 0; t < sizeof(THEMES) / sizeof(THEMES[0]); t++) {
        Fixture f;
        load(&f, &(ConfigInput){ .source = s(THEMES[t].source) });
        CHECK(f.config.warning[0] == '\0' && StrEq(f.config.icons.font, s(THEMES[t].font)));
        CHECK(StrEq(icons_find(&f.config.icons, S("power"), S("")).font, S(ICONS_WINDOWS)) == !THEMES[t].complete);
        for (size_t i = 0; THEMES[t].complete && icons_name(i).length > 0; i++) {
            CHECK(StrEq(icons_find(&f.config.icons, icons_name(i), S("")).font, s(THEMES[t].font)));
        }
        unload(&f);
    }
}

static bool fails(String source, const char *part) {
    Fixture f;
    char    error[256] = {};
    f.arena            = arena_create(1024);
    CHECK(script_open(&f.script, 4 * 1024 * 1024));
    bool failed = !config_load(&f.config, &f.script, f.arena, &(ConfigInput){ .source = source }, error, sizeof(error));
    unload(&f);
    return failed && strstr(error, part) != nullptr;
}

static bool has_file(unsigned size, String name) {
    wchar_t path[MAX_PATH];
    swprintf(path, MAX_PATH, L"icons\\oxygen\\%u\\%.*hs.svg", size, (int)name.length, name.data);
    return GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES;
}

static void test_files(void) {
    Fixture f;
    load(&f, &(ConfigInput){ .source = S("return { theme = 'oxygen' }") });
    CHECK(f.config.warning[0] == '\0' && StrEq(f.config.icons.folder, S("oxygen")) &&
          !icons_need_font(&f.config.icons));
    for (size_t i = 0; icons_name(i).length > 0; i++) {
        Icon   found = icons_find(&f.config.icons, icons_name(i), S(""));
        String file  = icons_file(&f.config.icons, found.file);
        if (StrEq(icons_name(i), S("calculator"))) { // Oxygen has none
            CHECK(found.file == 0 && file.length == 0 && StrEq(found.font, S(ICONS_WINDOWS)));
        } else if (found.file == 0 || found.text.length > 0 || !has_file(22, file) || !has_file(32, file)) {
            fprintf(stderr, "oxygen has no '%s'\n", icons_name(i).data);
            exit(1);
        }
    }
    CHECK(finds(&f, S("\uE7E8"), S("Mine"), S("\uE7E8"), S("Mine")) && icons_file(&f.config.icons, 1000).length == 0);
    unload(&f);

    // On top of the theme: one more file keeps the others, but a font does not fit them, nor they it
    load(&f, &(ConfigInput){ .source = S("return { theme = 'oxygen', icons = { power = 'mine' } }") });
    CHECK(StrEq(icons_file(&f.config.icons, icons_find(&f.config.icons, S("power"), S("")).file), S("mine")) &&
          icons_find(&f.config.icons, S("lock"), S("")).file != 0);
    unload(&f);
    load(&f, &(ConfigInput){ .source = S("return { theme = 'oxygen', icons = { font = 'Mine', power = 'p' } }") });
    CHECK(finds(&f, S("power"), S(""), S("p"), S("Mine")) && icons_find(&f.config.icons, S("lock"), S("")).file == 0);
    unload(&f);
    load(&f, &(ConfigInput){ .source = S("return { theme = 'nerd-font', icons = { files = 'a', power = 'p' } }") });
    CHECK(icons_find(&f.config.icons, S("power"), S("")).file != 0 && !icons_need_font(&f.config.icons) &&
          finds(&f, S("lock"), S(""), S("\uE72E"), S(ICONS_WINDOWS)));
    unload(&f);

    // A theme may come from a stranger, and must not make Brim open other files or ask other computers
    CHECK(fails(S("return { icons = { files = '..' } }"), "'icons.files' must be the name"));
    CHECK(fails(S("return { icons = { files = '//server/share' } }"), "'icons.files' must be the name"));
    CHECK(fails(S("return { icons = { files = 'a', power = '../b' } }"), "'icons.power' must be the name"));
    CHECK(fails(S("return { icons = { files = 'a', cpu = { high = 'C:b' } } }"), "'icons.cpu.high' must be the name"));
    CHECK(fails(S("return { theme = 'oxygen', icons = { power = 'a\\\\b' } }"), "'icons.power' must be the name"));
    CHECK(fails(S("return { icons = { files = 'a', font = 'b' } }"), "not both"));
}

static bool has_size(float drawing, unsigned folder, uint32_t pixels) {
    IconSize size = icons_size(drawing);
    return size.folder == folder && size.pixels == pixels;
}

static void test_sizes(void) {
    CHECK(has_size(14.9f, 22, 22) && has_size(16, 22, 22) && has_size(20, 22, 22)); // Up to 125 %
    CHECK(has_size(24, 32, 32) && has_size(28, 32, 32) && has_size(32, 22, 44));    // 150, 175 and 200 %
    CHECK(has_size(48, 22, 66) && has_size(52, 32, 64) && has_size(64, 22, 88) && has_size(8, 22, 11));
    CHECK(has_size(0, 22, 1));
}

void test_icons(void) {
    test_list();
    test_glyphs(TEXT(ICONS_WINDOWS));
    test_glyphs(TEXT(ICONS_FALLBACK));
    test_find();
    test_layers();
    test_inheritance();
    test_themes();
    test_files();
    test_sizes();
}
