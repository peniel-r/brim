#include "app/popup.h"

#include "app/mouse.h"

#include <windowsx.h>

constexpr size_t SCRATCH_CHUNK  = 4 * 1024;
constexpr float  BASE_FONT_SIZE = 13; // The one that panels are laid out for
constexpr float  RADIUS         = 8;
constexpr float  ITEM_RADIUS    = 5;
constexpr int    MONITOR_MARGIN = 8;
constexpr size_t NO_ITEM        = SIZE_MAX;
constexpr float  SLIDER_KNOB    = 14;
constexpr float  SLIDER_TRACK   = 4;

static const wchar_t POPUP_CLASS[] = L"BrimPopup";

static struct {
    HWND         window; // nullptr while closed
    PopupOptions options;
    float        scale; // From the panel's units to device-independent pixels
    Panel        panel;
    PanelView    view;
    Surface     *surface;
    Arena       *scratch;
    Text        *texts[PANEL_MAX_ITEMS];
    size_t       hover, drag; // Items or NO_ITEM
} g_popup;

static uint32_t with_opacity(uint32_t color, float opacity) {
    return (color & 0xFFFFFF) | (uint32_t)((float)(color >> 24) * opacity) << 24;
}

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
            text_create(g_popup.options.renderer, item->icon ? text : L"", item->icon ? L"" : text, room);
    }
    arena_clear(&g_popup.scratch);
}

static void draw_slider(const PanelItem *item) {
    float    scale = g_popup.scale, knob = SLIDER_KNOB * scale, track = SLIDER_TRACK * scale;
    float    x = item->x * scale, middle = (item->y + item->height / 2) * scale, width = item->width * scale;
    float    at    = (width - knob) * item->level; // Left edge of the knob
    uint32_t color = g_popup.options.foreground;
    surface_fill(g_popup.surface, x, middle - track / 2, width, track, track / 2, with_opacity(color, 0.25f));
    surface_fill(g_popup.surface, x, middle - track / 2, at + knob / 2, track, track / 2, color);
    surface_fill(g_popup.surface, x + at, middle - knob / 2, knob, knob, knob / 2, color);
}

static void draw_item(size_t index) {
    const PopupOptions *options = &g_popup.options;
    const PanelItem    *item    = &g_popup.view.items[index];
    const Text         *text    = g_popup.texts[index];
    float               scale   = g_popup.scale;
    float               x = item->x * scale, y = item->y * scale, width = item->width * scale;
    float               height = item->height * scale;
    uint32_t            color  = item->role == PANEL_DIM      ? with_opacity(options->foreground, 0.5f)
                                 : item->role == PANEL_ACCENT ? options->background | 0xFF000000
                                                              : options->foreground;
    if (item->role == PANEL_SLIDER) {
        draw_slider(item);
        return;
    }
    if (item->role == PANEL_ACCENT) {
        surface_fill(g_popup.surface, x, y, width, height, ITEM_RADIUS * scale, options->foreground);
    }
    if (index == g_popup.hover) {
        surface_fill(g_popup.surface, x, y, width, height, ITEM_RADIUS * scale, options->hover);
    }
    if (text != nullptr) {
        float offset = item->indent > 0 ? item->indent * scale : (width - text_width(text)) / 2;
        surface_text(g_popup.surface, text, x + offset, y, height, color);
    }
}

static void draw(void) {
    const PopupOptions *options = &g_popup.options;
    float               width = g_popup.view.width * g_popup.scale, height = g_popup.view.height * g_popup.scale;
    surface_begin(g_popup.surface, 0);
    surface_fill(g_popup.surface, 0, 0, width, height, RADIUS, with_opacity(options->foreground, 0.2f));
    surface_fill(g_popup.surface, 1, 1, width - 2, height - 2, RADIUS - 1, options->background | 0xFF000000);
    for (size_t i = 0; i < g_popup.view.count; i++) {
        draw_item(i);
    }
    if (!surface_end(g_popup.surface)) {
        PostMessageW(g_popup.window, WM_CLOSE, 0, 0);
    }
}

void popup_refresh(void) {
    if (g_popup.window != nullptr) {
        build();
        draw();
    }
}

// In the panel's units
static float to_panel(int pixels) {
    return (float)pixels * 96 / (float)g_popup.options.dpi / g_popup.scale;
}

static size_t item_at(LPARAM position) {
    float x = to_panel(GET_X_LPARAM(position)), y = to_panel(GET_Y_LPARAM(position));
    for (size_t i = 0; i < g_popup.view.count; i++) {
        const PanelItem *item = &g_popup.view.items[i];
        if (item->action != 0 && x >= item->x && x < item->x + item->width && y >= item->y &&
            y < item->y + item->height) {
            return i;
        }
    }
    return NO_ITEM;
}

static void set_hover(size_t item) {
    if (item != g_popup.hover) {
        g_popup.hover = item;
        draw();
    }
}

static void click(size_t index, LPARAM position) {
    const PanelItem *item = &g_popup.view.items[index];
    float            at = (to_panel(GET_X_LPARAM(position)) - item->x - SLIDER_KNOB / 2) / (item->width - SLIDER_KNOB);
    at                  = at < 0 ? 0 : at > 1 ? 1 : at;
    if (panel_click(&g_popup.panel, item->action, at)) {
        popup_refresh();
    } else {
        popup_close();
    }
}

static LRESULT CALLBACK popup_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    if (window != g_popup.window) {
        return DefWindowProcW(window, message, wparam, lparam); // Being created or destroyed
    }
    switch (message) {
        case WM_LBUTTONDOWN: {
            size_t item = item_at(lparam);
            if (item != NO_ITEM) {
                if (g_popup.view.items[item].role == PANEL_SLIDER) {
                    g_popup.drag = item;
                    SetCapture(window);
                }
                click(item, lparam);
            }
            return 0;
        }
        case WM_MOUSEMOVE:
            if (g_popup.drag < g_popup.view.count) {
                click(g_popup.drag, lparam);
                return 0;
            }
            mouse_track_leave(window);
            set_hover(item_at(lparam));
            return 0;
        case WM_LBUTTONUP:
            ReleaseCapture();
            return 0;
        case WM_CAPTURECHANGED:
            g_popup.drag = NO_ITEM;
            return 0;
        case WM_MOUSELEAVE:
            set_hover(NO_ITEM);
            return 0;
        case WM_MOUSEWHEEL: {
            int steps = mouse_wheel_steps(wparam);
            if (steps != 0) {
                panel_scroll(&g_popup.panel, steps);
                popup_refresh();
            }
            return 0;
        }
        case WM_KEYDOWN:
            if (wparam == VK_ESCAPE) {
                popup_close();
            }
            return 0;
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
    const PopupOptions *options  = &g_popup.options;
    HINSTANCE           instance = GetModuleHandleW(nullptr);
    WNDCLASSW           class    = { .lpfnWndProc   = popup_proc,
                                     .hInstance     = instance,
                                     .lpszClassName = POPUP_CLASS,
                                     .hCursor       = LoadCursorW(nullptr, IDC_ARROW) };
    RegisterClassW(&class); // Fails harmlessly from the second time on
    float px     = g_popup.scale * (float)options->dpi / 96;
    int   width  = (int)(g_popup.view.width * px + 0.5f);
    int   height = (int)(g_popup.view.height * px + 0.5f);
    int   x      = options->center_x - width / 2;
    int   right  = (int)options->monitor.right - MONITOR_MARGIN - width;
    int   left   = (int)options->monitor.left + MONITOR_MARGIN;
    x            = x > right ? right : x;
    x            = x < left ? left : x;
    HWND window  = CreateWindowExW(WS_EX_NOREDIRECTIONBITMAP | WS_EX_TOOLWINDOW | WS_EX_TOPMOST, POPUP_CLASS, L"brim",
                                   WS_POPUP, x, options->above ? options->edge - height : options->edge, width, height,
                                   nullptr, nullptr, instance, nullptr);
    if (window == nullptr) {
        return false;
    }
    g_popup.window  = window;
    g_popup.surface = surface_create(options->renderer, window, (uint32_t)width, (uint32_t)height, (float)options->dpi);
    return g_popup.surface != nullptr;
}

bool popup_open(const PopupOptions *options) {
    popup_close();
    g_popup.options = *options;
    g_popup.scale   = options->font_size / BASE_FONT_SIZE;
    g_popup.hover   = NO_ITEM;
    g_popup.drag    = NO_ITEM;
    g_popup.scratch = arena_create(SCRATCH_CHUNK);
    if (!panel_open(&g_popup.panel, options->type, options->host, options->message, popup_id())) {
        popup_close();
        return false;
    }
    build();
    if (!create_window()) {
        popup_close();
        return false;
    }
    draw();
    ShowWindow(g_popup.window, SW_SHOW);
    SetForegroundWindow(g_popup.window); // Losing this is how it notices clicks elsewhere
    return true;
}

void popup_close(void) {
    HWND window    = g_popup.window;
    g_popup.window = nullptr; // Its last messages are none of our business
    free_texts();
    surface_destroy(g_popup.surface);
    g_popup.surface = nullptr;
    panel_close(&g_popup.panel);
    if (g_popup.scratch != nullptr) {
        ArenaFree(g_popup.scratch);
        g_popup.scratch = nullptr;
    }
    if (window != nullptr) {
        DestroyWindow(window);
    }
}

const void *popup_owner(void) {
    return g_popup.window != nullptr ? g_popup.options.owner : nullptr;
}

WPARAM popup_id(void) {
    return (WPARAM)&g_popup;
}
