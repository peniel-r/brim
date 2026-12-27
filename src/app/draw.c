#include "app/draw.h"

#include "app/events.h"
#include "app/pictures.h"
#include "app/popup.h"
#include "app/profile.h"
#include "app/strip.h"
#include "platform/motion.h"

#include <string.h>

constexpr UINT     FADE_STEP_MS       = 10;
constexpr uint64_t FADE_US            = 180000;
constexpr uint64_t FADE_PAUSE_MS      = 2000; // A text that keeps changing, such as one with a spinner, does not fade
constexpr ULONG    TIMER_TOLERANCE_MS = 50;
constexpr uint32_t NOTICE_COLOR       = 0xFFFF9580;
constexpr float    FILL_INSET         = 3;     // Between a widget's background and the edges of the bar
constexpr float    IMAGE_GAP          = 6;     // Between a picture and the text
constexpr float    IMAGE_SCALE        = 1.25f; // Unless its size is set, from that of the font
constexpr float    HOVER_MARGIN       = 6;     // The highlight reaches at least this far beside the text

static uint64_t wall_us(void) {
    FILETIME t;
    GetSystemTimePreciseAsFileTime(&t);
    return (((uint64_t)t.dwHighDateTime << 32) | t.dwLowDateTime) / 10;
}

static bool is_telltale(const Item *item) {
    return item->widget.display == DISPLAY_TELLTALE;
}

static Text *lay_out_text(const Item *item, String symbol, const WidgetText *source) {
    Icon       found  = icons_find(&g_app.active->config.icons, symbol, item->widget.config->icon_font);
    bool       hidden = is_telltale(item) || item->widget.strip != nullptr;
    WideString icon   = str_to_wide(g_app.scratch, found.text);
    WideString font   = str_to_wide(g_app.scratch, found.font);
    WideString wide   = str_to_wide(g_app.scratch, str_view(source->data, hidden ? 0 : source->length));
    Text      *text   = text_create(g_app.renderer, icon.data, font.data, wide.data, item->widget.config->max_width);
    arena_clear(&g_app.scratch);
    pictures_make_room(text, &found, g_app.active->config.font_size);
    return text;
}

// The icon in front of the text, unless there is a picture
static String symbol_of(const Item *item, size_t status) {
    String icon = widget_icon(&item->widget, status);
    if (item->widget.strip != nullptr) { // Of the arrow, which points to where the panel opens
        return icon.length > 0 ? icon : g_app.active->config.bottom ? S("up") : S("down");
    }
    return item->widget.image.length > 0 ? (String){} : icon;
}

static float image_size(const Item *item) {
    float size = item->widget.config->image_size;
    return size > 0 ? size : (float)(int)(g_app.active->config.font_size * IMAGE_SCALE);
}

float draw_image_width(const Item *item, const Text *text) {
    return item->widget.image.length == 0 || item->widget.strip != nullptr
               ? 0
               : image_size(item) + (text_width(text) > 0 ? IMAGE_GAP : 0);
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
        Text *text     = lay_out_text(item, symbol_of(item, i), widest);
        float width    = text != nullptr ? text_width(text) : 0;
        item->reserved = width > item->reserved ? width : item->reserved;
        text_destroy(text);
    }
}

// Differs when the widget has to be drawn again although its text did not change, or that does not matter: the text of
// a telltale is only for screen readers and other programs, except that a widget without any is hidden
static size_t look_of(const Item *item, size_t index) {
    bool follows = widget_shows_status(&item->widget) || item->widget.config->look_count > 0;
    return item->widget.texts[index].length == 0 ? 0 : follows ? item->widget.statuses[index] + 2 : 1;
}
static bool needs_layout(const Item *item, size_t index, bool changed) {
    return (changed && !is_telltale(item)) || item->texts[index] == nullptr ||
           look_of(item, index) != item->shown[index];
}

static bool update_text(Item *item, size_t index, bool fade) {
    Text *text         = lay_out_text(item, symbol_of(item, item->widget.statuses[index]), &item->widget.texts[index]);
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

Text *draw_text_on(const Item *item, size_t bar) {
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
        const Text *text   = draw_text_on(item, index);
        item->width[index] = 0;
        if (text != nullptr) {
            float width        = item->widget.strip != nullptr ? strip_width(item, text) : text_width(text);
            item->width[index] = (width > item->reserved ? width : item->reserved) + draw_image_width(item, text) +
                                 2 * item->widget.config->padding;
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
    profile_end_fade(profile);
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

float draw_hover_margin(const Item *item) {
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
    size_t            status     = item->widget.statuses[widget_text_index(&item->widget, index)];
    const StatusLook *look       = widget_look(&item->widget, status);
    uint32_t          background = look != nullptr && look->background != 0 ? look->background : style->background;
    uint32_t          border     = look != nullptr && look->border != 0 ? look->border : style->border;
    if (style_own(colors, background, 0) != 0) {
        surface_fill(surface, x, FILL_INSET, width, height, style->radius, background);
    }
    if (border != 0) {
        surface_outline(surface, x, FILL_INSET, width, height, style->radius, style->border_width,
                        style_own(colors, border, colors->foreground));
    }
    bool hovered = item == g_app.hover && index == g_app.hover_bar;
    bool focused = item == g_app.focus && index == g_app.focus_bar;
    if ((hovered || focused) && item->widget.strip == nullptr) {
        float margin = draw_hover_margin(item);
        style_highlight(colors, surface, x - margin, FILL_INSET, width + 2 * margin, height, style->radius,
                        colors->background);
    }
    uint32_t own      = widget_alerts(&item->widget, status) && style->alert != 0 ? style->alert : style->foreground;
    own               = look != nullptr && look->foreground != 0 ? look->foreground : own;
    uint32_t    color = style_own(colors, own, colors->foreground);
    const Text *text  = draw_text_on(item, index);
    float       start = x + style->padding;
    if (item->widget.strip != nullptr) {
        size_t selected = focused ? g_app.focus_part : hovered ? g_app.hover_part : SIZE_MAX;
        if (text != nullptr) {
            strip_draw(surface, item, text, start, selected, color);
        }
        return;
    }
    if (text != nullptr && item->widget.image.length > 0) {
        float size = image_size(item);
        pictures_draw(surface, item->widget.image, start, (config->height - size) / 2, size, size, style->image_radius,
                      color);
        start += draw_image_width(item, text);
    }
    if (old != nullptr) {
        pictures_text(surface, colors, old, start, 0, config->height, color_with_opacity(color, 1 - progress));
        color = color_with_opacity(color, progress);
    }
    if (text != nullptr) {
        pictures_text(surface, colors, text, start, 0, config->height, color);
    }
}

static bool draw_bar(size_t index) {
    const Bar     *bar     = &g_app.bars[index];
    const Profile *profile = g_app.active;
    lay_out(index);
    if (g_app.style.radius > 0 && g_app.style.backdrop == BACKDROP_NONE) { // Otherwise Windows cuts off the corners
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

void draw_all(void) {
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

void draw_fade(void) {
    bool over = fade_progress() >= 1;
    draw_all();
    if (over) {
        profile_end_fade(g_app.active);
    }
}

// One timer serves all widgets: it fires when the next one is due
void draw_update(bool redraw) {
    Profile *profile            = g_app.active;
    uint64_t now                = wall_us() / 1000;
    uint64_t next               = now + USER_TIMER_MAXIMUM;
    String   monitors[MAX_BARS] = {};
    bool     fading             = false;
    bool     silent             = false; // Something changed that is not drawn
    bool     moved              = false; // From the open panel to the bar, or back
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
        bool pictured    = item->widget.image_changed;
        if (pictured) { // An icon may have to go or to come
            item->widget.image_changed = false;
            item->was_measured         = false;
            redraw                     = true;
        }
        if (item->widget.strip_changed) {
            item->widget.strip_changed = false;
            redraw                     = true;
            moved                      = moved || popup_owner() == item;
            if (item == g_app.focus) {
                g_app.focus_part = strip_follow(item, g_app.focus_part, &g_app.focus_key);
            }
        }
        for (size_t t = 0; t < count; t++) {
            if (needs_layout(item, t, pictured || (changed >> t & 1) != 0)) {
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
    if (moved) {
        popup_refresh();
    }
    now = wall_us() / 1000;
    SetCoalescableTimer(g_app.window, TIMER_WIDGETS, next > now ? (UINT)(next - now) : 0, nullptr, TIMER_TOLERANCE_MS);
}

void draw_wake(WPARAM widget) {
    if (widget == popup_id()) {
        popup_refresh();
        return;
    }
    // Looked up, because the message may have been sent by a widget that a reload has removed
    for (size_t i = 0; g_app.renderer != nullptr && i < g_app.active->count; i++) {
        if ((WPARAM)&g_app.active->items[i].widget == widget) {
            widget_wake(&g_app.active->items[i].widget);
            draw_update(false);
        }
    }
}

void draw_wake_all(void) {
    for (size_t i = 0; g_app.renderer != nullptr && i < g_app.active->count; i++) {
        widget_wake(&g_app.active->items[i].widget);
    }
    if (g_app.renderer != nullptr) {
        draw_update(false);
    }
}
