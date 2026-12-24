#include "app/commands.h"

#include "app/app.h"
#include "app/draw.h"
#include "app/events.h"
#include "app/input.h"
#include "app/popup.h"
#include "app/view.h"
#include "base/json.h"
#include "base/log.h"
#include "platform/process.h"
#include "platform/startup.h"
#include "script/theme.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

[[gnu::format(printf, 2, 3)]] static void answer(IpcRequest *request, const char *format, ...) {
    va_list args;
    va_start(args, format);
    int n = vsnprintf(request->reply, request->cap, format, args);
    va_end(args);
    if (n < 0 || (size_t)n >= request->cap) {
        n = snprintf(request->reply, request->cap, "{\"ok\":false,\"error\":\"the reply is too long\"}\n");
    }
    request->length = (size_t)n;
}

static void answer_error(IpcRequest *request, char *error) {
    answer(request, "{\"ok\":false,\"error\":%s}\n", json_quote(g_app.scratch, s(error)).data);
    arena_clear(&g_app.scratch);
}

static void command_stats(IpcRequest *request) {
    ProcessUsage usage = process_usage();
    answer(request,
           "{\"ok\":true,\"version\":\"" BRIM_VERSION "\",\"private_kb\":%zu,\"working_set_kb\":%zu,"
           "\"cpu_cycles\":%llu,\"lua_kb\":%zu,\"bars\":%zu,\"widgets\":%zu,\"redraws\":%llu,"
           "\"redraw_us\":%llu,\"startup_us\":%llu}\n",
           usage.private_bytes / 1024, usage.working_set_bytes / 1024, usage.cpu_cycles,
           g_app.active->script.used / 1024, g_app.bar_count, g_app.active->count, g_app.redraws,
           g_app.redraws > 0 ? g_app.redraw_us / g_app.redraws : 0, g_app.startup_us);
}

static void command_reload(IpcRequest *request) {
    char error[ERROR_CAP] = {};
    g_app.theme[0]        = '\0';
    if (!app_reload(true, error, sizeof(error))) {
        answer_error(request, error);
    } else if (g_app.active->config.warning[0] != '\0') {
        answer(request, "{\"ok\":true,\"warning\":%s}\n",
               json_quote(g_app.scratch, s(g_app.active->config.warning)).data);
        arena_clear(&g_app.scratch);
    } else {
        answer(request, "{\"ok\":true}\n");
    }
}

static void command_check(IpcRequest *request) {
    char message[ERROR_CAP];
    if (!app_check(message, sizeof(message))) {
        answer_error(request, message);
    } else if (message[0] != '\0') {
        answer(request, "{\"ok\":true,\"warning\":%s}\n", json_quote(g_app.scratch, s(message)).data);
        arena_clear(&g_app.scratch);
    } else {
        answer(request, "{\"ok\":true}\n");
    }
}

// As many of the latest lines as fit into the reply
static void command_log(IpcRequest *request) {
    String lines  = S("");
    size_t length = sizeof("{\"ok\":true,\"lines\":[]}\n");
    for (size_t i = log_count(); i > 0; i--) {
        String line = json_quote(g_app.scratch, log_line(i - 1));
        length += line.length + 1;
        if (length >= request->cap) {
            break;
        }
        lines = lines.length > 0 ? F(g_app.scratch, STR_FMT "," STR_FMT, STR_ARG(line), STR_ARG(lines)) : line;
    }
    answer(request, "{\"ok\":true,\"lines\":[" STR_FMT "]}\n", STR_ARG(lines));
    arena_clear(&g_app.scratch);
}

static void command_set(IpcRequest *request) {
    String      rest  = str_trim(str_view(request->command.data + 3, request->command.length - 3));
    const char *space = memchr(rest.data, ' ', rest.length);
    String      name  = str_view(rest.data, space != nullptr ? (size_t)(space - rest.data) : rest.length);
    String      text  = str_trim(str_view(name.data + name.length, rest.length - name.length));
    bool        found = false;
    if (!str_is_utf8(rest)) {
        answer_error(request, "the text is not valid UTF-8");
        return;
    }
    for (size_t i = 0; name.length > 0 && i < g_app.active->count; i++) {
        Widget *widget = &g_app.active->items[i].widget;
        if (StrEq(widget->config->name, name)) {
            found = widget_set(widget, text) || found;
        }
    }
    if (!found) {
        answer_error(request, "there is no 'text' widget with this name");
        return;
    }
    if (g_app.renderer != nullptr) {
        draw_update(false);
    }
    answer(request, "{\"ok\":true}\n");
}

// The bar on the monitor of the active window
static size_t active_bar(void) {
    HWND     window  = GetForegroundWindow();
    HMONITOR monitor = window != nullptr ? MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST) : nullptr;
    for (size_t i = 0; i < g_app.bar_count; i++) {
        if (MonitorFromWindow(g_app.bars[i].window, MONITOR_DEFAULTTONEAREST) == monitor) {
            return i;
        }
    }
    return 0;
}

static void command_panel(IpcRequest *request) {
    String      name = str_trim(str_view(request->command.data + 5, request->command.length - 5));
    PanelSource source;
    if (!panel_find(&g_app.active->config.panels, name, &source)) {
        answer_error(request, "there is no panel with this name");
        return;
    }
    size_t      bar   = active_bar();
    const Item *item  = nullptr;
    const void *owner = popup_owner();
    for (size_t i = 0; bar < g_app.bar_count && item == nullptr && i < g_app.active->count; i++) {
        const Item *candidate = &g_app.active->items[i];
        item = candidate->width[bar] > 0 && StrEq(widget_panel(&candidate->widget), name) ? candidate : nullptr;
    }
    popup_close();
    if (owner == nullptr || owner != (item != nullptr ? (const void *)item : source.type)) {
        if (bar >= g_app.bar_count) {
            answer_error(request, "there is no bar to show it on");
            return;
        }
        view_reveal(&g_app.bars[bar]);
        if (!input_open_panel(bar, item, &source, true)) {
            answer_error(request, "the panel could not be opened");
            return;
        }
    }
    answer(request, "{\"ok\":true}\n");
}

// Also ends it
static void command_focus(IpcRequest *request) {
    size_t bar = active_bar();
    if (view_find_bar(GetForegroundWindow()) != NO_BAR) {
        input_leave_bar();
    } else if (bar >= g_app.bar_count || !input_focus_bar(bar, nullptr)) {
        answer_error(request, "the bar could not get the focus");
        return;
    }
    answer(request, "{\"ok\":true}\n");
}

static void command_subscribe(IpcRequest *request) {
    Subscriber *subscriber = ipc_subscribe(request);
    if (subscriber == nullptr) {
        answer_error(request, "there are too many subscribers");
        return;
    }
    event_subscribed(subscriber);
    for (size_t i = 0; i < g_app.active->count; i++) {
        const Widget *widget = &g_app.active->items[i].widget;
        size_t        count  = widget->type->per_monitor ? g_app.bar_count : 1;
        for (size_t t = 0; t < count; t++) {
            event_text(&g_app.scratch, subscriber, widget, t, s(g_app.bars[t].monitor_name));
        }
    }
}

static void command_startup(IpcRequest *request) {
    static const wchar_t NAME[]  = L"Brim";
    static const char   *STATE[] = { [STARTUP_OFF] = "off", [STARTUP_ON] = "on", [STARTUP_BLOCKED] = "blocked" };
    String               word    = str_trim(str_view(request->command.data + 7, request->command.length - 7));
    wchar_t              command[STARTUP_COMMAND_CAP];
    bool                 on = StrEq(word, S("on")), off = StrEq(word, S("off"));
    if (!on && !off && word.length > 0) {
        answer_error(request, "use startup, startup on or startup off");
        return;
    }
    if (!startup_command(g_app.default_config ? nullptr : g_app.config_path, command)) {
        answer_error(request, "the path of brim is too long for Windows to start it");
        return;
    }
    if ((on || off) && !startup_set(NAME, on ? command : nullptr)) {
        answer_error(request, "Windows did not allow the change");
        return;
    }
    StartupState state = startup_get(NAME, command);
    if (on && state == STARTUP_BLOCKED) {
        answer_error(request, "Brim is turned off under Settings > Apps > Startup in Windows; turn it on there");
        return;
    }
    answer(request, "{\"ok\":true,\"startup\":\"%s\"}\n", STATE[state]);
}

static void list_themes(IpcRequest *request) {
    String         names[THEMES_MAX];
    char           list[IPC_REPLY_MAX / 2];
    size_t         used  = 0;
    const wchar_t *own   = g_app.themes[0] != L'\0' ? g_app.themes : nullptr;
    size_t         count = theme_list(g_app.scratch, own, names);
    for (size_t i = 0; i < count && used < sizeof(list); i++) {
        used += (size_t)snprintf(list + used, sizeof(list) - used, "%s%s", i > 0 ? "," : "",
                                 json_quote(g_app.scratch, names[i]).data);
    }
    String theme = g_app.active->config.theme;
    answer(request, "{\"ok\":true,\"theme\":%s,\"themes\":[%s]}\n",
           json_quote(g_app.scratch, theme.length > 0 ? theme : S("default")).data, list);
    arena_clear(&g_app.scratch);
}

// Tries a theme until Brim ends or gets `reload`
static void command_theme(IpcRequest *request) {
    String name                        = str_trim(str_view(request->command.data + 5, request->command.length - 5));
    char   before[sizeof(g_app.theme)] = {}, error[ERROR_CAP] = {};
    if (name.length == 0) {
        list_themes(request);
        return;
    }
    if (name.length >= sizeof(g_app.theme)) {
        answer_error(request, "the name is too long");
        return;
    }
    memcpy(before, g_app.theme, sizeof(before));
    snprintf(g_app.theme, sizeof(g_app.theme), STR_FMT, STR_ARG(name));
    if (!app_reload(true, error, sizeof(error))) {
        memcpy(g_app.theme, before, sizeof(before));
        answer_error(request, error);
        return;
    }
    const char *own = g_app.active->config.overridden;
    if (own[0] != '\0') {
        answer(request, "{\"ok\":true,\"warning\":\"your configuration sets these itself: %s\"}\n", own);
    } else {
        answer(request, "{\"ok\":true}\n");
    }
}

static void command_quit(IpcRequest *request) {
    PostMessageW(g_app.window, WM_CLOSE, 0, 0);
    answer(request, "{\"ok\":true}\n");
}

static const struct {
    char *name;
    void (*run)(IpcRequest *request);
    bool takes_more; // Than its name
} COMMANDS[] = {
    { "panel", command_panel, true },          { "stats", command_stats, false }, { "reload", command_reload, false },
    { "quit", command_quit, false },           { "set", command_set, true },      { "startup", command_startup, true },
    { "subscribe", command_subscribe, false }, { "focus", command_focus, false }, { "theme", command_theme, true },
    { "check", command_check, false },         { "log", command_log, false },
};

void command_run(IpcRequest *request) {
    if (g_app.active == nullptr) {
        answer_error(request, "brim is still starting");
        return;
    }
    const char *space = memchr(request->command.data, ' ', request->command.length);
    String      name  = request->command;
    if (space != nullptr) {
        name.length = (size_t)(space - name.data);
    }
    for (size_t i = 0; i < sizeof(COMMANDS) / sizeof(COMMANDS[0]); i++) {
        if (StrEq(s(COMMANDS[i].name), name) && (space == nullptr || COMMANDS[i].takes_more)) {
            COMMANDS[i].run(request);
            return;
        }
    }
    answer_error(request, "unknown command");
}
