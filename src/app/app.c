#include "app/app.h"

#include "app/events.h"
#include "app/mouse.h"
#include "app/popup.h"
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
#include <string.h>

constexpr size_t   PROFILE_CHUNK      = 16 * 1024;
constexpr size_t   SCRATCH_CHUNK      = 4 * 1024;
constexpr size_t   MAX_CONFIG_BYTES   = 1024 * 1024;
constexpr size_t   LUA_MEMORY_LIMIT   = 8 * 1024 * 1024;
constexpr size_t   ERROR_CAP          = 512;
constexpr UINT     WM_BRIM_APPBAR     = WM_APP + 2;
constexpr UINT     WM_BRIM_WIDGET     = WM_APP + 3; // wParam: the widget that has something new
constexpr UINT_PTR TIMER_WIDGETS      = 1;
constexpr UINT_PTR TIMER_REBUILD      = 2;
constexpr UINT_PTR TIMER_CONFIG       = 3;
constexpr UINT_PTR TIMER_NOTICE       = 4;
constexpr UINT     REBUILD_DELAY_MS   = 300; // Display changes arrive in bursts
constexpr ULONG    TIMER_TOLERANCE_MS = 50;
constexpr UINT     CONFIG_DELAY_MS    = 200; // Editors save in several steps
constexpr UINT     NOTICE_MS          = 10000;
constexpr uint32_t NOTICE_COLOR       = 0xFFFF9580;
constexpr float    FILL_INSET         = 3; // Between a widget's background and the edges of the bar
constexpr float    HOVER_MARGIN       = 6; // The highlight reaches at least this far beside the text
constexpr int      PANEL_GAP          = 6; // Between the bar and a panel, in physical pixels
constexpr size_t   NO_BAR             = SIZE_MAX;

static const wchar_t MAIN_CLASS[] = L"BrimMain";
static const wchar_t BAR_CLASS[]  = L"BrimBar";

typedef struct {
    Widget widget;
    Side   side;
    Text  *texts[MAX_BARS]; // The laid-out texts of the widget
    float  x[MAX_BARS];     // Where the last redraw put it on each bar
    float  width[MAX_BARS]; // 0 if it is hidden there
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
    Bar            bars[MAX_BARS];
    size_t         bar_count;
    uint64_t       redraws, redraw_us, startup_us;
    HANDLE         config_watch; // nullptr if the folder cannot be watched
    uint64_t       config_stamp; // Of the file that was read last, even if it had a mistake
    Item          *hover;        // The widget under the pointer that reacts to the mouse, or nullptr
    size_t         hover_bar;
    char           notice[ERROR_CAP]; // Shown instead of the widgets for a while; empty for none
    Text          *notice_text;
} g_app;

static uint64_t wall_us(void) {
    FILETIME t;
    GetSystemTimePreciseAsFileTime(&t);
    return (((uint64_t)t.dwHighDateTime << 32) | t.dwLowDateTime) / 10;
}

// Profile

static void free_texts(Profile *profile) {
    for (size_t i = 0; i < profile->count; i++) {
        for (size_t t = 0; t < MAX_BARS; t++) {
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

static bool profile_fill(Profile *profile, bool use_file, char *error, size_t cap) {
    String source  = {};
    profile->arena = arena_create(PROFILE_CHUNK);
    if (!script_open(&profile->script, LUA_MEMORY_LIMIT)) {
        snprintf(error, cap, "not enough memory");
        return false;
    }
    if (use_file) {
        g_app.config_stamp = file_stamp(g_app.config_path);
    }
    if (use_file && !file_read(profile->arena, g_app.config_path, MAX_CONFIG_BYTES, &source)) {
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
            Item *item   = &profile->items[profile->count++];
            item->side   = (Side)side;
            String panel = config->widgets[side].items[i].panel;
            if (panel.length > 0 && panel_find(panel) == nullptr) {
                snprintf(error, cap, "unknown panel '" STR_FMT "'", STR_ARG(panel));
                return false;
            }
            if (!widget_init(&item->widget, &config->widgets[side].items[i], &host, error, cap)) {
                return false;
            }
        }
    }
    return true;
}

static bool profile_load(Profile *profile, bool use_file, char *error, size_t cap) {
    if (!profile_fill(profile, use_file, error, cap)) {
        profile_free(profile);
        return false;
    }
    return true;
}

// Drawing

static bool update_text(Item *item, size_t index) {
    const WidgetText *source = &item->widget.texts[index];
    WideString        icon   = str_to_wide(g_app.scratch, item->widget.config->icon);
    WideString        wide   = str_to_wide(g_app.scratch, str_view(source->data, source->length));
    Text             *text   = text_create(g_app.renderer, icon.data, wide.data, item->widget.config->max_width);
    arena_clear(&g_app.scratch);
    text_destroy(item->texts[index]);
    item->texts[index] = text;
    return text != nullptr;
}

// nullptr if the widget shows nothing on this bar
static Text *text_on(const Item *item, size_t bar) {
    size_t index = widget_text_index(&item->widget, bar);
    return item->widget.texts[index].length > 0 || item->widget.type->always_shown ? item->texts[index] : nullptr;
}

// Decides where every widget goes
static void lay_out(size_t index) {
    Profile      *profile          = g_app.active;
    const Config *config           = &profile->config;
    float         bar_width        = g_app.bars[index].width;
    float         used[SIDE_COUNT] = {};
    for (size_t i = 0; i < profile->count; i++) {
        Item       *item   = &profile->items[i];
        const Text *text   = text_on(item, index);
        item->width[index] = text != nullptr ? text_width(text) + 2 * item->widget.config->padding : 0;
        if (text != nullptr) {
            used[item->side] += item->width[index] + (used[item->side] > 0 ? config->spacing : 0);
        }
    }
    float x[SIDE_COUNT] = {
        [SIDE_LEFT]   = config->padding,
        [SIDE_CENTER] = (bar_width - used[SIDE_CENTER]) / 2,
        [SIDE_RIGHT]  = bar_width - config->padding - used[SIDE_RIGHT],
    };
    for (size_t i = 0; i < profile->count; i++) {
        Item *item = &profile->items[i];
        if (item->width[index] > 0) {
            item->x[index] = x[item->side];
            x[item->side] += item->width[index] + config->spacing;
        }
    }
}

static float hover_margin(const Item *item) {
    float padding = item->widget.config->padding;
    return padding < HOVER_MARGIN ? HOVER_MARGIN - padding : 0;
}

static void draw_item(size_t index, const Item *item) {
    const Config       *config  = &g_app.active->config;
    const WidgetConfig *style   = item->widget.config;
    Surface            *surface = g_app.bars[index].surface;
    float               x = item->x[index], width = item->width[index], height = config->height - 2 * FILL_INSET;
    if (style->background != 0) {
        surface_fill(surface, x, FILL_INSET, width, height, style->radius, style->background);
    }
    if (item == g_app.hover && index == g_app.hover_bar) {
        float margin = hover_margin(item);
        surface_fill(surface, x - margin, FILL_INSET, width + 2 * margin, height, style->radius, config->hover);
    }
    surface_text(surface, text_on(item, index), x + style->padding, 0, config->height,
                 style->foreground != 0 ? style->foreground : config->foreground);
}

static bool draw_bar(size_t index) {
    const Bar     *bar     = &g_app.bars[index];
    const Profile *profile = g_app.active;
    lay_out(index);
    surface_begin(bar->surface, profile->config.background);
    if (g_app.notice_text != nullptr) {
        float x = (bar->width - text_width(g_app.notice_text)) / 2;
        surface_text(bar->surface, g_app.notice_text, x > profile->config.padding ? x : profile->config.padding, 0,
                     profile->config.height, NOTICE_COLOR);
    } else {
        for (size_t i = 0; i < profile->count; i++) {
            if (profile->items[i].width[index] > 0) {
                draw_item(index, &profile->items[i]);
            }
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

// Shows a message on the bars for a while. An empty one ends that.
static void set_notice(const char *notice) {
    if (notice[0] == '\0' && g_app.notice[0] == '\0') {
        return;
    }
    if (notice != g_app.notice) {
        snprintf(g_app.notice, sizeof(g_app.notice), "%s", notice);
    }
    text_destroy(g_app.notice_text);
    g_app.notice_text = nullptr;
    if (g_app.renderer == nullptr) {
        return; // create_view comes back to it
    }
    if (g_app.notice[0] != '\0') {
        WideString wide   = str_to_wide(g_app.scratch, s(g_app.notice));
        float      room   = g_app.bar_count > 0 ? g_app.bars[0].width - 2 * g_app.active->config.padding : 0;
        g_app.notice_text = text_create(g_app.renderer, L"", wide.data, room);
        arena_clear(&g_app.scratch);
        SetTimer(g_app.window, TIMER_NOTICE, NOTICE_MS, nullptr);
    } else {
        KillTimer(g_app.window, TIMER_NOTICE);
    }
    draw_all();
}

// One timer serves all widgets: it fires when the next one is due
static void update_widgets(bool redraw) {
    Profile *profile            = g_app.active;
    uint64_t now                = wall_us() / 1000;
    uint64_t next               = now + USER_TIMER_MAXIMUM;
    String   monitors[MAX_BARS] = {};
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
            if ((changed >> t & 1) != 0) {
                event_text(&g_app.scratch, nullptr, &item->widget, t, monitors[t]);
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
    if (widget == popup_id()) {
        popup_refresh();
        return;
    }
    // Looked up, because the message may have been sent by a widget that a reload has removed
    for (size_t i = 0; g_app.renderer != nullptr && i < g_app.active->count; i++) {
        if ((WPARAM)&g_app.active->items[i].widget == widget) {
            widget_wake(&g_app.active->items[i].widget);
            update_widgets(false);
        }
    }
}

static void wake_all(void) {
    for (size_t i = 0; g_app.renderer != nullptr && i < g_app.active->count; i++) {
        widget_wake(&g_app.active->items[i].widget);
    }
    if (g_app.renderer != nullptr) {
        update_widgets(false);
    }
}

// Mouse

// The widget at `x` that reacts to the mouse, or nullptr
static Item *item_at(size_t bar, float x) {
    Profile *profile = g_app.active;
    for (size_t i = 0; i < profile->count; i++) {
        Item *item   = &profile->items[i];
        float margin = hover_margin(item);
        if (item->width[bar] > 0 && x >= item->x[bar] - margin && x < item->x[bar] + item->width[bar] + margin &&
            (widget_reacts(&item->widget) || (item->widget.config->name.length > 0 && ipc_has_subscribers()))) {
            return item;
        }
    }
    return nullptr;
}

static void set_hover(size_t bar, Item *item) {
    if (item != g_app.hover || (item != nullptr && bar != g_app.hover_bar)) {
        g_app.hover     = item;
        g_app.hover_bar = bar;
        draw_all();
    }
}

// Opens the panel of a widget below it
static void open_panel(size_t bar_index, const Item *item) {
    const Bar    *bar    = &g_app.bars[bar_index];
    const Config *config = &g_app.active->config;
    UINT          dpi    = GetDpiForWindow(bar->window);
    float         center = item->x[bar_index] + item->width[bar_index] / 2;
    RECT          rect;
    GetWindowRect(bar->window, &rect);
    popup_open(&(PopupOptions){
        .owner      = item,
        .type       = panel_find(item->widget.config->panel),
        .renderer   = g_app.renderer,
        .host       = g_app.window,
        .message    = WM_BRIM_WIDGET,
        .font_size  = config->font_size,
        .background = config->background,
        .foreground = config->foreground,
        .hover      = config->hover,
        .monitor    = bar->monitor,
        .center_x   = rect.left + (int)(center * (float)dpi / 96),
        .top        = rect.bottom + PANEL_GAP,
        .dpi        = dpi,
    });
}

static void use_mouse(size_t bar, float x, MouseInput input) {
    const void *owner = popup_owner();
    if (input.action != MOUSE_SCROLL) {
        popup_close();
    }
    if (g_app.notice[0] != '\0') {
        set_notice("");
        return;
    }
    Item *item = item_at(bar, x);
    if (item == nullptr) {
        return;
    }
    event_mouse(&g_app.scratch, &item->widget, &input);
    if (input.action == MOUSE_LEFT && item->widget.config->panel.length > 0) {
        if (item != owner) { // A second click only closes it
            open_panel(bar, item);
        }
        return;
    }
    char              error[ERROR_CAP] = {};
    size_t            position         = 0;
    const WidgetText *source           = &item->widget.texts[widget_text_index(&item->widget, bar)];
    WidgetContext     context          = { &g_app.active->script, s(g_app.bars[bar].monitor_name) };
    float             text_x           = x - item->x[bar] - item->widget.config->padding;
    input.offset                       = text_hit(text_on(item, bar), text_x, &position)
                                             ? str_byte_offset(str_view(source->data, source->length), position)
                                             : SIZE_MAX;
    widget_mouse(&item->widget, &context, &input, error, sizeof(error));
    update_widgets(false);
    if (error[0] != '\0') {
        set_notice(error);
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
    if (g_app.bar_count == MAX_BARS) {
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
    popup_close();
    KillTimer(g_app.window, TIMER_REBUILD);
    g_app.hover = nullptr;
    text_destroy(g_app.notice_text);
    g_app.notice_text = nullptr;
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
    WideString    icons  = str_to_wide(g_app.scratch, config->icon_font);
    g_app.renderer = renderer_create(&(RendererOptions){ family.data, config->font_size, icons.data, config->gpu });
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
    if (g_app.notice[0] != '\0') {
        set_notice(g_app.notice);
    }
    return true;
}

// Whether the windows and the renderer can stay. Creating them again would move other windows.
static bool same_view(const Config *a, const Config *b) {
    return a->height == b->height && a->reserve_space == b->reserve_space && a->gpu == b->gpu &&
           a->font_size == b->font_size && StrEq(a->font_family, b->font_family) && StrEq(a->icon_font, b->icon_font);
}

// Without `use_file` the bar gets the built-in configuration
static bool reload(bool use_file, char *error, size_t cap) {
    Profile *previous = g_app.active;
    Profile *next     = previous == &g_app.profiles[0] ? &g_app.profiles[1] : &g_app.profiles[0];
    if (g_app.config_watch == nullptr) {
        g_app.config_watch = file_watch(g_app.config_path);
    }
    if (!profile_load(next, use_file, error, cap)) {
        return false;
    }
    for (size_t i = 0; i < next->count; i++) {
        for (size_t p = 0; previous != nullptr && p < previous->count; p++) {
            widget_inherit(&next->items[i].widget, &previous->items[p].widget);
        }
    }
    bool keep = previous != nullptr && g_app.renderer != nullptr && same_view(&previous->config, &next->config);
    if (previous != nullptr) {
        popup_close();
        g_app.hover = nullptr;
        if (!keep) {
            destroy_view();
        }
        profile_free(previous);
    }
    g_app.active = next;
    event_reload(); // The texts follow as they are updated
    if (keep) {
        update_widgets(true);
    } else if (!create_view()) {
        snprintf(error, cap, "drawing could not be set up");
        return false;
    }
    set_notice(next->config.warning);
    return true;
}

// The file may have been changed
static void check_config(void) {
    char error[ERROR_CAP] = {};
    KillTimer(g_app.window, TIMER_CONFIG);
    if (file_stamp(g_app.config_path) != g_app.config_stamp && !reload(true, error, sizeof(error))) {
        set_notice(error);
    }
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
    if (!reload(true, error, sizeof(error))) {
        answer_error(request, error);
    } else if (g_app.active->config.warning[0] != '\0') {
        answer(request, "{\"ok\":true,\"warning\":%s}\n",
               json_quote(g_app.scratch, s(g_app.active->config.warning)).data);
        arena_clear(&g_app.scratch);
    } else {
        answer(request, "{\"ok\":true}\n");
    }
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
        update_widgets(false);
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

static void command_quit(IpcRequest *request) {
    PostMessageW(g_app.window, WM_CLOSE, 0, 0);
    answer(request, "{\"ok\":true}\n");
}

static const struct {
    char *name;
    void (*run)(IpcRequest *request);
} COMMANDS[] = {
    { "stats", command_stats }, { "reload", command_reload },       { "quit", command_quit },
    { "set", command_set },     { "subscribe", command_subscribe },
};

static void run_command(IpcRequest *request) {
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
        // Only `set` takes more than its name
        if (StrEq(s(COMMANDS[i].name), name) && (space == nullptr || COMMANDS[i].run == command_set)) {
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
            } else if (wparam == TIMER_CONFIG) {
                check_config();
            } else if (wparam == TIMER_NOTICE) {
                set_notice("");
            } else if (g_app.renderer != nullptr) {
                update_widgets(false);
            }
            return 0;
        case WM_TIMECHANGE:
            if (g_app.renderer != nullptr) {
                update_widgets(false);
            }
            return 0;
        case WM_POWERBROADCAST:
            if (wparam == PBT_APMPOWERSTATUSCHANGE || wparam == PBT_APMRESUMEAUTOMATIC) {
                wake_all();
            }
            return TRUE;
        case WM_DISPLAYCHANGE:
            SetTimer(window, TIMER_REBUILD, REBUILD_DELAY_MS, nullptr);
            return 0;
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(window, message, wparam, lparam);
}

static size_t find_bar(HWND window) {
    for (size_t i = 0; i < g_app.bar_count; i++) {
        if (g_app.bars[i].window == window) {
            return i;
        }
    }
    return NO_BAR;
}

static LRESULT CALLBACK bar_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    size_t bar   = find_bar(window);
    float  scale = 96 / (float)GetDpiForWindow(window);
    if (bar == NO_BAR) {
        return DefWindowProcW(window, message, wparam, lparam); // Being created or destroyed
    }
    switch (message) {
        case WM_BRIM_APPBAR:
            if (wparam == ABN_POSCHANGED) {
                place_bar(&g_app.bars[bar]);
            } else if (wparam == ABN_FULLSCREENAPP) {
                SetWindowPos(window, lparam ? HWND_BOTTOM : HWND_TOPMOST, 0, 0, 0, 0,
                             SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
            }
            return 0;
        case WM_LBUTTONDOWN:
        case WM_RBUTTONDOWN:
        case WM_MBUTTONDOWN: {
            MouseAction action = message == WM_LBUTTONDOWN   ? MOUSE_LEFT
                                 : message == WM_RBUTTONDOWN ? MOUSE_RIGHT
                                                             : MOUSE_MIDDLE;
            use_mouse(bar, (float)GET_X_LPARAM(lparam) * scale, (MouseInput){ .action = action });
            return 0;
        }
        case WM_MOUSEWHEEL: {
            POINT at    = { GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam) };
            int   steps = mouse_wheel_steps(wparam);
            if (steps != 0 && ScreenToClient(window, &at)) {
                use_mouse(bar, (float)at.x * scale, (MouseInput){ .action = MOUSE_SCROLL, .steps = steps });
            }
            return 0;
        }
        case WM_MOUSEMOVE:
            if (g_app.hover == nullptr || g_app.hover_bar != bar) {
                mouse_track_leave(window);
            }
            set_hover(bar, item_at(bar, (float)GET_X_LPARAM(lparam) * scale));
            return 0;
        case WM_MOUSELEAVE:
            if (g_app.hover_bar == bar) {
                set_hover(bar, nullptr);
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
    if (!ipc_start(g_app.window, L"brim")) {
        snprintf(error, cap, "brim is already running");
        return false;
    }
    if (reload(true, error, cap)) {
        return true;
    }
    // A mistake in the file: show it on the bar, which picks up the corrected file by itself
    char ignored[ERROR_CAP];
    if (g_app.active != nullptr || !reload(false, ignored, sizeof(ignored))) {
        return false;
    }
    set_notice(error);
    return true;
}

// Handles messages, and changes in the folder of the configuration, until the program ends
static void run_messages(void) {
    for (;;) {
        DWORD handles = g_app.config_watch != nullptr ? 1 : 0;
        DWORD ready =
            MsgWaitForMultipleObjectsEx(handles, &g_app.config_watch, INFINITE, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
        if (handles == 1 && ready != WAIT_OBJECT_0 + 1) {
            if (ready != WAIT_OBJECT_0 || !FindNextChangeNotification(g_app.config_watch)) {
                FindCloseChangeNotification(g_app.config_watch); // The folder is gone; the next reload tries again
                g_app.config_watch = nullptr;
            }
            SetTimer(g_app.window, TIMER_CONFIG, CONFIG_DELAY_MS, nullptr);
            continue;
        }
        MSG message;
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
            if (message.message == WM_QUIT) {
                return;
            }
            DispatchMessageW(&message);
        }
    }
}

int app_run(const wchar_t *config_path) {
    char error[ERROR_CAP] = {};
    g_app.config_path     = config_path;
    g_app.scratch         = arena_create(SCRATCH_CHUNK);
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);

    bool started = start(error, sizeof(error));
    if (started) {
        run_messages();
    } else {
        MessageBoxW(nullptr, str_to_wide(g_app.scratch, s(error)).data, L"brim", MB_ICONERROR);
        if (g_app.window != nullptr) {
            DestroyWindow(g_app.window);
        }
    }

    ipc_stop();
    if (g_app.config_watch != nullptr) {
        FindCloseChangeNotification(g_app.config_watch);
    }
    destroy_view();
    if (g_app.active != nullptr) {
        profile_free(g_app.active);
    }
    ArenaFree(g_app.scratch);
    CoUninitialize();
    return started ? 0 : 1;
}
