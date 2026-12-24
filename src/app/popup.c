#include "app/popup.h"

#include "app/mouse.h"
#include "platform/accessible.h"
#include "platform/motion.h"

#include <string.h>
#include <windowsx.h>

constexpr size_t SCRATCH_CHUNK  = 4 * 1024;
constexpr float  BASE_FONT_SIZE = 13; // The one that panels are laid out for
constexpr float  ITEM_RADIUS    = 5;
constexpr int    MONITOR_MARGIN = 8;
constexpr float  OPEN_SECONDS   = 0.16f;
constexpr float  CLOSE_SECONDS  = 0.12f;
constexpr float  OPEN_DISTANCE  = 8; // It comes this far from the bar while it opens

constexpr UINT WM_BRIM_ACCESS = WM_APP + 1; // From a screen reader; see accessible.h
constexpr int  FIRST_TEXT_ID  = 10000;      // For its items without an action

enum { TIMER_REFRESH = 1, TIMER_CLOSED };
constexpr float SLIDER_KNOB  = 14;
constexpr float SLIDER_TRACK = 4;

static const wchar_t POPUP_CLASS[] = L"BrimPopup";

static struct {
    HWND         window; // nullptr while closed
    PopupOptions options;
    float        scale; // From the panel's units to device-independent pixels
    Panel        panel;
    PanelView    view;
    Surface     *surface;
    Accessible  *accessible;
    Arena       *scratch;
    Text        *texts[PANEL_MAX_ITEMS];
    int          selected, drag; // Actions of items, which stay the same when a panel is built again; or 0
    bool         by_keyboard;    // How it was selected
    LPARAM       pointer;        // Its last position, or -1
    HWND         closing;        // The previous one while it fades, or nullptr
    Surface     *closing_surface;
} g_popup;

static void free_texts(void) {
    for (size_t i = 0; i < PANEL_MAX_ITEMS; i++) {
        text_destroy(g_popup.texts[i]);
        g_popup.texts[i] = nullptr;
    }
}

static void build(void) {
    free_texts();
    panel_build(&g_popup.panel, &g_popup.view);
    for (size_t i = 0; i < g_popup.view.count; i++) {
        const PanelItem *item = &g_popup.view.items[i];
        const wchar_t   *text = str_to_wide(g_popup.scratch, s((char *)item->text)).data;
        float            room = (item->width - item->indent) * g_popup.scale;
        g_popup.texts[i] =
            text_create(g_popup.options.renderer, item->icon ? text : L"", L"", item->icon ? L"" : text, room);
    }
    arena_clear(&g_popup.scratch);
    if (panel_item(&g_popup.view, g_popup.selected) == nullptr) {
        g_popup.selected = 0;
    }
}

static float measure(String text, bool icon) {
    const wchar_t *wide  = str_to_wide(g_popup.scratch, text).data;
    Text          *laid  = text_create(g_popup.options.renderer, icon ? wide : L"", L"", icon ? L"" : wide, 100000);
    float          width = laid != nullptr ? text_width(laid) / g_popup.scale : 0;
    text_destroy(laid);
    return width;
}

static void draw_slider(const PanelItem *item) {
    const Style *style = &g_popup.options.style;
    float        scale = g_popup.scale, knob = SLIDER_KNOB * scale, track = SLIDER_TRACK * scale;
    float        x = item->x * scale, middle = (item->y + item->height / 2) * scale, width = item->width * scale;
    float        at    = (width - knob) * item->level; // Left edge of the knob
    uint32_t     color = style->contrast ? style->highlight : style->accent;
    surface_fill(g_popup.surface, x, middle - track / 2, width, track, track / 2,
                 style_faded(style, style->foreground, 0.25f));
    surface_fill(g_popup.surface, x, middle - track / 2, at + knob / 2, track, track / 2, color);
    surface_fill(g_popup.surface, x + at, middle - knob / 2, knob, knob, knob / 2, color);
}

static void draw_graph(const PanelItem *item) {
    constexpr float COLUMN_GAP = 1, INSET = 4;
    const Style    *style  = &g_popup.options.style;
    const History  *graph  = item->graph;
    float           scale  = g_popup.scale;
    float           step   = (item->width - 2 * INSET) / (float)HISTORY_CAP;
    float           height = item->height - 2 * INSET;
    uint32_t        color  = style->contrast ? style->highlight : style->accent;
    surface_fill(g_popup.surface, item->x * scale, item->y * scale, item->width * scale, item->height * scale,
                 ITEM_RADIUS * scale, style_faded(style, style->foreground, 0.08f));
    for (size_t i = 0; i < graph->count; i++) { // The latest one is at the right
        float share = history_at(graph, i) / item->level;
        float bar   = 1 + (height - 1) * (share < 0 ? 0 : share < 1 ? share : 1);
        float x     = item->x + INSET + (float)(HISTORY_CAP - graph->count + i) * step;
        surface_fill(g_popup.surface, x * scale, (item->y + INSET + height - bar) * scale, (step - COLUMN_GAP) * scale,
                     bar * scale, 0, color);
    }
}

static void draw_item(size_t index) {
    const Style     *style = &g_popup.options.style;
    const PanelItem *item  = &g_popup.view.items[index];
    const Text      *text  = g_popup.texts[index];
    float            scale = g_popup.scale;
    float            x = item->x * scale, y = item->y * scale, width = item->width * scale;
    float            height = item->height * scale;
    uint32_t         under  = style->background | 0xFF000000;
    uint32_t         color  = item->role == PANEL_DIM ? style_faded(style, style->foreground, 0.5f)
                              : item->role == PANEL_ACCENT || item->role == PANEL_ON_ACCENT ? under
                                                                                            : style->foreground;
    color                   = style_own(style, item->foreground, color);
    bool selected           = item->action != 0 && item->action == g_popup.selected;
    if (item->role == PANEL_SLIDER) {
        if (selected && g_popup.by_keyboard) {
            style_highlight(style, g_popup.surface, x, y, width, height, ITEM_RADIUS * scale, under);
        }
        draw_slider(item);
        return;
    }
    if (item->role == PANEL_GRAPH) {
        draw_graph(item);
        return;
    }
    if (item->role == PANEL_ACCENT) {
        surface_fill(g_popup.surface, x, y, width, height, ITEM_RADIUS * scale, style->accent);
    }
    if (style_own(style, item->background, 0) != 0) {
        surface_fill(g_popup.surface, x, y, width, height, ITEM_RADIUS * scale, item->background);
    }
    if (selected && item->role == PANEL_ACCENT && !style->contrast) {
        surface_fill(g_popup.surface, x, y, width, height, ITEM_RADIUS * scale, color_with_opacity(under, 0.25f));
    } else if (selected) {
        style_highlight(style, g_popup.surface, x, y, width, height, ITEM_RADIUS * scale,
                        item->role == PANEL_ACCENT ? style->accent : under);
    }
    if (text != nullptr) {
        float offset = item->indent > 0 ? item->indent * scale : (width - text_width(text)) / 2;
        surface_text(g_popup.surface, text, x + offset, y, height, color);
    }
}

static void draw(void) {
    const Style *style = &g_popup.options.style;
    float        width = g_popup.view.width * g_popup.scale, height = g_popup.view.height * g_popup.scale;
    surface_begin(g_popup.surface, 0);
    surface_fill(g_popup.surface, 0, 0, width, height, style->backdrop != BACKDROP_NONE ? 0 : style->radius,
                 style->background);
    surface_outline(g_popup.surface, 0, 0, width, height, style->radius, style->border_width, style->border);
    for (size_t i = 0; i < g_popup.view.count; i++) {
        draw_item(i);
    }
    if (!surface_end(g_popup.surface)) {
        PostMessageW(g_popup.window, WM_CLOSE, 0, 0);
    }
    accessible_update(g_popup.accessible);
}

// Gives the window the size of the panel and a surface that fits it
static bool place(void) {
    const PopupOptions *options = &g_popup.options;
    float               px      = g_popup.scale * (float)options->dpi / 96;
    int                 width   = (int)(g_popup.view.width * px + 0.5f);
    int                 height  = (int)(g_popup.view.height * px + 0.5f);
    int                 x       = options->center_x - width / 2;
    int                 right   = (int)options->monitor.right - MONITOR_MARGIN - width;
    int                 left    = (int)options->monitor.left + MONITOR_MARGIN;
    x                           = x > right ? right : x;
    x                           = x < left ? left : x;
    surface_destroy(g_popup.surface);
    SetWindowPos(g_popup.window, nullptr, x, options->above ? options->edge - height : options->edge, width, height,
                 SWP_NOZORDER | SWP_NOACTIVATE);
    g_popup.surface =
        surface_create(options->renderer, g_popup.window, (uint32_t)width, (uint32_t)height, (float)options->dpi);
    return g_popup.surface != nullptr;
}

void popup_refresh(void) {
    if (g_popup.window != nullptr) {
        float width = g_popup.view.width, height = g_popup.view.height;
        build();
        if ((width != g_popup.view.width || height != g_popup.view.height) && !place()) {
            popup_close();
            return;
        }
        draw();
    }
}

// In the panel's units
static float to_panel(int pixels) {
    return (float)pixels * 96 / (float)g_popup.options.dpi / g_popup.scale;
}

static const PanelItem *item_at(LPARAM position) {
    float x = to_panel(GET_X_LPARAM(position)), y = to_panel(GET_Y_LPARAM(position));
    for (size_t i = 0; i < g_popup.view.count; i++) {
        const PanelItem *item = &g_popup.view.items[i];
        if (item->action != 0 && x >= item->x && x < item->x + item->width && y >= item->y &&
            y < item->y + item->height) {
            return item;
        }
    }
    return nullptr;
}

static void select_item(int action, bool by_keyboard) {
    if (action != g_popup.selected || by_keyboard != g_popup.by_keyboard) {
        g_popup.selected    = action;
        g_popup.by_keyboard = by_keyboard;
        draw();
    }
}

static void use_item(int action, float position) {
    position = position < 0 ? 0 : position > 1 ? 1 : position;
    if (panel_click(&g_popup.panel, action, position)) {
        popup_refresh();
    } else {
        popup_close();
    }
}

static void click(const PanelItem *item, LPARAM position) {
    use_item(item->action,
             (to_panel(GET_X_LPARAM(position)) - item->x - SLIDER_KNOB / 2) / (item->width - SLIDER_KNOB));
}

static void scroll(int steps) {
    if (steps != 0) {
        panel_scroll(&g_popup.panel, steps);
        popup_refresh();
    }
}

static void press_key(WPARAM key) {
    constexpr float  STEP   = 0.05f;
    const PanelItem *item   = panel_item(&g_popup.view, g_popup.selected);
    bool             slider = item != nullptr && item->role == PANEL_SLIDER;
    PanelMove        move   = PANEL_NEXT;
    switch (key) {
        case VK_ESCAPE:
            popup_close();
            return;
        case VK_PRIOR:
            scroll(1);
            return;
        case VK_NEXT:
            scroll(-1);
            return;
        case VK_RETURN:
        case VK_SPACE:
            if (item != nullptr && !slider) {
                use_item(item->action, 0);
            }
            return;
        case VK_LEFT:
        case VK_RIGHT:
            if (slider) {
                use_item(item->action, item->level + (key == VK_LEFT ? -STEP : STEP));
                return;
            }
            move = key == VK_LEFT ? PANEL_LEFT : PANEL_RIGHT;
            break;
        case VK_UP:
            move = PANEL_UP;
            break;
        case VK_DOWN:
            move = PANEL_DOWN;
            break;
        case VK_TAB:
            move = GetKeyState(VK_SHIFT) < 0 ? PANEL_PREVIOUS : PANEL_NEXT;
            break;
        default:
            return;
    }
    select_item(panel_move(&g_popup.view, g_popup.selected, move), true);
}

// For screen readers

static void list_items(HWND, AccessibleParts *parts) {
    float              px     = g_popup.scale * (float)g_popup.options.dpi / 96;
    const PanelSource *source = &g_popup.options.source;
    String             name =
        str_clip(source->config != nullptr ? source->config->name : s(source->type->name), sizeof(parts->name) - 1);
    memcpy(parts->name, name.data, name.length);
    for (size_t i = 0; i < g_popup.view.count; i++) {
        const PanelItem *item = &g_popup.view.items[i];
        char             text[sizeof(((AccessiblePart *)nullptr)->name)];
        if (panel_describe(&g_popup.view, i, text, sizeof(text))) {
            accessible_add(parts,
                           (AccessiblePart){ .id      = item->action != 0 ? item->action : FIRST_TEXT_ID + (int)i,
                                             .kind    = item->role == PANEL_SLIDER ? PART_SLIDER
                                                        : item->action != 0        ? PART_BUTTON
                                                                                   : PART_TEXT,
                                             .focused = item->action != 0 && item->action == g_popup.selected &&
                                                        g_popup.by_keyboard,
                                             .level   = item->level,
                                             .rect    = { (LONG)(item->x * px), (LONG)(item->y * px),
                                                          (LONG)((item->x + item->width) * px),
                                                          (LONG)((item->y + item->height) * px) } },
                           s(text));
        }
    }
    accessible_sort(parts);
}

static void obey_screen_reader(int id, LPARAM what) {
    const PanelItem *item = panel_item(&g_popup.view, id);
    if (item == nullptr) {
        return;
    }
    select_item(id, true);
    if (what == ACCESSIBLE_USE || what >= 0) {
        use_item(id, what >= 0 ? (float)what / 1000 : 0);
    }
}

static void finish_closing(void) {
    HWND window     = g_popup.closing;
    g_popup.closing = nullptr;
    surface_destroy(g_popup.closing_surface);
    g_popup.closing_surface = nullptr;
    if (window != nullptr) {
        DestroyWindow(window);
    }
}
static LRESULT CALLBACK popup_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    if (message == WM_TIMER && wparam == TIMER_CLOSED) {
        finish_closing();
        return 0;
    }
    if (window != g_popup.window) {
        return DefWindowProcW(window, message, wparam, lparam); // Being created or destroyed
    }
    switch (message) {
        case WM_GETOBJECT:
            return accessible_answer(&g_popup.accessible, list_items, WM_BRIM_ACCESS, window, wparam, lparam);
        case WM_BRIM_ACCESS:
            obey_screen_reader((int)wparam, lparam);
            return 0;
        case WM_LBUTTONDOWN: {
            const PanelItem *item = item_at(lparam);
            if (item != nullptr) {
                if (item->role == PANEL_SLIDER) {
                    g_popup.drag = item->action;
                    SetCapture(window);
                }
                click(item, lparam);
            }
            return 0;
        }
        case WM_MOUSEMOVE: {
            const PanelItem *item = panel_item(&g_popup.view, g_popup.drag);
            if (item != nullptr && item->role == PANEL_SLIDER) {
                click(item, lparam);
                return 0;
            }
            // Windows also sends this when the pointer rests and the window has changed
            if (lparam != g_popup.pointer) {
                g_popup.pointer = lparam;
                item            = item_at(lparam);
                mouse_track_leave(window);
                select_item(item != nullptr ? item->action : 0, false);
            }
            return 0;
        }
        case WM_LBUTTONUP:
            ReleaseCapture();
            return 0;
        case WM_CAPTURECHANGED:
            g_popup.drag = 0;
            return 0;
        case WM_MOUSELEAVE:
            g_popup.pointer = -1;
            if (!g_popup.by_keyboard) {
                select_item(0, false);
            }
            return 0;
        case WM_MOUSEWHEEL:
            scroll(mouse_wheel_steps(wparam));
            return 0;
        case WM_KEYDOWN:
            press_key(wparam);
            return 0;
        case WM_TIMER:
            panel_tick(&g_popup.panel);
            popup_refresh();
            return 0;
        case WM_NCACTIVATE:
            return DefWindowProcW(window, message, TRUE, lparam); // See backdrop.h
        case WM_ACTIVATE:
            if (LOWORD(wparam) == WA_INACTIVE) {
                PostMessageW(window, WM_CLOSE, 0, 0); // Not in the middle of the change
            }
            return 0;
        case WM_DPICHANGED:
        case WM_CLOSE:
            popup_close();
            return 0;
    }
    return DefWindowProcW(window, message, wparam, lparam);
}

static bool create_window(void) {
    HINSTANCE instance = GetModuleHandleW(nullptr);
    WNDCLASSW class    = { .lpfnWndProc   = popup_proc,
                           .hInstance     = instance,
                           .lpszClassName = POPUP_CLASS,
                           .hCursor       = LoadCursorW(nullptr, IDC_ARROW) };
    RegisterClassW(&class); // Fails harmlessly from the second time on
    g_popup.window = CreateWindowExW(WS_EX_NOREDIRECTIONBITMAP | WS_EX_TOOLWINDOW | WS_EX_TOPMOST, POPUP_CLASS, L"brim",
                                     WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, instance, nullptr);
    return g_popup.window != nullptr;
}

bool popup_open(const PopupOptions *options) {
    popup_close();
    g_popup.options     = *options;
    g_popup.scale       = options->font_size / BASE_FONT_SIZE;
    g_popup.selected    = 0;
    g_popup.drag        = 0;
    g_popup.pointer     = -1;
    g_popup.by_keyboard = options->by_keyboard;
    g_popup.scratch     = arena_create(SCRATCH_CHUNK);
    PanelHost host      = { .window  = options->host,
                            .message = options->message,
                            .wparam  = popup_id(),
                            .script  = options->script,
                            .measure = measure,
                            .history = options->history,
                            .weather = options->weather };
    if (!panel_open(&g_popup.panel, &options->source, &host)) {
        popup_close();
        return false;
    }
    build();
    if (options->by_keyboard) {
        g_popup.selected = panel_move(&g_popup.view, 0, PANEL_NEXT);
    }
    if (!create_window() || !place()) {
        popup_close();
        return false;
    }
    Backdrop backdrop = style_backdrop(&options->style);
    if (backdrop.kind != BACKDROP_NONE) {
        backdrop_set(g_popup.window, &backdrop);
    }
    draw();
    if (g_popup.window == nullptr) {
        return false;
    }
    if (motion_enabled()) {
        float distance = OPEN_DISTANCE * (float)options->dpi / 96;
        surface_fade(g_popup.surface, 0, 1, OPEN_SECONDS);
        if (backdrop.kind == BACKDROP_NONE) { // It would stay in its place
            surface_slide(g_popup.surface, options->above ? distance : -distance, 0);
            surface_slide(g_popup.surface, 0, OPEN_SECONDS);
        }
    }
    ShowWindow(g_popup.window, SW_SHOW);
    SetForegroundWindow(g_popup.window); // Losing this is how it notices clicks elsewhere
    if (g_popup.panel.interval_ms > 0) {
        SetTimer(g_popup.window, TIMER_REFRESH, g_popup.panel.interval_ms, nullptr);
    }
    return true;
}

void popup_close(void) {
    HWND     window  = g_popup.window;
    Surface *surface = g_popup.surface;
    g_popup.window   = nullptr; // Its last messages are none of our business
    g_popup.surface  = nullptr;
    accessible_close(&g_popup.accessible);
    free_texts();
    panel_close(&g_popup.panel);
    if (g_popup.scratch != nullptr) {
        ArenaFree(g_popup.scratch);
        g_popup.scratch = nullptr;
    }
    if (window == nullptr) {
        return;
    }
    finish_closing(); // The one before
    g_popup.closing         = window;
    g_popup.closing_surface = surface;
    if (g_popup.options.style.backdrop != BACKDROP_NONE) {
        backdrop_set(window, &(Backdrop){});
    }
    KillTimer(window, TIMER_REFRESH);
    if (surface != nullptr && motion_enabled() &&
        SetTimer(window, TIMER_CLOSED, (UINT)(CLOSE_SECONDS * 1000), nullptr) != 0) {
        surface_fade(surface, 1, 0, CLOSE_SECONDS);
    } else {
        finish_closing();
    }
}

void popup_destroy(void) {
    popup_close();
    finish_closing();
}
const void *popup_owner(void) {
    return g_popup.window != nullptr ? g_popup.options.owner : nullptr;
}

WPARAM popup_id(void) {
    return (WPARAM)&g_popup;
}
