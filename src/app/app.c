#include "app/app.h"

#include "app/ipc.h"
#include "base/json.h"
#include "platform/file.h"
#include "platform/monitor.h"
#include "platform/process.h"
#include "render/render.h"
#include "widgets/widget.h"

#include <objbase.h>
#include <shellapi.h>
#include <windowsx.h>
#include <stdarg.h>
#include <stdio.h>

constexpr size_t   PROFILE_CHUNK      = 16 * 1024;
constexpr size_t   SCRATCH_CHUNK      = 4 * 1024;
constexpr size_t   MAX_CONFIG_BYTES   = 1024 * 1024;
constexpr size_t   LUA_MEMORY_LIMIT   = 8 * 1024 * 1024;
constexpr size_t   ERROR_CAP          = 512;
constexpr UINT     WM_BRIM_APPBAR     = WM_APP + 2;
constexpr UINT     WM_BRIM_WIDGET     = WM_APP + 3; // wParam: the widget that has something new
constexpr UINT_PTR TIMER_WIDGETS      = 1;
constexpr UINT_PTR TIMER_REBUILD      = 2;
constexpr UINT     REBUILD_DELAY_MS   = 300; // Display changes arrive in bursts
constexpr ULONG    TIMER_TOLERANCE_MS = 50;

static const wchar_t MAIN_CLASS[] = L"BrimMain";
static const wchar_t BAR_CLASS[]  = L"BrimBar";

typedef struct {
    Widget widget;
    Side   side;
    Text  *texts[MAX_MONITORS]; // The laid-out texts of the widget
    float  x[MAX_MONITORS];     // Where the last redraw put it on each bar
} Item;

// Everything that comes from one version of the configuration. A reload fills the spare one and
// switches to it only if that worked.
typedef struct {
    Arena *arena;
    Script script;
    Config config;
    Item  *items;
    size_t count;
} Profile;

typedef struct {
    HWND     window;
    Surface *surface;
    RECT     monitor;
    char     monitor_name[MONITOR_NAME_CAP];
    float    width; // Device-independent pixels
    bool     reserved;
} Bar;

static struct {
    const wchar_t *config_path;
    HWND           window;
    Renderer      *renderer;
    Arena         *scratch; // Cleared after every use
    Profile        profiles[2];
    Profile       *active;
    Bar            bars[MAX_MONITORS];
    size_t         bar_count;
    uint64_t       redraws, redraw_us, startup_us;
} g_app;

static uint64_t wall_us(void) {
    FILETIME t;
    GetSystemTimePreciseAsFileTime(&t);
    return (((uint64_t)t.dwHighDateTime << 32) | t.dwLowDateTime) / 10;
}

// Profile

static void free_texts(Profile *profile) {
    for (size_t i = 0; i < profile->count; i++) {
        for (size_t t = 0; t < MAX_MONITORS; t++) {
            text_destroy(profile->items[i].texts[t]);
            profile->items[i].texts[t] = nullptr;
        }
    }
}

static void profile_free(Profile *profile) {
    free_texts(profile);
    for (size_t i = 0; i < profile->count; i++) {
        widget_destroy(&profile->items[i].widget);
    }
    profile->count = 0;
    script_close(&profile->script);
    if (profile->arena != nullptr) {
        ArenaFree(profile->arena);
        profile->arena = nullptr;
    }
}

static bool profile_fill(Profile *profile, char *error, size_t cap) {
    String source  = {};
    profile->arena = arena_create(PROFILE_CHUNK);
    if (!script_open(&profile->script, LUA_MEMORY_LIMIT)) {
        snprintf(error, cap, "not enough memory");
        return false;
    }
    if (!file_read(profile->arena, g_app.config_path, MAX_CONFIG_BYTES, &source)) {
        snprintf(error, cap, "the configuration file cannot be read");
        return false;
    }
    Config *config = &profile->config;
    if (!config_load(config, &profile->script, profile->arena, source, error, cap)) {
        return false;
    }
    size_t total = 0;
    for (size_t side = 0; side < SIDE_COUNT; side++) {
        total += config->widgets[side].count;
    }
    WidgetHost host = { .window = g_app.window, .message = WM_BRIM_WIDGET };
    profile->items  = arena_new(profile->arena, Item, total);
    for (size_t side = 0; side < SIDE_COUNT; side++) {
        for (size_t i = 0; i < config->widgets[side].count; i++) {
            Item *item = &profile->items[profile->count++];
            item->side = (Side)side;
            if (!widget_init(&item->widget, &config->widgets[side].items[i], &host, error, cap)) {
                return false;
            }
        }
    }
    return true;
}

static bool profile_load(Profile *profile, char *error, size_t cap) {
    if (!profile_fill(profile, error, cap)) {
        profile_free(profile);
        return false;
    }
    return true;
}

// Drawing

static bool update_text(Item *item, size_t index) {
    const WidgetText *source = &item->widget.texts[index];
    WideString        wide   = str_to_wide(g_app.scratch, str_view(source->data, source->length));
    Text             *text   = text_create(g_app.renderer, wide.data, wide.length);
    arena_clear(&g_app.scratch);
    text_destroy(item->texts[index]);
    item->texts[index] = text;
    return text != nullptr;
}

// nullptr if the widget shows nothing on this bar
static Text *text_on(const Item *item, size_t bar) {
    size_t index = widget_text_index(&item->widget, bar);
    return item->widget.texts[index].length > 0 ? item->texts[index] : nullptr;
}

static bool draw_bar(size_t index) {
    const Bar     *bar              = &g_app.bars[index];
    const Profile *profile          = g_app.active;
    const Config  *config           = &profile->config;
    float          used[SIDE_COUNT] = {};
    for (size_t i = 0; i < profile->count; i++) {
        const Item *item = &profile->items[i];
        const Text *text = text_on(item, index);
        if (text != nullptr) {
            used[item->side] += text_width(text) + (used[item->side] > 0 ? config->spacing : 0);
        }
    }
    float x[SIDE_COUNT] = {
        [SIDE_LEFT]   = config->padding,
        [SIDE_CENTER] = (bar->width - used[SIDE_CENTER]) / 2,
        [SIDE_RIGHT]  = bar->width - config->padding - used[SIDE_RIGHT],
    };
    surface_begin(bar->surface, config->background);
    for (size_t i = 0; i < profile->count; i++) {
        Item *item = &profile->items[i];
        Text *text = text_on(item, index);
        if (text != nullptr) {
            surface_text(bar->surface, text, x[item->side], config->height, config->foreground);
            item->x[index] = x[item->side];
            x[item->side] += text_width(text) + config->spacing;
        }
    }
    return surface_end(bar->surface);
}

static void draw_all(void) {
    uint64_t start = wall_us();
    bool     ok    = true;
    for (size_t i = 0; i < g_app.bar_count; i++) {
        ok = draw_bar(i) && ok;
    }
    uint64_t end = wall_us();
    g_app.redraws++;
    g_app.redraw_us += end > start ? end - start : 0;
    if (g_app.startup_us == 0) {
        FILETIME created, exited, kernel, user;
        GetProcessTimes(GetCurrentProcess(), &created, &exited, &kernel, &user);
        g_app.startup_us = end - (((uint64_t)created.dwHighDateTime << 32) | created.dwLowDateTime) / 10;
    }
    if (!ok) {
        SetTimer(g_app.window, TIMER_REBUILD, REBUILD_DELAY_MS, nullptr);
    }
}

// One timer serves all widgets: it fires when the next one is due
static void update_widgets(bool redraw) {
    Profile *profile = g_app.active;
    uint64_t now     = wall_us() / 1000;
    uint64_t next    = now + USER_TIMER_MAXIMUM;
    String   monitors[MAX_MONITORS];
    for (size_t i = 0; i < g_app.bar_count; i++) {
        monitors[i] = s(g_app.bars[i].monitor_name);
    }
    for (size_t i = 0; i < profile->count; i++) {
        Item    *item    = &profile->items[i];
        uint32_t changed = widget_tick(&item->widget, &profile->script, monitors, g_app.bar_count, now);
        size_t   count   = item->widget.type->per_monitor ? g_app.bar_count : 1;
        for (size_t t = 0; t < count; t++) {
            if ((changed >> t & 1) != 0 || item->texts[t] == nullptr) {
                redraw = update_text(item, t) || redraw;
            }
        }
        next = item->widget.due_ms < next ? item->widget.due_ms : next;
    }
    if (redraw) {
        draw_all();
    }
    now = wall_us() / 1000;
    SetCoalescableTimer(g_app.window, TIMER_WIDGETS, next > now ? (UINT)(next - now) : 0, nullptr, TIMER_TOLERANCE_MS);
}

static void wake_widget(WPARAM widget) {
    // Looked up, because the message may have been sent by a widget that a reload has removed
    for (size_t i = 0; g_app.renderer != nullptr && i < g_app.active->count; i++) {
        if ((WPARAM)&g_app.active->items[i].widget == widget) {
            widget_wake(&g_app.active->items[i].widget);
            update_widgets(false);
        }
    }
}

static void click(size_t bar, float x) {
    Profile *profile = g_app.active;
    for (size_t i = 0; i < profile->count; i++) {
        Item       *item = &profile->items[i];
        const Text *text = text_on(item, bar);
        size_t      position;
        if (item->widget.type->click == nullptr || text == nullptr || !text_hit(text, x - item->x[bar], &position)) {
            continue;
        }
        const WidgetText *source  = &item->widget.texts[widget_text_index(&item->widget, bar)];
        WidgetContext     context = { &profile->script, s(g_app.bars[bar].monitor_name) };
        item->widget.type->click(&item->widget, &context,
                                 str_byte_offset(str_view(source->data, source->length), position));
        return;
    }
}

// Windows

static void appbar_message(const Bar *bar, DWORD message, RECT *rect) {
    APPBARDATA data = {
        .cbSize = sizeof(data), .hWnd = bar->window, .uCallbackMessage = WM_BRIM_APPBAR, .uEdge = ABE_TOP
    };
    data.rc = rect != nullptr ? *rect : (RECT){};
    SHAppBarMessage(message, &data);
    if (rect != nullptr) {
        *rect = data.rc;
    }
}

static void place_bar(const Bar *bar) {
    LONG height = MulDiv((int)g_app.active->config.height, (int)GetDpiForWindow(bar->window), 96);
    RECT rect   = { bar->monitor.left, bar->monitor.top, bar->monitor.right, bar->monitor.top + height };
    if (bar->reserved) {
        appbar_message(bar, ABM_QUERYPOS, &rect); // Moves the top below other bars
        rect.bottom = rect.top + height;
        appbar_message(bar, ABM_SETPOS, &rect);
    }
    SetWindowPos(bar->window, HWND_TOPMOST, rect.left, rect.top, rect.right - rect.left, height,
                 SWP_NOACTIVATE | SWP_SHOWWINDOW);
}

static void destroy_bars(void) {
    for (size_t i = 0; i < g_app.bar_count; i++) {
        Bar *bar = &g_app.bars[i];
        surface_destroy(bar->surface);
        if (bar->reserved) {
            appbar_message(bar, ABM_REMOVE, nullptr);
        }
        DestroyWindow(bar->window);
    }
    g_app.bar_count = 0;
}

static BOOL CALLBACK create_bar(HMONITOR handle, HDC, RECT *monitor, LPARAM) {
    if (g_app.bar_count == MAX_MONITORS) {
        return FALSE;
    }
    Bar bar = { .monitor = *monitor };
    monitor_name(handle, bar.monitor_name);
    bar.window = CreateWindowExW(WS_EX_NOREDIRECTIONBITMAP | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TOPMOST,
                                 BAR_CLASS, L"brim", WS_POPUP, monitor->left, monitor->top, 1, 1, nullptr, nullptr,
                                 GetModuleHandleW(nullptr), nullptr);
    if (bar.window == nullptr) {
        return TRUE;
    }
    if (g_app.active->config.reserve_space) {
        appbar_message(&bar, ABM_NEW, nullptr);
        bar.reserved = true;
    }
    place_bar(&bar);
    RECT  client;
    float dpi = (float)GetDpiForWindow(bar.window);
    GetClientRect(bar.window, &client);
    bar.width   = (float)client.right * 96 / dpi;
    bar.surface = surface_create(g_app.renderer, bar.window, (uint32_t)client.right, (uint32_t)client.bottom, dpi);
    g_app.bars[g_app.bar_count++] = bar;
    if (bar.surface == nullptr) {
        g_app.bar_count--;
        if (bar.reserved) {
            appbar_message(&bar, ABM_REMOVE, nullptr);
        }
        DestroyWindow(bar.window);
    }
    return TRUE;
}

static void destroy_view(void) {
    KillTimer(g_app.window, TIMER_REBUILD);
    destroy_bars();
    if (g_app.active != nullptr) {
        free_texts(g_app.active);
    }
    renderer_destroy(g_app.renderer);
    g_app.renderer = nullptr;
}

static bool create_view(void) {
    const Config *config = &g_app.active->config;
    WideString    family = str_to_wide(g_app.scratch, config->font_family);
    g_app.renderer       = renderer_create(&(RendererOptions){ family.data, config->font_size, config->gpu });
    arena_clear(&g_app.scratch);
    if (g_app.renderer == nullptr) {
        return false;
    }
    EnumDisplayMonitors(nullptr, nullptr, create_bar, 0);
    for (size_t i = 0; i < g_app.active->count; i++) {
        if (g_app.active->items[i].widget.type->per_monitor) {
            widget_wake(&g_app.active->items[i].widget); // The monitors may be different ones now
        }
    }
    update_widgets(true);
    return true;
}

static bool reload(char *error, size_t cap) {
    Profile *next = g_app.active == &g_app.profiles[0] ? &g_app.profiles[1] : &g_app.profiles[0];
    if (!profile_load(next, error, cap)) {
        return false;
    }
    if (g_app.active != nullptr) {
        destroy_view();
        profile_free(g_app.active);
    }
    g_app.active = next;
    if (!create_view()) {
        snprintf(error, cap, "drawing could not be set up");
        return false;
    }
    return true;
}

// IPC commands, answered on the main thread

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
    if (reload(error, sizeof(error))) {
        answer(request, "{\"ok\":true}\n");
    } else {
        answer_error(request, error);
    }
}

static void command_quit(IpcRequest *request) {
    PostMessageW(g_app.window, WM_CLOSE, 0, 0);
    answer(request, "{\"ok\":true}\n");
}

static const struct {
    char *name;
    void (*run)(IpcRequest *request);
} COMMANDS[] = {
    { "stats", command_stats },
    { "reload", command_reload },
    { "quit", command_quit },
};

static void run_command(IpcRequest *request) {
    for (size_t i = 0; i < sizeof(COMMANDS) / sizeof(COMMANDS[0]); i++) {
        if (StrEq(s(COMMANDS[i].name), request->command)) {
            COMMANDS[i].run(request);
            return;
        }
    }
    answer_error(request, "unknown command");
}

// Messages

static LRESULT CALLBACK main_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    switch (message) {
        case WM_BRIM_IPC:
            run_command((IpcRequest *)lparam);
            return 0;
        case WM_BRIM_WIDGET:
            wake_widget(wparam);
            return 0;
        case WM_TIMER:
            if (wparam == TIMER_REBUILD) {
                destroy_view();
                if (!create_view()) {
                    SetTimer(window, TIMER_REBUILD, 5000, nullptr);
                }
            } else if (g_app.renderer != nullptr) {
                update_widgets(false);
            }
            return 0;
        case WM_TIMECHANGE:
            if (g_app.renderer != nullptr) {
                update_widgets(false);
            }
            return 0;
        case WM_DISPLAYCHANGE:
            SetTimer(window, TIMER_REBUILD, REBUILD_DELAY_MS, nullptr);
            return 0;
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(window, message, wparam, lparam);
}

static LRESULT CALLBACK bar_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    switch (message) {
        case WM_BRIM_APPBAR:
            for (size_t i = 0; i < g_app.bar_count; i++) {
                if (g_app.bars[i].window == window && wparam == ABN_POSCHANGED) {
                    place_bar(&g_app.bars[i]);
                }
            }
            if (wparam == ABN_FULLSCREENAPP) {
                SetWindowPos(window, lparam ? HWND_BOTTOM : HWND_TOPMOST, 0, 0, 0, 0,
                             SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
            }
            return 0;
        case WM_LBUTTONDOWN:
            for (size_t i = 0; i < g_app.bar_count; i++) {
                if (g_app.bars[i].window == window) {
                    click(i, (float)GET_X_LPARAM(lparam) * 96 / (float)GetDpiForWindow(window));
                    break;
                }
            }
            return 0;
        case WM_DPICHANGED:
            SetTimer(g_app.window, TIMER_REBUILD, REBUILD_DELAY_MS, nullptr);
            return 0;
        case WM_MOUSEACTIVATE:
            return MA_NOACTIVATE;
    }
    return DefWindowProcW(window, message, wparam, lparam);
}

static bool start(char *error, size_t cap) {
    HINSTANCE instance   = GetModuleHandleW(nullptr);
    WNDCLASSW main_class = { .lpfnWndProc = main_proc, .hInstance = instance, .lpszClassName = MAIN_CLASS };
    WNDCLASSW bar_class  = { .lpfnWndProc   = bar_proc,
                             .hInstance     = instance,
                             .lpszClassName = BAR_CLASS,
                             .hCursor       = LoadCursorW(nullptr, IDC_ARROW) };
    // A hidden top-level window, because message-only windows miss display and clock changes
    if (!RegisterClassW(&main_class) || !RegisterClassW(&bar_class) ||
        (g_app.window = CreateWindowExW(WS_EX_TOOLWINDOW, MAIN_CLASS, L"brim", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr,
                                        instance, nullptr)) == nullptr) {
        snprintf(error, cap, "the window could not be created");
        return false;
    }
    if (!ipc_start(g_app.window)) {
        snprintf(error, cap, "brim is already running");
        return false;
    }
    return reload(error, cap);
}

int app_run(const wchar_t *config_path) {
    char error[ERROR_CAP] = {};
    g_app.config_path     = config_path;
    g_app.scratch         = arena_create(SCRATCH_CHUNK);
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);

    bool started = start(error, sizeof(error));
    if (started) {
        MSG message;
        while (GetMessageW(&message, nullptr, 0, 0) > 0) {
            DispatchMessageW(&message);
        }
    } else {
        MessageBoxW(nullptr, str_to_wide(g_app.scratch, s(error)).data, L"brim", MB_ICONERROR);
        if (g_app.window != nullptr) {
            DestroyWindow(g_app.window);
        }
    }

    ipc_stop();
    destroy_view();
    if (g_app.active != nullptr) {
        profile_free(g_app.active);
    }
    ArenaFree(g_app.scratch);
    CoUninitialize();
    return started ? 0 : 1;
}
