#include "app/app.h"

#include "app/bar.h"
#include "app/events.h"
#include "app/mouse.h"
#include "app/popup.h"
#include "app/style.h"
#include "base/json.h"
#include "platform/file.h"
#include "platform/motion.h"
#include "platform/process.h"
#include "platform/startup.h"
#include "script/theme.h"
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
constexpr UINT     WM_BRIM_WIDGET     = WM_APP + 3; // wParam: the widget that has something new
constexpr UINT     WM_BRIM_ACCESS     = WM_APP + 4; // From a screen reader; see accessible.h
constexpr UINT_PTR TIMER_WIDGETS      = 1;
constexpr UINT_PTR TIMER_REBUILD      = 2;
constexpr UINT_PTR TIMER_CONFIG       = 3;
constexpr UINT_PTR TIMER_NOTICE       = 4;
constexpr UINT_PTR TIMER_HIDE         = 5;
constexpr UINT_PTR TIMER_FADE         = 6;
constexpr UINT     FADE_STEP_MS       = 10;
constexpr uint64_t FADE_US            = 180000;
constexpr uint64_t FADE_PAUSE_MS      = 2000; // A text that keeps changing, such as one with a spinner, does not fade
constexpr UINT     REBUILD_DELAY_MS   = 300;  // Display changes arrive in bursts
constexpr ULONG    TIMER_TOLERANCE_MS = 50;
constexpr UINT     CONFIG_DELAY_MS    = 200; // Editors save in several steps
constexpr UINT     NOTICE_MS          = 10000;
constexpr uint32_t NOTICE_COLOR       = 0xFFFF9580;
constexpr float    FILL_INSET         = 3; // Between a widget's background and the edges of the bar
constexpr float    HOVER_MARGIN       = 6; // The highlight reaches at least this far beside the text
constexpr int      PANEL_GAP          = 6; // Between the bar and a panel, in physical pixels
constexpr size_t   NO_BAR             = SIZE_MAX;
constexpr int      NOTICE_ID          = 10000; // For screen readers; a widget has its index + 1

static const wchar_t MAIN_CLASS[] = L"BrimMain";
static const wchar_t BAR_CLASS[]  = L"BrimBar";

typedef struct {
    Widget widget;
    Side   side;
    Text  *texts[MAX_BARS]; // The laid-out texts of the widget
    float  x[MAX_BARS];     // Where the last redraw put it on each bar
    float  width[MAX_BARS]; // 0 if it is hidden there
    // The least width of its text, and the text that was measured for it
    float      reserved;
    WidgetText measured;
    bool       was_measured;
    size_t     shown[MAX_BARS]; // What look_of said when the text was laid out
    // For the fade from one text to the next
    Text    *old_texts[MAX_BARS];                      // nullptr without a fade
    float    shown_x[MAX_BARS], shown_width[MAX_BARS]; // As last drawn
    float    from_x[MAX_BARS], from_width[MAX_BARS];   // As drawn when the fade began
    uint64_t changed_ms;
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

static struct {
    const wchar_t *config_path;
    bool           default_config;
    UINT           taskbar_created; // Windows sends this message when its taskbar has started
    HWND           window;
    Renderer      *renderer;
    Arena         *scratch; // Cleared after every use
    Profile        profiles[2];
    Profile       *active;
    Bar            bars[MAX_BARS];
    size_t         bar_count;
    uint64_t       redraws, redraw_us, startup_us;
    wchar_t        themes[MAX_PATH + 8]; // The folder with the user's themes; empty if the path is too long
    char           theme[128];           // Tried with the command `theme` instead of the configured one; or empty
    WindowsLook    look;
    HANDLE         watches[2];   // The folders of the configuration and the themes; nullptr if one cannot be watched
    uint64_t       config_stamp; // Of the files that were read last, even if they had a mistake
    Item          *hover;        // The widget under the pointer that reacts to the mouse, or nullptr
    size_t         hover_bar;
    Item          *focus; // The widget that the keyboard has selected, or nullptr
    size_t         focus_bar;
    HWND           focus_from; // The window that had the focus before the bar
    Style          style;
    uint64_t       fade_start;        // In microseconds; 0 if no text is fading
    char           notice[ERROR_CAP]; // Shown instead of the widgets for a while; empty for none
    Text          *notice_text;
} g_app;

static uint64_t wall_us(void) {
    FILETIME t;
    GetSystemTimePreciseAsFileTime(&t);
    return (((uint64_t)t.dwHighDateTime << 32) | t.dwLowDateTime) / 10;
}

// Profile

static void end_fade(Profile *profile) {
    KillTimer(g_app.window, TIMER_FADE);
    g_app.fade_start = 0;
    for (size_t i = 0; i < profile->count; i++) {
        for (size_t t = 0; t < MAX_BARS; t++) {
            text_destroy(profile->items[i].old_texts[t]);
            profile->items[i].old_texts[t] = nullptr;
        }
    }
}

static void free_texts(Profile *profile) {
    end_fade(profile);
    for (size_t i = 0; i < profile->count; i++) {
        for (size_t t = 0; t < MAX_BARS; t++) {
            text_destroy(profile->items[i].texts[t]);
            profile->items[i].texts[t] = nullptr;
        }
        profile->items[i].was_measured = false; // The font may change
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

// Differs after the configuration or a theme was changed
static uint64_t current_stamp(void) {
    wchar_t pattern[MAX_PATH + 16];
    swprintf(pattern, MAX_PATH + 16, L"%ls\\*.lua", g_app.themes);
    return file_stamp(g_app.config_path) * 31 + (g_app.themes[0] != L'\0' ? file_stamp(pattern) : 0);
}

static bool profile_fill(Profile *profile, bool use_file, char *error, size_t cap) {
    String source  = {};
    profile->arena = arena_create(PROFILE_CHUNK);
    if (!script_open(&profile->script, LUA_MEMORY_LIMIT)) {
        snprintf(error, cap, "not enough memory");
        return false;
    }
    if (use_file) {
        g_app.config_stamp = current_stamp();
    }
    if (use_file && !file_read(profile->arena, g_app.config_path, MAX_CONFIG_BYTES, &source)) {
        snprintf(error, cap, "the configuration file cannot be read");
        return false;
    }
    Config *config    = &profile->config;
    g_app.look        = look_get();
    ConfigInput input = { .source = source, .look = g_app.look };
    if (use_file) {
        input.theme  = s(g_app.theme);
        input.themes = g_app.themes[0] != L'\0' ? g_app.themes : nullptr;
    }
    if (!config_load(config, &profile->script, profile->arena, &input, error, cap)) {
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
            PanelSource source;
            if (!widget_init(&item->widget, &config->widgets[side].items[i], &host, error, cap)) {
                return false;
            }
            String panel = widget_panel(&item->widget);
            if (panel.length > 0 && !panel_find(&config->panels, panel, &source)) {
                snprintf(error, cap, "unknown panel '" STR_FMT "'", STR_ARG(panel));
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

static bool is_telltale(const Item *item) {
    return item->widget.config->display == DISPLAY_TELLTALE;
}

static Text *lay_out_text(const Item *item, String symbol, const WidgetText *source) {
    WideString icon = str_to_wide(g_app.scratch, symbol);
    WideString font = str_to_wide(g_app.scratch, item->widget.config->icon_font);
    WideString wide = str_to_wide(g_app.scratch, str_view(source->data, is_telltale(item) ? 0 : source->length));
    Text      *text = text_create(g_app.renderer, icon.data, font.data, wide.data, item->widget.config->max_width);
    arena_clear(&g_app.scratch);
    return text;
}

static void measure_widest(Item *item) {
    const WidgetText *widest = &item->widget.widest;
    size_t            icons  = widget_shows_status(&item->widget) ? item->widget.type->statuses.count : 1;
    if (item->was_measured &&
        StrEq(str_view(widest->data, widest->length), str_view(item->measured.data, item->measured.length))) {
        return;
    }
    item->was_measured = true;
    item->measured     = *widest;
    item->reserved     = 0;
    for (size_t i = 0; i < icons && (widest->length > 0 || icons > 1); i++) { // Not every font has icons of one width
        Text *text     = lay_out_text(item, widget_icon(&item->widget, i), widest);
        float width    = text != nullptr ? text_width(text) : 0;
        item->reserved = width > item->reserved ? width : item->reserved;
        text_destroy(text);
    }
}

// Differs when a telltale has to be drawn again: its text only matters to screen readers and other
// programs, except that a widget without any is hidden
static size_t look_of(const Item *item, size_t index) {
    return item->widget.texts[index].length == 0 ? 0 : widget_shows_status(&item->widget) ? item->widget.status + 2 : 1;
}

static bool needs_layout(const Item *item, size_t index, bool changed) {
    return (changed && !is_telltale(item)) || item->texts[index] == nullptr ||
           look_of(item, index) != item->shown[index];
}

static bool update_text(Item *item, size_t index, bool fade) {
    Text *text = lay_out_text(item, widget_icon(&item->widget, item->widget.status), &item->widget.texts[index]);
    item->shown[index] = look_of(item, index);
    measure_widest(item);
    text_destroy(fade ? item->old_texts[index] : item->texts[index]);
    if (fade) {
        item->old_texts[index] = item->texts[index];
    }
    item->texts[index] = text;
    return text != nullptr;
}

static bool belongs_on(const Item *item, const Bar *bar) {
    int choice = item->widget.config->monitor;
    return choice == MONITOR_ALL || (choice == MONITOR_PRIMARY && bar->primary) ||
           (choice == MONITOR_SECONDARY && !bar->primary) || choice == bar->number;
}

// nullptr if the widget shows nothing on this bar
static Text *text_on(const Item *item, size_t bar) {
    if (!belongs_on(item, &g_app.bars[bar])) {
        return nullptr;
    }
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
        item->width[index] = 0;
        if (text != nullptr) {
            float width        = text_width(text);
            item->width[index] = (width > item->reserved ? width : item->reserved) + 2 * item->widget.config->padding;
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

// Every widget glides from where it is now to its new place while the changed ones fade
static void begin_fade(void) {
    Profile *profile = g_app.active;
    end_fade(profile);
    for (size_t i = 0; i < profile->count; i++) {
        Item *item = &profile->items[i];
        memcpy(item->from_x, item->shown_x, sizeof(item->from_x));
        memcpy(item->from_width, item->shown_width, sizeof(item->from_width));
    }
    g_app.fade_start = wall_us();
    SetTimer(g_app.window, TIMER_FADE, FADE_STEP_MS, nullptr);
}

// How far the fade is, 0 to 1. Also 1 without one.
static float fade_progress(void) {
    uint64_t now = wall_us();
    bool     on  = g_app.fade_start != 0 && now >= g_app.fade_start && now - g_app.fade_start < FADE_US;
    return on ? ease_out((float)(now - g_app.fade_start) / (float)FADE_US) : 1;
}

static float hover_margin(const Item *item) {
    float padding = item->widget.config->padding;
    return padding < HOVER_MARGIN ? HOVER_MARGIN - padding : 0;
}

static void draw_item(size_t index, Item *item, float progress) {
    const Config       *config  = &g_app.active->config;
    const Style        *colors  = &g_app.style;
    const WidgetConfig *style   = item->widget.config;
    Surface            *surface = g_app.bars[index].surface;
    float               x = item->x[index], width = item->width[index], height = config->height - 2 * FILL_INSET;
    float               from_x = item->from_x[index], from_width = item->from_width[index];
    const Text         *old = belongs_on(item, &g_app.bars[index]) && progress < 1
                                  ? item->old_texts[widget_text_index(&item->widget, index)]
                                  : nullptr;
    if (width == 0 && old != nullptr) { // It disappears where it was
        x     = from_x;
        width = from_width;
    } else if (width > 0 && from_width > 0) {
        x     = from_x + (x - from_x) * progress;
        width = from_width + (width - from_width) * progress;
    }
    item->shown_x[index]     = x;
    item->shown_width[index] = width;
    if (width == 0) {
        return;
    }
    if (style_own(colors, style->background, 0) != 0) {
        surface_fill(surface, x, FILL_INSET, width, height, style->radius, style->background);
    }
    if (style->border != 0) {
        surface_outline(surface, x, FILL_INSET, width, height, style->radius, style->border_width,
                        style_own(colors, style->border, colors->foreground));
    }
    if ((item == g_app.hover && index == g_app.hover_bar) || (item == g_app.focus && index == g_app.focus_bar)) {
        float margin = hover_margin(item);
        style_highlight(colors, surface, x - margin, FILL_INSET, width + 2 * margin, height, style->radius,
                        colors->background);
    }
    uint32_t    own   = widget_alerts(&item->widget) && style->alert != 0 ? style->alert : style->foreground;
    uint32_t    color = style_own(colors, own, colors->foreground);
    const Text *text  = text_on(item, index);
    if (old != nullptr) {
        surface_text(surface, old, x + style->padding, 0, config->height, color_with_opacity(color, 1 - progress));
        color = color_with_opacity(color, progress);
    }
    if (text != nullptr) {
        surface_text(surface, text, x + style->padding, 0, config->height, color);
    }
}

static bool draw_bar(size_t index) {
    const Bar     *bar     = &g_app.bars[index];
    const Profile *profile = g_app.active;
    lay_out(index);
    if (g_app.style.radius > 0 && !g_app.style.blur) { // With blur, Windows cuts off the corners
        surface_begin(bar->surface, 0);
        surface_fill(bar->surface, 0, 0, bar->width, profile->config.height, g_app.style.radius,
                     g_app.style.background);
    } else {
        surface_begin(bar->surface, g_app.style.background);
    }
    if (g_app.style.border != 0) {
        surface_outline(bar->surface, 0, 0, bar->width, profile->config.height, g_app.style.radius,
                        g_app.style.border_width, g_app.style.border);
    }
    if (g_app.notice_text != nullptr) {
        float x = (bar->width - text_width(g_app.notice_text)) / 2;
        surface_text(bar->surface, g_app.notice_text, x > profile->config.padding ? x : profile->config.padding, 0,
                     profile->config.height, style_own(&g_app.style, NOTICE_COLOR, g_app.style.foreground));
    } else {
        float progress = fade_progress();
        for (size_t i = 0; i < profile->count; i++) {
            draw_item(index, &profile->items[i], progress);
        }
    }
    return surface_end(bar->surface);
}
static void update_accessible(void) {
    for (size_t i = 0; i < g_app.bar_count; i++) {
        accessible_update(g_app.bars[i].accessible);
    }
}

static void draw_all(void) {
    uint64_t start = wall_us();
    bool     ok    = true;
    for (size_t i = 0; i < g_app.bar_count; i++) {
        ok = (g_app.bars[i].state == BAR_HIDDEN || draw_bar(i)) && ok;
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
    update_accessible();
}

static void draw_fade(void) {
    bool over = fade_progress() >= 1;
    draw_all();
    if (over) {
        end_fade(g_app.active);
    }
}

static void reveal_bar(Bar *bar);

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
        g_app.notice_text = text_create(g_app.renderer, L"", L"", wide.data, room);
        arena_clear(&g_app.scratch);
        SetTimer(g_app.window, TIMER_NOTICE, NOTICE_MS, nullptr);
        accessible_announce(g_app.bar_count > 0 ? g_app.bars[0].accessible : nullptr, s(g_app.notice));
        for (size_t i = 0; i < g_app.bar_count; i++) {
            reveal_bar(&g_app.bars[i]);
        }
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
    bool     fading             = false;
    bool     silent             = false; // Something changed that is not drawn
    for (size_t i = 0; i < g_app.bar_count; i++) {
        monitors[i] = s(g_app.bars[i].monitor_name);
    }
    for (size_t i = 0; i < profile->count; i++) {
        Item    *item    = &profile->items[i];
        uint32_t changed = widget_tick(&item->widget, &profile->script, monitors, g_app.bar_count, now);
        size_t   count   = item->widget.type->per_monitor ? g_app.bar_count : 1;
        bool     fade    = changed != 0 && item->widget.type->animated && !is_telltale(item) &&
                           now - item->changed_ms >= FADE_PAUSE_MS && motion_enabled();
        if (fade && !fading) {
            begin_fade();
            fading = true;
        }
        item->changed_ms = changed != 0 ? now : item->changed_ms;
        for (size_t t = 0; t < count; t++) {
            if (needs_layout(item, t, (changed >> t & 1) != 0)) {
                redraw = update_text(item, t, fade && item->texts[t] != nullptr) || redraw;
            }
            if ((changed >> t & 1) != 0) {
                silent = true;
                event_text(&g_app.scratch, nullptr, &item->widget, t, monitors[t]);
            }
        }
        next = item->widget.due_ms < next ? item->widget.due_ms : next;
    }
    if (redraw) {
        draw_all();
    } else if (silent) {
        update_accessible();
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

static bool reacts(const Item *item) {
    return widget_reacts(&item->widget) || (item->widget.config->name.length > 0 && ipc_has_subscribers());
}

// The widget at `x` that reacts to the mouse, or nullptr
static Item *item_at(size_t bar, float x) {
    Profile *profile = g_app.active;
    for (size_t i = 0; i < profile->count; i++) {
        Item *item   = &profile->items[i];
        float margin = hover_margin(item);
        if (item->width[bar] > 0 && x >= item->x[bar] - margin && x < item->x[bar] + item->width[bar] + margin &&
            reacts(item)) {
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

// What a widget of the same name as the panel has measured, or nullptr
static const History *find_history(const PanelSource *source) {
    for (size_t i = 0; i < g_app.active->count; i++) {
        const Widget *widget = &g_app.active->items[i].widget;
        if (strcmp(widget->type->name, source->type->name) == 0 && widget->history[0].count > 0) {
            return widget->history;
        }
    }
    return nullptr;
}

// What the widget knows, or another one if that has none
static const WeatherReport *find_weather(const Item *item) {
    const WeatherReport *report = item != nullptr ? widget_weather(&item->widget) : nullptr;
    for (size_t i = 0; report == nullptr && i < g_app.active->count; i++) {
        report = widget_weather(&g_app.active->items[i].widget);
    }
    return report;
}

// Opens a panel beside a widget, or in the middle of the bar without one
static bool open_panel(size_t bar_index, const Item *item, const PanelSource *source, bool by_keyboard) {
    const Bar    *bar    = &g_app.bars[bar_index];
    const Config *config = &g_app.active->config;
    UINT          dpi    = GetDpiForWindow(bar->window);
    float         center = item != nullptr ? item->x[bar_index] + item->width[bar_index] / 2 : bar->width / 2;
    return popup_open(&(PopupOptions){
        .owner       = item != nullptr ? (const void *)item : source->type,
        .source      = *source,
        .history     = find_history(source),
        .weather     = find_weather(item),
        .script      = &g_app.active->script,
        .by_keyboard = by_keyboard,
        .renderer    = g_app.renderer,
        .host        = g_app.window,
        .message     = WM_BRIM_WIDGET,
        .font_size   = config->font_size,
        .style       = style_panel(&g_app.active->config),
        .monitor     = bar->monitor,
        .center_x    = bar->rect.left + (int)(center * (float)dpi / 96),
        .edge        = bar->bottom ? bar->rect.top - PANEL_GAP : bar->rect.bottom + PANEL_GAP,
        .above       = bar->bottom,
        .dpi         = dpi,
    });
}

// `item` is nullptr if there is no widget
static void use_item(size_t bar, Item *item, MouseInput input, bool by_keyboard) {
    const void *owner = popup_owner();
    if (input.action != MOUSE_SCROLL) {
        popup_close();
    }
    if (g_app.notice[0] != '\0') {
        set_notice("");
        return;
    }
    if (item == nullptr || !reacts(item)) {
        return;
    }
    event_mouse(&g_app.scratch, &item->widget, &input);
    if (input.action == MOUSE_LEFT && widget_panel(&item->widget).length > 0) {
        PanelSource source;
        if (item != owner && panel_find(&g_app.active->config.panels, widget_panel(&item->widget), &source)) {
            open_panel(bar, item, &source, by_keyboard); // A second click only closes it
        }
        return;
    }
    char          error[ERROR_CAP] = {};
    WidgetContext context          = { &g_app.active->script, s(g_app.bars[bar].monitor_name) };
    widget_mouse(&item->widget, &context, &input, error, sizeof(error));
    update_widgets(false);
    if (error[0] != '\0') {
        set_notice(error);
    }
}

static void use_mouse(size_t bar, float x, MouseInput input) {
    Item *item   = item_at(bar, x);
    input.offset = SIZE_MAX;
    if (item != nullptr) {
        size_t            position = 0;
        const WidgetText *source   = &item->widget.texts[widget_text_index(&item->widget, bar)];
        if (text_hit(text_on(item, bar), x - item->x[bar] - item->widget.config->padding, &position)) {
            input.offset = str_byte_offset(str_view(source->data, source->length), position);
        }
    }
    use_item(bar, item, input, false);
}

// Keyboard and screen readers

static void select_item(size_t bar, Item *item) {
    g_app.focus     = item;
    g_app.focus_bar = bar;
    draw_all();
}

// The next widget that is visible, from the selected one or from the end where the way starts
static void move_focus(size_t bar, int step) {
    Profile *profile = g_app.active;
    size_t   count   = profile->count;
    size_t   at      = g_app.focus != nullptr ? (size_t)(g_app.focus - profile->items) : step > 0 ? count - 1 : 0;
    for (size_t i = 0; i < count; i++) {
        at = (at + (step > 0 ? 1 : count - 1)) % count;
        if (profile->items[at].width[bar] > 0) {
            select_item(bar, &profile->items[at]);
            return;
        }
    }
}

// Gives the keyboard to a bar, with `item` selected, or the first widget without one
static bool focus_bar(size_t bar, Item *item) {
    HWND window = g_app.bars[bar].window, from = GetForegroundWindow();
    reveal_bar(&g_app.bars[bar]);
    if (from != window) {
        if (!SetForegroundWindow(window)) {
            return false;
        }
        g_app.focus_from = from;
    }
    g_app.focus = nullptr;
    if (item != nullptr) {
        select_item(bar, item);
    } else {
        move_focus(bar, 1);
    }
    return true;
}

static void leave_bar(void) {
    HWND to = IsWindow(g_app.focus_from) ? g_app.focus_from : GetDesktopWindow();
    SetForegroundWindow(to);
}

static bool press_key(size_t bar, WPARAM key) {
    MouseInput input = { .action = MOUSE_LEFT, .offset = SIZE_MAX };
    switch (key) {
        case VK_ESCAPE:
            leave_bar();
            return true;
        case VK_LEFT:
        case VK_RIGHT:
            move_focus(bar, key == VK_RIGHT ? 1 : -1);
            return true;
        case VK_TAB:
            move_focus(bar, GetKeyState(VK_SHIFT) < 0 ? -1 : 1);
            return true;
        case VK_HOME:
        case VK_END:
            g_app.focus = nullptr;
            move_focus(bar, key == VK_HOME ? 1 : -1);
            return true;
        case VK_UP:
        case VK_DOWN:
            input.action = MOUSE_SCROLL;
            input.steps  = key == VK_UP ? 1 : -1;
            break;
        case VK_APPS: // Windows makes this from Shift+F10 too
            input.action = MOUSE_RIGHT;
            break;
        case VK_RETURN:
        case VK_SPACE:
            break;
        default:
            return false;
    }
    use_item(bar, g_app.focus, input, true);
    return true;
}

static size_t find_bar(HWND window) {
    for (size_t i = 0; i < g_app.bar_count; i++) {
        if (g_app.bars[i].window == window) {
            return i;
        }
    }
    return NO_BAR;
}

static void list_widgets(HWND window, AccessibleParts *parts) {
    size_t bar = find_bar(window);
    float  px  = (float)GetDpiForWindow(window) / 96;
    memcpy(parts->name, "Brim", sizeof("Brim"));
    parts->toolbar = true;
    if (bar == NO_BAR) {
        return;
    }
    LONG height = g_app.bars[bar].rect.bottom - g_app.bars[bar].rect.top;
    if (g_app.notice_text != nullptr) {
        accessible_add(parts,
                       (AccessiblePart){ .id   = NOTICE_ID,
                                         .kind = PART_BUTTON,
                                         .rect = { 0, 0, (LONG)(g_app.bars[bar].width * px), height } },
                       s(g_app.notice));
        return;
    }
    for (size_t i = 0; i < g_app.active->count; i++) {
        const Item *item = &g_app.active->items[i];
        char        text[sizeof(((AccessiblePart *)nullptr)->name)];
        if (item->width[bar] > 0) {
            size_t length = widget_describe(&item->widget, widget_text_index(&item->widget, bar), text, sizeof(text));
            accessible_add(parts,
                           (AccessiblePart){ .id      = (int)i + 1,
                                             .kind    = reacts(item) ? PART_BUTTON : PART_TEXT,
                                             .focused = item == g_app.focus && bar == g_app.focus_bar,
                                             .rect    = { (LONG)(item->x[bar] * px), 0,
                                                          (LONG)((item->x[bar] + item->width[bar]) * px), height } },
                           str_view(text, length));
        }
    }
}

static void obey_screen_reader(size_t bar, int id, LPARAM what) {
    Item *item = id > 0 && (size_t)id <= g_app.active->count ? &g_app.active->items[id - 1] : nullptr;
    if (id != NOTICE_ID && (item == nullptr || item->width[bar] == 0)) {
        return; // It was there a moment ago
    }
    if (what == ACCESSIBLE_USE) {
        use_item(bar, item, (MouseInput){ .action = MOUSE_LEFT, .offset = SIZE_MAX }, true);
    } else if (what == ACCESSIBLE_FOCUS) {
        focus_bar(bar, item);
    }
}

// Windows

static void destroy_bars(void) {
    KillTimer(g_app.window, TIMER_HIDE);
    for (size_t i = 0; i < g_app.bar_count; i++) {
        bar_destroy(&g_app.bars[i]);
    }
    g_app.bar_count = 0;
}

static BOOL CALLBACK create_bar(HMONITOR monitor, HDC, RECT *, LPARAM) {
    if (g_app.bar_count == MAX_BARS) {
        return FALSE;
    }
    if (bar_create(&g_app.bars[g_app.bar_count], monitor, BAR_CLASS, g_app.renderer, &g_app.active->config)) {
        bar_set_backdrop(&g_app.bars[g_app.bar_count], style_backdrop(&g_app.style));
        g_app.bar_count++;
    }
    return TRUE;
}

static void reveal_bar(Bar *bar) {
    if (bar->state == BAR_SHOWN || foreground_is_fullscreen(&bar->monitor)) {
        return;
    }
    bool drawn = bar->state == BAR_HIDING;
    bar_reveal(bar);
    if (!drawn) {
        draw_all(); // Hidden bars are not kept up to date
    }
    SetTimer(g_app.window, TIMER_HIDE, BAR_STEP_MS, nullptr);
}

static void hide_bars(void) {
    bool busy = popup_owner() != nullptr || g_app.notice[0] != '\0' || find_bar(GetForegroundWindow()) != NO_BAR;
    bool more = false;
    for (size_t i = 0; i < g_app.bar_count; i++) {
        more = bar_step(&g_app.bars[i], busy) || more;
    }
    if (!more) {
        KillTimer(g_app.window, TIMER_HIDE);
    }
}
static void destroy_view(void) {
    popup_destroy();
    KillTimer(g_app.window, TIMER_REBUILD);
    g_app.hover = nullptr;
    g_app.focus = nullptr;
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
    if (config->auto_hide) {
        SetTimer(g_app.window, TIMER_HIDE, BAR_STEP_MS, nullptr); // After the user has seen where it is
    }
    if (g_app.notice[0] != '\0') {
        set_notice(g_app.notice);
    }
    return true;
}

static void apply_style(void) {
    g_app.style = style_bar(&g_app.active->config);
    for (size_t i = 0; i < g_app.bar_count; i++) {
        bar_set_backdrop(&g_app.bars[i], style_backdrop(&g_app.style));
    }
}

// Whether the windows and the renderer can stay. Creating them again would move other windows.
static bool same_view(const Config *a, const Config *b) {
    const Margin *m = &a->margin, *n = &b->margin;
    return m->left == n->left && m->top == n->top && m->right == n->right && m->bottom == n->bottom &&
           a->height == b->height && a->bottom == b->bottom && a->auto_hide == b->auto_hide &&
           a->reserve_space == b->reserve_space && a->gpu == b->gpu && a->font_size == b->font_size &&
           StrEq(a->font_family, b->font_family) && StrEq(a->icon_font, b->icon_font);
}

static void watch_files(void) {
    wchar_t inside[MAX_PATH + 16];
    swprintf(inside, MAX_PATH + 16, L"%ls\\*", g_app.themes);
    g_app.watches[0] = g_app.watches[0] != nullptr ? g_app.watches[0] : file_watch(g_app.config_path);
    if (g_app.watches[1] == nullptr && g_app.themes[0] != L'\0') {
        g_app.watches[1] = file_watch(inside);
    }
}

static bool check_font(Config *config, const char *setting, String family) {
    size_t used  = strlen(config->warning);
    bool   found = renderer_has_font(g_app.renderer, str_to_wide(g_app.scratch, family).data);
    arena_clear(&g_app.scratch);
    if (!found) {
        family = str_clip(family, 80);
        snprintf(config->warning + used, sizeof(config->warning) - used,
                 "%s'%s': there is no font family '" STR_FMT "'", used > 0 ? "; " : "", setting, STR_ARG(family));
    }
    return found;
}

// Only the renderer knows the fonts, so config_load cannot do this
static void check_fonts(Profile *profile) {
    check_font(&profile->config, "font.family", profile->config.font_family);
    for (size_t i = 0; i < profile->count; i++) {
        String family = profile->items[i].widget.config->icon_font;
        if (family.length > 0 && !check_font(&profile->config, "icon_font", family)) {
            return; // A style may give the same one to every widget
        }
    }
}

// Without `use_file` the bar gets the built-in configuration
static bool reload(bool use_file, char *error, size_t cap) {
    Profile *previous = g_app.active;
    Profile *next     = previous == &g_app.profiles[0] ? &g_app.profiles[1] : &g_app.profiles[0];
    watch_files();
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
        g_app.focus = nullptr;
        if (!keep) {
            destroy_view();
        }
        profile_free(previous);
    }
    g_app.active = next;
    apply_style();
    event_reload(); // The texts follow as they are updated
    if (keep) {
        update_widgets(true);
    } else if (!create_view()) {
        snprintf(error, cap, "drawing could not be set up");
        return false;
    }
    check_fonts(next);
    set_notice(next->config.warning);
    return true;
}

// The colors of Windows may have been changed
static void check_style(void) {
    if (g_app.renderer != nullptr) {
        bool contrast = g_app.style.contrast;
        apply_style();
        if (contrast || g_app.style.contrast) {
            popup_close();
            draw_all();
        }
    }
}

// The light and dark mode or the accent color of Windows may have been changed
static void check_look(void) {
    char        error[ERROR_CAP] = {};
    WindowsLook look             = look_get();
    if (g_app.active != nullptr && g_app.active->config.theme.length > 0 &&
        (look.dark != g_app.look.dark || look.accent != g_app.look.accent) && !reload(true, error, sizeof(error))) {
        set_notice(error);
    }
}

// The file may have been changed
static void check_config(void) {
    char error[ERROR_CAP] = {};
    KillTimer(g_app.window, TIMER_CONFIG);
    if (current_stamp() != g_app.config_stamp && !reload(true, error, sizeof(error))) {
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
    g_app.theme[0]        = '\0';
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
        reveal_bar(&g_app.bars[bar]);
        if (!open_panel(bar, item, &source, true)) {
            answer_error(request, "the panel could not be opened");
            return;
        }
    }
    answer(request, "{\"ok\":true}\n");
}

// Also ends it
static void command_focus(IpcRequest *request) {
    size_t bar = active_bar();
    if (find_bar(GetForegroundWindow()) != NO_BAR) {
        leave_bar();
    } else if (bar >= g_app.bar_count || !focus_bar(bar, nullptr)) {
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
    if (!reload(true, error, sizeof(error))) {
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
        if (StrEq(s(COMMANDS[i].name), name) && (space == nullptr || COMMANDS[i].takes_more)) {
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
            } else if (wparam == TIMER_FADE) {
                if (g_app.fade_start != 0) {
                    draw_fade();
                }
            } else if (wparam == TIMER_HIDE) {
                hide_bars();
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
        case WM_DWMCOLORIZATIONCOLORCHANGED:
            check_look();
            return 0;
        case WM_SYSCOLORCHANGE:
            check_style();
            return 0;
        case WM_SETTINGCHANGE:
            if (wparam == SPI_SETHIGHCONTRAST) {
                check_style();
            } else if (lparam != 0 && wcscmp((const wchar_t *)lparam, L"ImmersiveColorSet") == 0) {
                check_look();
            }
            for (size_t i = 0; wparam == SPI_SETWORKAREA && i < g_app.bar_count; i++) {
                if (!g_app.bars[i].reserved) {
                    bar_place(&g_app.bars[i], &g_app.active->config);
                }
            }
            return 0;
        case WM_DISPLAYCHANGE:
            SetTimer(window, TIMER_REBUILD, REBUILD_DELAY_MS, nullptr);
            return 0;
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
    }
    if (message == g_app.taskbar_created && message != 0) {
        SetTimer(window, TIMER_REBUILD, REBUILD_DELAY_MS, nullptr); // It has forgotten the space we reserved
        return 0;
    }
    return DefWindowProcW(window, message, wparam, lparam);
}

static LRESULT CALLBACK bar_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    size_t bar   = find_bar(window);
    float  scale = 96 / (float)GetDpiForWindow(window);
    if (bar == NO_BAR) {
        return DefWindowProcW(window, message, wparam, lparam); // Being created or destroyed
    }
    switch (message) {
        case WM_GETOBJECT:
            return accessible_answer(&g_app.bars[bar].accessible, list_widgets, WM_BRIM_ACCESS, window, wparam, lparam);
        case WM_BRIM_ACCESS:
            obey_screen_reader(bar, (int)wparam, lparam);
            return 0;
        case WM_KEYDOWN:
            if (press_key(bar, wparam)) {
                return 0;
            }
            break;
        case WM_CONTEXTMENU:
            if (lparam == -1) { // By keyboard
                press_key(bar, VK_APPS);
            }
            return 0;
        case WM_NCACTIVATE:
            return DefWindowProcW(window, message, TRUE, lparam); // See backdrop.h
        case WM_ACTIVATE:
            if (LOWORD(wparam) == WA_INACTIVE && g_app.focus != nullptr) {
                select_item(bar, nullptr);
            }
            break;
        case WM_BRIM_APPBAR:
            if (wparam == ABN_POSCHANGED) {
                bar_place(&g_app.bars[bar], &g_app.active->config);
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
            reveal_bar(&g_app.bars[bar]);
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

static void stop_watching(size_t index) {
    if (g_app.watches[index] != nullptr) {
        FindCloseChangeNotification(g_app.watches[index]);
        g_app.watches[index] = nullptr;
    }
}

// Handles messages, and changes in the folders of the configuration and the themes, until the program ends
static void run_messages(void) {
    for (;;) {
        HANDLE handles[2];
        DWORD  count = 0;
        for (size_t i = 0; i < 2; i++) {
            if (g_app.watches[i] != nullptr) {
                handles[count++] = g_app.watches[i];
            }
        }
        DWORD ready = MsgWaitForMultipleObjectsEx(count, handles, INFINITE, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
        if (count > 0 && ready != WAIT_OBJECT_0 + count) {
            for (size_t i = 0; i < 2; i++) {
                bool changed = ready >= WAIT_OBJECT_0 + count || g_app.watches[i] == handles[ready - WAIT_OBJECT_0];
                if (changed && (ready >= WAIT_OBJECT_0 + count || !FindNextChangeNotification(g_app.watches[i]))) {
                    stop_watching(i); // The folder is gone; the next reload tries again
                }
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

int app_run(const wchar_t *config_path, bool is_default) {
    char error[ERROR_CAP] = {};
    g_app.config_path     = config_path;
    const wchar_t *name   = wcsrchr(config_path, L'\\');
    int            folder = name != nullptr ? (int)(name - config_path) + 1 : 0;
    if (swprintf(g_app.themes, MAX_PATH + 8, L"%.*lsthemes", folder, config_path) < 0) {
        g_app.themes[0] = L'\0';
    }
    g_app.default_config  = is_default;
    g_app.taskbar_created = RegisterWindowMessageW(L"TaskbarCreated");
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
    stop_watching(0);
    stop_watching(1);
    destroy_view();
    if (g_app.active != nullptr) {
        profile_free(g_app.active);
    }
    ArenaFree(g_app.scratch);
    CoUninitialize();
    return started ? 0 : 1;
}
