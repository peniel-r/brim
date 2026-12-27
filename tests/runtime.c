#include "base/log.h"
#include "panels/panel.h"
#include "platform/curl.h"
#include "platform/file.h"
#include "platform/task.h"
#include "script/runtime.h"
#include "test.h"
#include "widgets/widget.h"

#include "lauxlib.h"

#include <objbase.h>
#include <string.h>

constexpr UINT MESSAGE = WM_APP + 7;

typedef struct {
    Arena   *arena;
    Script   script;
    Runtime *runtime;
    Config   config;
    HWND     window;
    char     error[256];
} Fixture;

static wchar_t g_folder[MAX_PATH]; // With modules

int test_as_program(int argc, char **argv) {
    if (strcmp(argv[1], "wait") == 0) {
        printf("before");
        fflush(stdout);
        Sleep(60000);
    } else if (strcmp(argv[1], "much") == 0) {
        for (size_t i = 0; i < TASK_MAX_BYTES / 16 + 1; i++) {
            printf("0123456789abcdef");
        }
    } else if (strcmp(argv[1], "code page") == 0) {
        putchar(0xA4); // ñ in the code pages 437 and 850
    }
    for (int i = 2; i < argc; i++) {
        printf("<%s>", argv[i]);
    }
    return strcmp(argv[1], "fail") == 0 ? 3 : 0;
}

static bool open_with(Fixture *f, String source, bool check) {
    *f        = (Fixture){ .arena = arena_create(1024) };
    f->window = CreateWindowExW(0, L"STATIC", L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, nullptr, nullptr);
    CHECK(f->window != nullptr && script_open(&f->script, 4 * 1024 * 1024));
    f->runtime = runtime_open(
        &f->script,
        &(RuntimeHost){ .window = f->window, .message = MESSAGE, .timer = 1, .modules = g_folder, .check = check });
    CHECK(f->runtime != nullptr);
    if (!config_load(&f->config, &f->script, f->arena, &(ConfigInput){ .source = source }, f->error,
                     sizeof(f->error))) {
        return false;
    }
    runtime_start(f->runtime);
    return true;
}

static void open(Fixture *f, String source) {
    if (!open_with(f, source, false)) {
        fprintf(stderr, "%s\n", f->error);
        exit(1);
    }
}

static void close(Fixture *f) {
    CHECK(lua_gettop(f->script.L) == 0);
    script_close(&f->script);
    CHECK(f->script.used == 0);
    runtime_close(f->runtime);
    DestroyWindow(f->window);
    ArenaFree(f->arena);
}

static void rejects(String source, const char *reason) {
    Fixture f;
    bool    ok = open_with(&f, source, false);
    if (ok || strstr(f.error, reason) == nullptr) {
        fprintf(stderr, "expected '%s' in: %s\n", reason, f.error);
        exit(1);
    }
    close(&f);
}

// Whether a Lua expression is true
static bool is(Fixture *f, const char *expression) {
    char source[512], error[256];
    int  length = snprintf(source, sizeof(source), "return %s", expression);
    if (!script_load(&f->script, str_view(source, (size_t)length), "=test", error, sizeof(error)) ||
        !script_call(&f->script, 0, 1, 1000, error, sizeof(error))) {
        fprintf(stderr, "%s\n", error);
        return false;
    }
    bool result = lua_toboolean(f->script.L, -1);
    lua_pop(f->script.L, 1);
    return result;
}

// Handles messages until the expression is true. False after ten seconds.
static bool wait_until(Fixture *f, const char *expression) {
    uint64_t end = GetTickCount64() + 10000;
    while (!is(f, expression)) {
        MSG message;
        if (GetTickCount64() > end) {
            return false;
        }
        MsgWaitForMultipleObjects(0, nullptr, FALSE, 100, QS_ALLINPUT);
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
            if (message.hwnd == f->window && message.message == MESSAGE) {
                runtime_wake(f->runtime, message.wParam, f->error, sizeof(f->error));
            } else if (message.hwnd == f->window && message.message == WM_TIMER) {
                runtime_tick(f->runtime, f->error, sizeof(f->error));
            } else {
                DispatchMessageW(&message);
            }
        }
    }
    return true;
}

static void write_module(const wchar_t *name, const char *text) {
    wchar_t path[MAX_PATH + 32];
    swprintf(path, MAX_PATH + 32, L"%ls\\%ls", g_folder, name);
    FILE *file = _wfopen(path, L"wb");
    CHECK(file != nullptr);
    fputs(text, file);
    fclose(file);
}

static void remove_modules(void) {
    static const wchar_t *const NAMES[] = { L"one.lua", L"broken.lua", L"group\\two.lua", L"group\\init.lua" };
    wchar_t                     path[MAX_PATH + 32];
    for (size_t i = 0; i < 4; i++) {
        swprintf(path, MAX_PATH + 32, L"%ls\\%ls", g_folder, NAMES[i]);
        DeleteFileW(path);
    }
    swprintf(path, MAX_PATH + 32, L"%ls\\group", g_folder);
    RemoveDirectoryW(path);
    RemoveDirectoryW(g_folder);
}

static void test_modules(void) {
    Fixture  f;
    wchar_t  path[MAX_PATH + 32];
    uint64_t empty = file_stamp_tree(g_folder, L".lua");
    swprintf(path, MAX_PATH + 32, L"%ls\\group", g_folder);
    CHECK(CreateDirectoryW(path, nullptr));
    CHECK(empty == 0 && file_stamp_tree(g_folder, L".lua") == 0);
    write_module(L"one.lua", "count = (count or 0) + 1; return { n = 1 }");
    uint64_t first = file_stamp_tree(g_folder, L".lua");
    write_module(L"group\\two.lua", "return 2");
    write_module(L"group\\init.lua", "return require('brim') == brim");
    write_module(L"broken.lua", "local = 1");
    CHECK(first != 0 && file_stamp_tree(g_folder, L".lua") != first); // Also in folders below

    open(&f, S("a = require('one').n + require('one').n + require('group.two'); b = require('group'); return {}"));
    CHECK(is(&f, "a == 4 and b and count == 1")); // Loaded once
    close(&f);
    rejects(S("require('broken')"), "modules\\broken.lua:1:");
    rejects(S("require('missing')"), "there is no modules\\missing.lua");
    rejects(S("require('../one')"), "cannot be the name of a module");
    rejects(S("require('C:/one')"), "cannot be the name of a module");
}

static bool tick(Widget *widget, Fixture *f, const char *expected) {
    widget_wake(widget);
    widget_tick(widget, &f->script, nullptr, 0, 1000);
    bool same = StrEq(str_view(widget->texts[0].data, widget->texts[0].length), s((char *)expected));
    if (!same) {
        fprintf(stderr, "expected '%s', got '" STR_FMT "'\n", expected, (int)widget->texts[0].length,
                widget->texts[0].data);
    }
    return same;
}

static void test_widget_types(void) {
    Fixture           f;
    Widget            widget;
    char              error[256], text[64];
    static const char SOURCE[] =
        "brim.widget('focus', { label = 'Focus', panel = 'focus', interval = 5, settings = { minutes = 25, sound = "
        "true },"
        "  statuses = { { name = 'idle', icon = 'i' }, { name = 'over', icon = 'o', alert = true } },"
        "  on_click = function(button) clicked = button end,"
        "  update = function(own) seen = own; return result or { text = own.minutes .. 'm', extended = 'long',"
        "    status = state, widest = '99m' } end })\n"
        "brim.panel('focus', { build = function() return { { text = 'theirs' } } end })\n"
        "brim.widget('cpu', { update = function() return 'mine' end })\n"
        "return { styles = { focus = { padding = 9, over = { background = '#112233' } } }, left = {"
        "  { type = 'focus', minutes = 50, name = 'f' }, { type = 'focus', display = 'extended', clickable = true },"
        "  { type = 'cpu' } } }";
    open(&f, str_view(SOURCE, sizeof(SOURCE) - 1));
    CHECK(f.config.warning[0] == '\0' && f.config.widgets[SIDE_LEFT].count == 3);
    const WidgetConfig *configs = f.config.widgets[SIDE_LEFT].items;
    CHECK(widget_init(&widget, &configs[0], &(WidgetHost){}, error, sizeof(error)));
    CHECK(widget.interval_ms == 5000 && configs[0].padding == 9 && tick(&widget, &f, "50m"));
    CHECK(is(&f, "seen.minutes == 50 and seen.sound == true and seen.name == 'f' and seen.display == 'text'"));
    CHECK(widget.status == 0 && widget_look(&widget, widget.status) == nullptr && widget.widest.length == 3);
    widget_mouse(&widget, &(WidgetContext){ .script = &f.script }, &(MouseInput){ .action = MOUSE_RIGHT }, error,
                 sizeof(error));
    CHECK(is(&f, "clicked == 'right'"));
    CHECK(is(&f, "(function() state = 'over'; return true end)()") && tick(&widget, &f, "50m"));
    CHECK(widget.status == 1 && widget_look(&widget, widget.status)->background == 0xFF112233);
    CHECK(is(&f, "(function() state = 'gone'; return true end)()"));
    size_t logged = log_count();
    CHECK(tick(&widget, &f, "error: 'update' returned the status 'gone', which is not in 'statuses'"));
    CHECK(tick(&widget, &f, "error: 'update' returned the status 'gone', which is not in 'statuses'"));
    CHECK(log_count() == logged + 1); // Not again and again
    CHECK(is(&f, "(function() result = { text = {} }; return true end)()"));
    CHECK(tick(&widget, &f, "error: 'update' returned a 'text' that is not a text"));
    CHECK(is(&f, "(function() result = 'plain'; return true end)()") && tick(&widget, &f, "plain"));
    widget_destroy(&widget);

    CHECK(is(&f, "(function() result = nil; state = nil; return true end)()"));
    CHECK(widget_init(&widget, &configs[1], &(WidgetHost){}, error, sizeof(error)) && tick(&widget, &f, "long"));
    CHECK(StrEq(widget_panel(&widget), S("focus")) && StrEq(widget_icon(&widget, 1), S("o")));
    CHECK(StrEq(str_view(text, widget_describe(&widget, 0, text, sizeof(text))), S("Focus, long")));
    CHECK(is(&f, "seen.minutes == 25 and seen.display == 'extended'"));
    widget_destroy(&widget);
    CHECK(widget_init(&widget, &configs[2], &(WidgetHost){}, error, sizeof(error)) && tick(&widget, &f, "mine"));
    widget_destroy(&widget); // One of ours was replaced

    PanelSource source;
    CHECK(panel_find(&f.config.panels, S("focus"), &source) && source.type == &PANEL_LUA);
    CHECK(!is(&f, "brim.widget('late', { update = print })") && lua_gettop(f.script.L) == 0);
    close(&f);

    open(&f, S("brim.panel('p', { build = print, width = 100 }); "
               "return { panels = { p = { build = print, width = 200 } } }"));
    CHECK(f.config.panels.count == 1 && f.config.panels.items[0].width == 200); // The own file wins
    close(&f);
    open(&f, S("brim.widget('a', { update = print, nope = 1 }); return { left = { { type = 'a', b = 1 } } }"));
    CHECK(strstr(f.config.warning, "'a.nope'") != nullptr && strstr(f.config.warning, "'left[1].b'") != nullptr);
    close(&f);
    rejects(S("brim.widget('a', {}); return {}"), "'a.update' is missing");
    rejects(S("brim.widget('a')"), "table expected");
    rejects(S("brim.widget('a', { update = print, statuses = { 'x' } }); return {}"), "a.statuses");
    rejects(S("brim.widget('a', { update = print, statuses = { { name = 'x' } } }); return {}"), "a.statuses[1].");
    rejects(
        S("brim.widget('a', { update = print, settings = { n = 1 } }); return { left = { { type = 'a', n = 'x' } } }"),
        "'left[1].n' must be a number");
}

static void test_timers(void) {
    Fixture f;
    open(&f, S("n, m = 0, 0; brim.after(0, function() n = n + 1 end); id = brim.every(0.1, function() m = m + 1 end)\n"
               "brim.cancel(brim.after(0, function() never = true end)); brim.cancel(nil); return {}"));
    CHECK(wait_until(&f, "n == 1 and m >= 3"));
    CHECK(
        is(&f, "(function() brim.cancel(id); m = 0; brim.after(0.3, function() done = true end); return true end)()"));
    CHECK(wait_until(&f, "done") && is(&f, "m == 0 and n == 1 and not never") && f.error[0] == '\0');
    // One that fails is not called again
    CHECK(is(&f, "(function() brim.every(0.1, function() m = m + 1; error('oops') end)\n"
                 "brim.after(0.5, function() over = true end); return true end)()"));
    CHECK(wait_until(&f, "over") && is(&f, "m == 1") && strstr(f.error, "oops") != nullptr);
    // One that starts itself again waits for the next round
    f.error[0] = '\0';
    CHECK(
        is(&f, "(function() m = 0; function again() m = m + 1; brim.after(0, again) end; again(); return true end)()"));
    CHECK(wait_until(&f, "m > 3") && f.error[0] == '\0');
    close(&f);
    rejects(S("brim.every(0, print)"), "must be 0.1 seconds");
    rejects(S("brim.after(0/0, print)"), "must be 0 seconds");
    rejects(S("for i = 1, 100 do brim.after(1, print) end"), "more than 64 timers");
}

static void test_events(void) {
    Fixture f;
    open(&f, S("n = 0; brim.on('power', function() n = n + 1 end); brim.on('power', function() error('oops') end)\n"
               "brim.on('weather', function() n = 100 end); return {}"));
    service_notify(SERVICE_POWER);
    CHECK(wait_until(&f, "n > 0") && is(&f, "n == 1") && strstr(f.error, "oops") != nullptr);
    CHECK(!runtime_wants_refresh(f.runtime) && is(&f, "(function() brim.refresh('a'); return true end)()"));
    CHECK(runtime_refreshes(f.runtime, S("a")) && !runtime_refreshes(f.runtime, S("b")));
    CHECK(is(&f, "(function() brim.refresh(); return true end)()") && runtime_refreshes(f.runtime, S("b")));
    runtime_refreshed(f.runtime);
    CHECK(!runtime_wants_refresh(f.runtime));
    f.script.showing = true; // Or it would go on for ever
    CHECK(is(&f, "not pcall(brim.refresh)"));
    // Whatever this computer has
    CHECK(is(&f, "type(brim.power.get().plugged) == 'boolean' and type(brim.notifications.get()) == 'number'"));
    CHECK(is(&f, "type(brim.network.get() or {}) == 'table' and type(brim.media.get() or {}) == 'table'"));
    CHECK(is(&f, "(brim.media.cover() or 'media:cover/1'):find('^media:cover/%d+$') == 1"));
    CHECK(is(&f, "type(brim.windows.get() or {}) == 'table' and brim.weather.get() == nil"));
    close(&f);
    rejects(S("brim.on('nope', print)"), "there is no event 'nope'");
    rejects(S("brim.on('tray', print)"), "there is no event 'tray'"); // Only for widgets and panels
    rejects(S("brim.media.send('nope')"), "nope");
    service_notify(SERVICE_POWER); // Nobody is left
}

static void test_json(void) {
    Fixture f;
    open(&f, S("a = brim.json('{\"a\":[1,2.5,\"x\\\\u00f1\\\\n\",true,null,{}],\"b\":-3}'); return {}"));
    CHECK(is(&f, "a.a[1] == 1 and math.type(a.a[1]) == 'integer' and a.a[2] == 2.5 and a.a[3] == 'x\xC3\xB1\\n'"));
    CHECK(is(&f, "a.a[4] == true and a.a[5] == nil and next(a.a[6]) == nil and a.b == -3"));
    CHECK(is(&f, "brim.json('3') == 3 and brim.json('{') == nil and select(2, brim.json('')) ~= nil"));
    CHECK(is(
        &f, "brim.json(('['):rep(1000)) == nil and brim.json('\"' .. ('x'):rep(100000) .. '\"') == ('x'):rep(100000)"));
    close(&f);
}

static bool quotes(const char *argument, const wchar_t *expected) {
    wchar_t command[64] = L"a";
    return program_add_argument(command, 64, s((char *)argument)) && wcscmp(command, expected) == 0;
}

static void test_programs(void) {
    CHECK(quotes("b", L"a b") && quotes("", L"a \"\"") && quotes("b c", L"a \"b c\"") && quotes("b\\", L"a b\\"));
    CHECK(quotes("b c\\", L"a \"b c\\\\\"") && quotes("b\\\"c", L"a \"b\\\\\\\"c\""));
    wchar_t small[8] = L"a";
    CHECK(!program_add_argument(small, 8, S("1234567")) && !program_add_argument(small, 8, S("1 34567")));

    // This program again, which prints what it gets
    char    path[MAX_PATH * 3], source[MAX_PATH * 3 + 200];
    wchar_t wide[MAX_PATH];
    Fixture f;
    CHECK(GetModuleFileNameW(nullptr, wide, MAX_PATH) > 0);
    CHECK(WideCharToMultiByte(CP_UTF8, 0, wide, -1, path, sizeof(path), nullptr, nullptr) > 0);
    int length = snprintf(source, sizeof(source),
                          "exe = [[%s]]; function run(args) args[0] = nil; table.insert(args, 1, exe)\n"
                          "  r = nil; brim.exec(args, function(result) r = result end); return true end\n"
                          "return {}",
                          path);
    open(&f, str_view(source, (size_t)length));
    CHECK(is(&f, "run({ 'echo', '', 'a b', [[c\\]], [[d \"e\\\" f\\]], '%PATH%', 7 })") && wait_until(&f, "r"));
    CHECK(is(&f, "r.ok and r.code == 0 and r.error == nil and r.text == [[<><a b><c\\><d \"e\\\" f\\><%PATH%><7>]]"));
    CHECK(is(&f, "run({ 'fail', 'x' })") && wait_until(&f, "r") &&
          is(&f, "not r.ok and r.code == 3 and r.text == '<x>'"));
    CHECK(is(&f, "run({ 'wait', timeout = 1 })") && wait_until(&f, "r"));
    CHECK(is(&f, "not r.ok and r.error == 'it took too long' and r.text == 'before' and r.code == nil"));
    CHECK(is(&f, "run({ 'much' })") && wait_until(&f, "r") && is(&f, "not r.ok and r.error:find('1 MB')"));
    if (GetOEMCP() == 437 || GetOEMCP() == 850) {
        CHECK(is(&f, "run({ 'code page' })") && wait_until(&f, "r") && is(&f, "r.text == '\xC3\xB1'"));
    }
    CHECK(is(
        &f, "(function() r = nil; brim.exec({ 'no-such-program-at-all' }, function(x) r = x end); return true end)()"));
    CHECK(wait_until(&f, "r") && is(&f, "not r.ok and r.error == 'the program cannot be started'"));
    CHECK(is(&f, "run({ 'echo', folder = [[C:\\]] })") && wait_until(&f, "r") && is(&f, "r.ok"));
    CHECK(is(&f, "(function() r = nil; brim.exec({ exe, 'echo' }, function() r = 1; error('oops') end)\n"
                 "return true end)()"));
    CHECK(wait_until(&f, "r") && strstr(f.error, "oops") != nullptr);
    CHECK(is(&f, "run({ 'wait' })")); // Still runs when the script ends, which must not wait for it
    uint64_t start = GetTickCount64();
    close(&f);
    CHECK(GetTickCount64() - start < 2000);

    rejects(S("brim.exec({})"), "must name a program");
    rejects(S("brim.exec({ 'a', {} })"), "argument 2 must be a text");
    rejects(S("brim.exec({ 'a.CMD. ', 'b' })"), "batch files");
    rejects(S("brim.exec({ 'a', timeout = 0 })"), "'timeout'");
    rejects(S("brim.exec({ 'a', folder = 1 })"), "'folder' must be a string");
    rejects(S("brim.exec({ 'a', ('b'):rep(9000) })"), "too long");
    rejects(S("os.execute('dir')"), "os.execute would hold up the bar");
    rejects(S("io.popen('dir')"), "io.popen would hold up the bar");
}

static void test_fetch(void) {
    CHECK(curl_accepts(S("https://a.b/c?d=%20&e=[1]")) && curl_accepts(S("HTTP://a")));
    CHECK(!curl_accepts(S("https://")) && !curl_accepts(S("file:///c:/x")) && !curl_accepts(S("-o x")));
    CHECK(!curl_accepts(S("https://a b")) && !curl_accepts(S("https://a\"")) && !curl_accepts(S("https://a\\")));
    CHECK(!curl_accepts(S("https://a\n")) && !curl_accepts(S("https://\u00f1")) && !curl_accepts(S("")));
    rejects(S("brim.fetch('ftp://a')"), "must start with http");
    Fixture f; // brimc check starts nothing
    CHECK(open_with(&f,
                    S("brim.fetch('https://example.com', print); brim.exec({ 'no-such-program' }, print)\n"
                      "brim.run('no-such-program'); return {}"),
                    true));
    close(&f);
}

// The example shows that a module can do what the built-in widget does
static void test_example(void) {
    static const char SOURCE[] = {
#embed "../examples/modules/openmeteo.lua"
    };
    // Instead of the web
    static const char ANSWERS[] =
        "local asked, town, day = {}, '{\"results\":[{\"name\":\"Cologne\",\"latitude\":50.9,\"longitude\":7}]}',\n"
        "  '{\"current\":{\"temperature_2m\":-3.4,\"weather_code\":71},\"daily\":{\"time\":[\"2026-12-24\"],'\n"
        "  .. '\"weather_code\":[95],\"temperature_2m_max\":[1.6],\"temperature_2m_min\":[-4]}}'\n"
        "brim.fetch = function(url, back) asked[#asked + 1] = { url, back } end\n"
        "function answer(ok) local url, back = table.unpack(table.remove(asked, 1))\n"
        "  back({ ok = ok, text = ok and (url:find('geocoding') and town or day) or '' }); return url end\n";
    static const char USE[] =
        "return { right = { { type = 'openmeteo', place = 'K\u00f6ln', display = 'extended', clickable = true } } }";
    static char source[sizeof(SOURCE) + sizeof(USE) + sizeof(ANSWERS) + 8];
    char        error[256];
    Widget      widget;
    Fixture     f;
    PanelSource panel;
    int         length = snprintf(source, sizeof(source), "%s%.*s\n%s", ANSWERS, (int)sizeof(SOURCE), SOURCE, USE);
    open(&f, str_view(source, (size_t)length));
    CHECK(f.config.warning[0] == '\0');
    CHECK(widget_init(&widget, &f.config.widgets[SIDE_RIGHT].items[0], &(WidgetHost){}, error, sizeof(error)));
    CHECK(tick(&widget, &f, "\u2026") && is(&f, "answer(false):find('name=K%C3%B6ln', 1, true)"));
    CHECK(runtime_refreshes(f.runtime, S("openmeteo")) && tick(&widget, &f, "no weather") &&
          widget_alerts(&widget, widget.status));
    CHECK(is(&f, "(function() local time = os.time; os.time = function() return time() + 60 end; return true end)()"));
    CHECK(tick(&widget, &f, "no weather") && is(&f, "answer(true) and answer(true):find('latitude=50.90')"));
    CHECK(tick(&widget, &f, "-3\u00b0  Snow") && StrEq(widget_icon(&widget, widget.status), S("weather.snow")));
    CHECK(!widget_alerts(&widget, widget.status) && panel_find(&f.config.panels, widget_panel(&widget), &panel));
    CHECK(is(&f, "not pcall(answer, true)")); // It asked no more than that
    widget_destroy(&widget);
    close(&f);
}
void test_runtime(void) {
    wchar_t temp[MAX_PATH];
    CHECK(SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)));
    CHECK(GetTempPathW(MAX_PATH, temp) > 0);
    swprintf(g_folder, MAX_PATH, L"%lsbrim-modules-%lu", temp, GetCurrentProcessId());
    CHECK(CreateDirectoryW(g_folder, nullptr));
    test_modules();
    test_widget_types();
    test_timers();
    test_events();
    test_json();
    test_programs();
    test_fetch();
    test_example();
    remove_modules();
    CoUninitialize();
}
