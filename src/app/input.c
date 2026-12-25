#include "app/input.h"

#include "app/draw.h"
#include "app/events.h"
#include "app/popup.h"
#include "app/view.h"
#include "ipc/ipc.h"

#include <stdio.h>
#include <string.h>

constexpr int PANEL_GAP = 6;     // Between the bar and a panel, in physical pixels
constexpr int NOTICE_ID = 10000; // For screen readers; a widget has its index + 1

static bool reacts(const Item *item) {
    return widget_reacts(&item->widget) || (item->widget.config->name.length > 0 && ipc_has_subscribers());
}

Item *input_item_at(size_t bar, float x) {
    Profile *profile = g_app.active;
    for (size_t i = 0; i < profile->count; i++) {
        Item *item   = &profile->items[i];
        float margin = draw_hover_margin(item);
        if (item->width[bar] > 0 && x >= item->x[bar] - margin && x < item->x[bar] + item->width[bar] + margin &&
            reacts(item)) {
            return item;
        }
    }
    return nullptr;
}

void input_hover(size_t bar, Item *item) {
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

// `center_x` is in physical pixels of the screen
static PopupOptions panel_options(size_t bar_index, const Item *item, const PanelSource *source, int center_x) {
    const Bar    *bar    = &g_app.bars[bar_index];
    const Config *config = &g_app.active->config;
    return (PopupOptions){
        .owner     = item != nullptr ? (const void *)item : source->type,
        .source    = *source,
        .history   = find_history(source),
        .weather   = find_weather(item),
        .script    = &g_app.active->script,
        .renderer  = g_app.renderer,
        .host      = g_app.window,
        .message   = WM_BRIM_WIDGET,
        .font_size = config->font_size,
        .style     = style_panel(&g_app.active->config),
        .monitor   = bar->monitor,
        .center_x  = center_x,
        .edge      = bar->bottom ? bar->rect.top - PANEL_GAP : bar->rect.bottom + PANEL_GAP,
        .above     = bar->bottom,
        .dpi       = GetDpiForWindow(bar->window),
    };
}

// `center` is where on the bar the panel should be
static bool open_at(size_t bar, const Item *item, const PanelSource *source, float center, bool by_keyboard) {
    float        px      = (float)GetDpiForWindow(g_app.bars[bar].window) / 96;
    PopupOptions options = panel_options(bar, item, source, g_app.bars[bar].rect.left + (int)(center * px));
    options.by_keyboard  = by_keyboard;
    return popup_open(&options);
}

bool input_open_panel(size_t bar, const Item *item, const PanelSource *source, bool by_keyboard) {
    float center = item != nullptr ? item->x[bar] + item->width[bar] / 2 : g_app.bars[bar].width / 2;
    return open_at(bar, item, source, center, by_keyboard);
}

const Item *input_opener(size_t bar, String panel) {
    for (size_t i = 0; bar < g_app.bar_count && i < g_app.active->count; i++) {
        const Item *item = &g_app.active->items[i];
        if (item->width[bar] > 0 && StrEq(widget_panel(&item->widget), panel)) {
            return item;
        }
    }
    return nullptr;
}

void input_hold_panel(HeldPanel *held) {
    const PopupOptions *options = popup_options();
    *held                       = (HeldPanel){};
    if (options != nullptr) {
        const PanelSource *source = &options->source;
        String             name   = source->config != nullptr ? source->config->name : s(source->type->name);
        snprintf(held->name, sizeof(held->name), STR_FMT, STR_ARG(name));
        held->monitor  = MonitorFromRect(&options->monitor, MONITOR_DEFAULTTONEAREST);
        held->center_x = options->center_x; // Its widget may have moved, but the panel should not
        popup_detach();
    }
}

void input_restore_panel(const HeldPanel *held) {
    PanelSource source;
    size_t      bar = 0;
    while (bar < g_app.bar_count &&
           MonitorFromWindow(g_app.bars[bar].window, MONITOR_DEFAULTTONEAREST) != held->monitor) {
        bar++;
    }
    if (held->name[0] == '\0') {
        return;
    }
    if (bar == g_app.bar_count || !panel_find(&g_app.active->config.panels, s((char *)held->name), &source)) {
        popup_close();
        return;
    }
    PopupOptions options = panel_options(bar, input_opener(bar, s((char *)held->name)), &source, held->center_x);
    popup_attach(&options);
}

// Where nothing reacts, a right click opens the settings
static void open_settings(size_t bar, float x) {
    PanelSource source;
    const void *owner = popup_owner();
    popup_close();
    if (g_app.notice[0] != '\0') {
        view_notice("");
    } else if (panel_find(&g_app.active->config.panels, S("settings"), &source) && owner != source.type) {
        open_at(bar, nullptr, &source, x, false);
    }
}

// `item` is nullptr if there is no widget
static void use_item(size_t bar, Item *item, MouseInput input, bool by_keyboard) {
    const void *owner = popup_owner();
    if (input.action != MOUSE_SCROLL) {
        popup_close();
    }
    if (g_app.notice[0] != '\0') {
        view_notice("");
        return;
    }
    if (item == nullptr || !reacts(item)) {
        return;
    }
    event_mouse(&g_app.scratch, &item->widget, &input);
    if (input.action == MOUSE_LEFT && widget_panel(&item->widget).length > 0) {
        PanelSource source;
        if (item != owner && panel_find(&g_app.active->config.panels, widget_panel(&item->widget), &source)) {
            input_open_panel(bar, item, &source, by_keyboard); // A second click only closes it
        }
        return;
    }
    char          error[ERROR_CAP] = {};
    WidgetContext context          = { &g_app.active->script, s(g_app.bars[bar].monitor_name) };
    widget_mouse(&item->widget, &context, &input, error, sizeof(error));
    draw_update(false);
    if (error[0] != '\0') {
        view_notice(error);
    }
}

void input_mouse(size_t bar, float x, MouseInput input) {
    Item *item   = input_item_at(bar, x);
    input.offset = SIZE_MAX;
    if (item != nullptr) {
        size_t            position = 0;
        const WidgetText *source   = &item->widget.texts[widget_text_index(&item->widget, bar)];
        const Text       *text     = draw_text_on(item, bar);
        float             start    = item->x[bar] + item->widget.config->padding + draw_image_width(item, text);
        if (text_hit(text, x - start, &position)) {
            input.offset = str_byte_offset(str_view(source->data, source->length), position);
        }
    }
    if (item == nullptr && input.action == MOUSE_RIGHT) {
        open_settings(bar, x);
        return;
    }
    use_item(bar, item, input, false);
}

// Keyboard and screen readers

void input_select(size_t bar, Item *item) {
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
            input_select(bar, &profile->items[at]);
            return;
        }
    }
}

// Gives the keyboard to a bar, with `item` selected, or the first widget without one
bool input_focus_bar(size_t bar, Item *item) {
    HWND window = g_app.bars[bar].window, from = GetForegroundWindow();
    view_reveal(&g_app.bars[bar]);
    if (from != window) {
        if (!SetForegroundWindow(window)) {
            return false;
        }
        g_app.focus_from = from;
    }
    g_app.focus = nullptr;
    if (item != nullptr) {
        input_select(bar, item);
    } else {
        move_focus(bar, 1);
    }
    return true;
}

void input_leave_bar(void) {
    HWND to = IsWindow(g_app.focus_from) ? g_app.focus_from : GetDesktopWindow();
    SetForegroundWindow(to);
}

bool input_key(size_t bar, WPARAM key) {
    MouseInput input = { .action = MOUSE_LEFT, .offset = SIZE_MAX };
    switch (key) {
        case VK_ESCAPE:
            input_leave_bar();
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

void input_list_widgets(HWND window, AccessibleParts *parts) {
    size_t bar = view_find_bar(window);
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

void input_obey(size_t bar, int id, LPARAM what) {
    Item *item = id > 0 && (size_t)id <= g_app.active->count ? &g_app.active->items[id - 1] : nullptr;
    if (id != NOTICE_ID && (item == nullptr || item->width[bar] == 0)) {
        return; // It was there a moment ago
    }
    if (what == ACCESSIBLE_USE) {
        use_item(bar, item, (MouseInput){ .action = MOUSE_LEFT, .offset = SIZE_MAX }, true);
    } else if (what == ACCESSIBLE_FOCUS) {
        input_focus_bar(bar, item);
    }
}
