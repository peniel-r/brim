#include "panels/panel.h"
#include "script/runtime.h"
#include "script/theme.h"
#include "test.h"
#include "widgets/widget.h"

#include "lauxlib.h"

#include <math.h>
#include <string.h>

// The modules and themes in `examples`, as someone would use them: from a folder. mate runs the tests in the project's.

typedef struct {
    Arena   *arena;
    Script   script;
    Runtime *runtime;
    Config   config;
    Widget   widget;
    Panel    panel;
    bool     has_widget, has_panel;
    char     error[512];
} Fixture;

static PanelView g_view;

// Instead of files, programs, websites, Windows and time
static const char PRELUDE[] =
    "files, ran, asked, events, timers, now, saved = {}, {}, {}, {}, {}, 1000000, {}\n"
    "os.time = function() return now end\n"
    "io.open = function(path, mode)\n"
    "  if mode == 'w' then\n"
    "    local parts = {}\n"
    "    return { write = function(_, ...) for _, part in ipairs({ ... }) do parts[#parts + 1] = part end end,\n"
    "             close = function() files[path] = table.concat(parts) end }\n"
    "  end\n"
    "  if not files[path] then return nil, 'no such file' end\n"
    "  return { lines = function() return files[path]:gmatch('[^\\n]+') end, close = function() end }\n"
    "end\n"
    "brim.run = function(target) ran[#ran + 1] = target end\n"
    "brim.exec = function(command, back) asked[#asked + 1] = { command, back } end\n"
    "brim.fetch = brim.exec\n"
    "brim.on = function(event, f) events[event] = f end\n"
    "brim.every = function(_, f) timers[#timers + 1] = f; return #timers end\n"
    "brim.after = brim.every\n"
    "brim.cancel = function(timer) timers[timer] = nil end\n"
    "brim.media = { get = function() return song end, send = function(what) sent = what end,\n"
    "  cover = function() return cover end }\n"
    "brim.audio = { get = function() return audio end, set = function(new) for k, v in pairs(new) do audio[k] = v end "
    "end }\n"
    "brim.windows = { get = function() return window end }\n"
    "function answer(result) table.remove(asked, 1)[2](result) end\n";

static void must_run(Fixture *f, const char *source) {
    if (!script_load(&f->script, s((char *)source), "=test", f->error, sizeof(f->error)) ||
        !script_call(&f->script, 0, 0, 1000, f->error, sizeof(f->error))) {
        fprintf(stderr, "%s\n%s\n", source, f->error);
        exit(1);
    }
}

static float measure(String text, bool) {
    return (float)text.length * 7;
}

static void rebuild(Fixture *f) {
    panel_build(&f->panel, &g_view);
    for (size_t i = 0; i < g_view.count; i++) { // A mistake would be shown there
        if (strstr(g_view.items[i].text, ".lua:") != nullptr) {
            fprintf(stderr, "%s\n", g_view.items[i].text);
            exit(1);
        }
    }
}

// `use` is a brim.lua. Its first widget on the right is the one to test, if there is any.
static void open(Fixture *f, const char *use, const char *panel) {
    static char           source[8192];
    static SettingsWidget widgets[32];
    *f = (Fixture){ .arena = arena_create(1024) };
    CHECK(script_open(&f->script, 4 * 1024 * 1024));
    f->runtime = runtime_open(&f->script, &(RuntimeHost){ .modules      = L"examples\\modules",
                                                          .themes       = L"examples\\themes",
                                                          .widgets      = widgets,
                                                          .widget_count = widget_list(widgets, 32) });
    int length = snprintf(source, sizeof(source), "%s%s", PRELUDE, use);
    CHECK(length > 0 && (size_t)length < sizeof(source));
    if (!config_load(&f->config, &f->script, f->arena,
                     &(ConfigInput){ .source = str_view(source, (size_t)length), .themes = L"examples\\themes" },
                     f->error, sizeof(f->error)) ||
        f->config.warning[0] != '\0') {
        fprintf(stderr, "%s\n%s%s\n", use, f->error, f->error[0] == '\0' ? f->config.warning : "");
        exit(1);
    }
    runtime_start(f->runtime);
    f->has_widget = f->config.widgets[SIDE_RIGHT].count > 0;
    if (f->has_widget) {
        CHECK(widget_init(&f->widget, &f->config.widgets[SIDE_RIGHT].items[0], &(WidgetHost){}, f->error,
                          sizeof(f->error)));
        widget_tick(&f->widget, &f->script, nullptr, 0, 1000);
    }
    PanelSource found;
    CHECK(panel_find(&f->config.panels, s((char *)panel), &found) && found.config != nullptr);
    CHECK(panel_open(&f->panel, &found, &(PanelHost){ .script = &f->script, .measure = measure }));
    rebuild(f);
}

static void close(Fixture *f) {
    panel_close(&f->panel);
    if (f->has_widget) {
        widget_destroy(&f->widget);
    }
    CHECK(lua_gettop(f->script.L) == 0);
    script_close(&f->script);
    CHECK(f->script.used == 0);
    runtime_close(f->runtime);
    ArenaFree(f->arena);
}

static void shows(Fixture *f, const char *text, const char *status) {
    widget_wake(&f->widget);
    widget_tick(&f->widget, &f->script, nullptr, 0, 1000);
    const char *found = f->widget.type->statuses.items[f->widget.status].name;
    String      shown = str_view(f->widget.texts[0].data, f->widget.texts[0].length);
    if (!StrEq(shown, s((char *)text)) || strcmp(found, status) != 0) {
        fprintf(stderr, "expected '%s' (%s), found '" STR_FMT "' (%s)\n", text, status, STR_ARG(shown), found);
        exit(1);
    }
}

static const PanelItem *find(const char *label, bool reacts) {
    char text[256];
    for (size_t i = 0; i < g_view.count; i++) {
        const PanelItem *item = &g_view.items[i];
        if ((item->action != 0 || !reacts) &&
            ((panel_describe(&g_view, i, text, sizeof(text)) && strstr(text, label) != nullptr) ||
             strstr(item->text, label) != nullptr)) {
            return item;
        }
    }
    return nullptr;
}

static void sees(const char *label) {
    if (find(label, false) == nullptr) {
        fprintf(stderr, "the panel does not show '%s'\n", label);
        exit(1);
    }
}

static int action_of(const char *label) {
    const PanelItem *item = find(label, true);
    if (item == nullptr) {
        fprintf(stderr, "nothing reacts that is called '%s'\n", label);
        exit(1);
    }
    return item->action;
}

static bool press(Fixture *f, const char *label) {
    bool open = panel_click(&f->panel, action_of(label), 0.5f);
    rebuild(f);
    return open;
}

static bool type(Fixture *f, const char *label, const char *text, bool enter) {
    bool open = panel_edit(&f->panel, action_of(label), s((char *)text), enter);
    rebuild(f);
    return open;
}

static void test_pomodoro(void) {
    Fixture f;
    open(&f, "require('pomodoro') return { right = { { type = 'pomodoro', display = 'extended', clickable = true } } }",
         "pomodoro");
    shows(&f, "25 min", "idle");
    must_run(&f, "assert(#timers == 0)"); // Nothing wakes the computer
    CHECK(press(&f, "Start"));
    must_run(&f, "now = now + 61; timers[1]()");
    shows(&f, "23:59", "focus");
    CHECK(press(&f, "Pause"));
    must_run(&f, "now = now + 500; assert(#timers == 0)");
    shows(&f, "23:59", "paused");
    CHECK(press(&f, "Go on"));
    must_run(&f, "now = now + 24 * 60; timers[1]()");
    shows(&f, "Break?", "over");
    rebuild(&f);
    sees("1 round so far");
    CHECK(widget_alerts(&f.widget, f.widget.status) && press(&f, "Go on by itself") && press(&f, "Start"));
    shows(&f, "5:00", "rest");
    must_run(&f, "now = now + 300; timers[1]()");
    shows(&f, "25:00", "focus");
    CHECK(press(&f, "Stop") && press(&f, "Focus in minutes") && press(&f, "45"));
    shows(&f, "45 min", "idle");
    close(&f);
}

static void test_todo(void) {
    Fixture f;
    open(&f, "require('todo') return { right = { { type = 'todo', display = 'extended' } } }", "todo");
    shows(&f, "0", "done");
    CHECK(type(&f, "New task", " water the plants ", true) && type(&f, "New task", "  ", true) &&
          type(&f, "New task", "write", true));
    shows(&f, "2", "open");
    CHECK(press(&f, "water the plants"));
    shows(&f, "1", "open");
    must_run(&f, "local path, text = next(files)\n"
                 "assert(path:find('brim\\\\todo.md', 1, true) and text == '- [ ] write\\n- [x] water the plants\\n')");
    rebuild(&f);
    CHECK(press(&f, "Remove what is done") && find("water", false) == nullptr);
    must_run(&f, "files[next(files)] = 'something else\\n- [ ] from another program\\n'");
    shows(&f, "1", "open");
    rebuild(&f);
    sees("from another program");
    close(&f);
}

static void test_git(void) {
    Fixture f;
    open(&f, "require('git') return { right = { { type = 'git', folder = 'C:\\\\code\\\\brim' } } }", "git");
    sees("Nothing is known yet");
    shows(&f, "\u2026", "clean");
    must_run(&f, "assert(#asked == 1 and asked[1][1].folder == 'C:\\\\code\\\\brim')\n"
                 "answer({ ok = true, text = '## main...origin/main [ahead 1, behind 2]\\r\\n M src/a.c\\r\\n?? "
                 "new.txt\\r\\n' })");
    shows(&f, "main  2  \u21911  \u21932", "changed");
    rebuild(&f);
    sees("src/a.c");
    sees("new.txt");
    CHECK(press(&f, "Look again"));
    must_run(&f, "answer({ ok = true, text = '## No commits yet on trunk\\n' })");
    shows(&f, "trunk", "clean");
    must_run(&f, "now = now + 15");
    shows(&f, "trunk", "clean"); // Until the answer comes
    must_run(&f, "answer({ ok = true, text = '## HEAD (no branch)\\n' .. ('?? file\\n'):rep(300) })");
    shows(&f, "detached  300", "changed");
    rebuild(&f);
    sees("and 200 more");
    CHECK(!press(&f, "Open folder"));
    must_run(&f, "assert(ran[1] == 'C:\\\\code\\\\brim'); now = now + 15");
    shows(&f, "detached  300", "changed");
    must_run(&f, "answer({ ok = false, error = 'not found' })");
    shows(&f, "no repository", "failed");
    close(&f);
}

static void test_player(void) {
    Fixture f;
    open(&f,
         "require('player') audio = { level = 0.5, muted = false }\n"
         "return { right = { { type = 'player', display = 'extended', clickable = true, cover = true } } }",
         "player");
    CHECK(f.widget.texts[0].length == 0); // Hidden while nothing plays
    sees("Nothing is playing");
    must_run(&f, "song = { title = 'Song', artist = 'Band', playing = true }; events.media()");
    CHECK(runtime_refreshes(f.runtime, S("player")));
    shows(&f, "Song  \u00b7  Band", "playing");
    rebuild(&f);
    CHECK(find("Cover", false) == nullptr);
    must_run(&f, "cover = 'media:cover/3'");
    shows(&f, "Song  \u00b7  Band", "playing");
    CHECK(StrEq(f.widget.image, S("media:cover/3")));
    rebuild(&f);
    CHECK(find("Cover", false) != nullptr && find("Cover", false)->width == 80);
    CHECK(press(&f, "Next") && press(&f, "Mute"));
    must_run(&f, "assert(sent == 'next' and audio.muted); audio.level = 0.99");
    char error[128] = {};
    widget_mouse(&f.widget, &(WidgetContext){ .script = &f.script },
                 &(MouseInput){ .action = MOUSE_SCROLL, .steps = 3 }, error, sizeof(error));
    must_run(&f, "assert(audio.level == 1 and not audio.muted); audio = nil"); // No output
    rebuild(&f);
    CHECK(find("Volume", true) == nullptr && error[0] == '\0');
    close(&f);
}

static void test_launcher(void) {
    Fixture f;
    open(&f, "require('launcher').add('My notes', 'C:\\\\notes') return { right = {} }", "launcher");
    CHECK(type(&f, "Name of a program", "note", false) && find("Notepad", true)->y < find("My notes", true)->y);
    CHECK(!type(&f, "Name of a program", "note", true)); // Closes
    CHECK(!press(&f, "Calculator") && type(&f, "Name of a program", "a&b c", false));
    CHECK(find("Calculator", true) == nullptr && !press(&f, "Search the web"));
    must_run(&f, "assert(ran[1] == 'notepad.exe' and ran[2] == 'calc.exe' and ran[3]:find('q=a%26b%20c', 1, true))");
    CHECK(!type(&f, "Name of a program", "", true));
    must_run(&f, "assert(#ran == 4)");
    close(&f);
}

static void test_currency(void) {
    Fixture f;
    open(&f, "require('currency') return { right = { { type = 'currency', clickable = true } } }", "currency");
    must_run(&f, "assert(#asked == 1 and asked[1][1]:find('base=EUR')); answer({ ok = false, error = 'offline' })");
    shows(&f, "no rate", "offline");
    must_run(&f, "assert(#asked == 0); now = now + 300; timers[1]()");
    shows(&f, "no rate", "offline");
    must_run(&f, "answer({ ok = true, text = '{\"date\":\"2026-12-24\",\"rates\":{\"USD\":1.25}}' })");
    shows(&f, "EUR/USD 1.25", "known");
    rebuild(&f);
    CHECK(type(&f, "Amount", "2,6", false));
    sees("3.25 USD");
    CHECK(type(&f, "Amount", "x", false));
    sees("Not a number");
    CHECK(type(&f, "Amount", "10", false) && press(&f, "Swap"));
    must_run(&f, "assert(asked[1][1]:find('base=USD')); answer({ ok = true, text = '{\"rates\":{\"EUR\":0.8}}' })");
    rebuild(&f);
    sees("8.00 EUR");
    shows(&f, "EUR/USD 1.25", "known"); // The widget keeps its own
    close(&f);
}

static void test_theme_picker(void) {
    Fixture f;
    open(&f,
         "hour = 12; local date = os.date\n"
         "os.date = function(format, ...) return format == '*t' and { hour = hour } or date(format, ...) end\n"
         "require('theme_picker').schedule({ day = 'parchment', night = 'aurora', from = 7, to = 19 })\n"
         "return { theme = 'nord', right = { { type = 'theme_picker' } } }",
         "theme_picker");
    shows(&f, "nord", "theme");
    CHECK(press(&f, "ember") && runtime_wants_theme(f.runtime));
    must_run(&f, "assert(brim.settings.get('theme') == 'ember'); timers[1]()");
    must_run(&f, "assert(brim.settings.get('theme') == 'parchment'); hour = 19; timers[2]()");
    must_run(&f, "assert(brim.settings.get('theme') == 'aurora')");
    CHECK(press(&f, "As in brim.lua"));
    must_run(&f, "assert(brim.settings.get('theme') == 'nord')");
    close(&f);
}

static void test_screentime(void) {
    Fixture f;
    open(&f, "require('screentime') return { right = { { type = 'screentime' } } }", "screentime");
    sees("Nothing yet");
    must_run(&f, "window = { app = 'Code', title = '' }; events.windows(); now = now + 45\n"
                 "window = { app = 'msedge', title = '' }; events.windows(); now = now + 30\n"
                 "window = { app = 'LockApp', title = '' }; events.windows(); now = now + 60; timers[1]()\n"
                 "window = { app = 'Code', title = '' }; events.windows(); now = now + 9000; timers[1]()"); // Sleep
    shows(&f, "1 min", "counting");
    rebuild(&f);
    CHECK(find("Code", false)->y < find("msedge", false)->y && find("LockApp", false) == nullptr);
    must_run(&f, "for _ = 1, 62 do now = now + 60; timers[1]() end");
    shows(&f, "1 h 03", "counting");
    CHECK(press(&f, "Start again"));
    shows(&f, "0 min", "counting");
    close(&f);
}

static float luminance(uint32_t color) {
    float sum = 0;
    for (int i = 0; i < 3; i++) {
        static const float WEIGHTS[] = { 0.0722f, 0.7152f, 0.2126f }; // Blue comes first
        float              part      = (float)(color >> (8 * i) & 0xFF) / 255;
        sum += WEIGHTS[i] * (part <= 0.04045f ? part / 12.92f : powf((part + 0.055f) / 1.055f, 2.4f));
    }
    return sum;
}

static float contrast(uint32_t a, uint32_t b) {
    float one = luminance(a), other = luminance(b);
    return (fmaxf(one, other) + 0.05f) / (fminf(one, other) + 0.05f);
}

static void test_theme(String name, bool dark) {
    static const struct {
        char *color;
        float least; // As the WCAG ask for text, and for large text and signs
    } COLORS[]        = { { "text", 7 },   { "muted", 4.5f }, { "accent", 4.5f }, { "red", 3 },   { "orange", 3 },
                          { "yellow", 3 }, { "green", 3 },    { "blue", 3 },      { "purple", 3 } };
    char   error[256] = {}, source[128];
    Script script;
    Config config;
    Arena *arena  = arena_create(1024);
    int    length = snprintf(source, sizeof(source), "return { theme = '" STR_FMT "' }", STR_ARG(name));
    CHECK(script_open(&script, 4 * 1024 * 1024));
    bool ok = config_load(&config, &script, arena,
                          &(ConfigInput){ .source = str_view(source, (size_t)length),
                                          .themes = L"examples\\themes",
                                          .look   = { .dark = dark } },
                          error, sizeof(error));
    if (!ok || config.warning[0] != '\0') {
        fprintf(stderr, STR_FMT ": %s%s\n", STR_ARG(name), error, ok ? config.warning : "");
        exit(1);
    }
    uint32_t base = palette_color(&config.colors, S("base"), 0);
    CHECK(base != 0 && palette_color(&config.colors, S("surface"), 0) != 0);
    for (size_t i = 0; i < sizeof(COLORS) / sizeof(COLORS[0]); i++) {
        float found = contrast(palette_color(&config.colors, s(COLORS[i].color), base), base);
        if (found < COLORS[i].least) {
            fprintf(stderr, STR_FMT ": %s has a contrast of only %.1f\n", STR_ARG(name), COLORS[i].color,
                    (double)found);
            exit(1);
        }
    }
    script_close(&script);
    ArenaFree(arena);
}

static void test_example_themes(void) {
    String names[THEMES_MAX], built_in[THEMES_MAX];
    Arena *arena = arena_create(1024);
    size_t count = theme_list(arena, L"examples\\themes", names), others = theme_list(arena, nullptr, built_in);
    CHECK(count == others + 13); // Also: none of them replaces a built-in one
    for (size_t i = 0; i < count; i++) {
        bool ours = true;
        for (size_t k = 0; k < others; k++) {
            ours = ours && !StrEq(names[i], built_in[k]);
        }
        if (ours) {
            test_theme(names[i], true);
            test_theme(names[i], false);
        }
    }
    ArenaFree(arena);
}

void test_examples(void) {
    test_pomodoro();
    test_todo();
    test_git();
    test_player();
    test_launcher();
    test_currency();
    test_theme_picker();
    test_screentime();
    test_example_themes();
}
