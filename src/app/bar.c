#include "app/bar.h"

#include "platform/foreground.h"
#include "platform/motion.h"

#include <shellapi.h>

constexpr LONG  STRIP_PX      = 2;
constexpr float SLIDE_SECONDS = 0.18f; // Has to be shorter than BAR_STEP_MS
constexpr int   STEPS_AWAY    = 2;

static void appbar_message(const Bar *bar, DWORD message, RECT *rect) {
    APPBARDATA data = { .cbSize           = sizeof(data),
                        .hWnd             = bar->window,
                        .uCallbackMessage = WM_BRIM_APPBAR,
                        .uEdge            = bar->bottom ? ABE_BOTTOM : ABE_TOP };
    data.rc         = rect != nullptr ? *rect : (RECT){};
    SHAppBarMessage(message, &data);
    if (rect != nullptr) {
        *rect = data.rc;
    }
}

// Keeps the edge that touches the side of the screen
static RECT with_height(const Bar *bar, RECT rect, LONG height) {
    if (bar->bottom) {
        rect.top = rect.bottom - height;
    } else {
        rect.bottom = rect.top + height;
    }
    return rect;
}

static void move_window(const Bar *bar) {
    RECT rect = bar->rect;
    if (bar->state == BAR_HIDDEN) { // At the edge of the screen, whatever the margin is
        RECT edge = with_height(bar, bar->area, STRIP_PX);
        rect      = (RECT){ rect.left, edge.top, rect.right, edge.bottom };
    }
    SetWindowPos(bar->window, bar->cover != nullptr ? HWND_BOTTOM : HWND_TOPMOST, rect.left, rect.top,
                 rect.right - rect.left, rect.bottom - rect.top, SWP_NOACTIVATE | SWP_SHOWWINDOW);
}

void bar_cover(Bar *bar) {
    bool covered = bar->cover != nullptr;
    bar->cover   = foreground_fullscreen(&bar->monitor, bar->cover);
    if (covered != (bar->cover != nullptr)) {
        move_window(bar);
    }
}

static LONG to_px(const Bar *bar, float size) {
    return MulDiv((int)size, (int)GetDpiForWindow(bar->window), 96);
}

// The part of `area` between the margins
static RECT inside(const Bar *bar, RECT area, const Margin *margin) {
    constexpr float MIN_WIDTH = 400;
    LONG            left = to_px(bar, margin->left), right = to_px(bar, margin->right);
    if (area.right - area.left - left - right < to_px(bar, MIN_WIDTH)) {
        left = right = 0; // This monitor is too narrow for them
    }
    return (RECT){ area.left + left, area.top + to_px(bar, margin->top), area.right - right,
                   area.bottom - to_px(bar, margin->bottom) };
}

void bar_place(Bar *bar, const Config *config) {
    const Margin *margin = &config->margin;
    LONG          height = to_px(bar, margin->top) + to_px(bar, config->height) + to_px(bar, margin->bottom);
    if (bar->reserved) {
        bar->area = with_height(bar, bar->monitor, height);
        appbar_message(bar, ABM_QUERYPOS, &bar->area); // Moves it beside other bars
        bar->area = with_height(bar, bar->area, height);
        appbar_message(bar, ABM_SETPOS, &bar->area);
    } else {
        MONITORINFO info = { .cbSize = sizeof(info) };
        bool        ok   = GetMonitorInfoW(MonitorFromRect(&bar->monitor, MONITOR_DEFAULTTONEAREST), &info);
        bar->area        = with_height(bar, ok ? info.rcWork : bar->monitor, height); // Does not cover the taskbar
    }
    bar->rect = inside(bar, bar->area, margin);
    move_window(bar);
}

static int number_of(const char *name) {
    int number = 0;
    for (; *name != '\0'; name++) {
        number = *name >= '0' && *name <= '9' && number < 1000 ? number * 10 + *name - '0' : 0;
    }
    return number;
}

bool bar_create(Bar *bar, HMONITOR monitor, const wchar_t *window_class, Renderer *renderer, const Config *config) {
    MONITORINFO info = { .cbSize = sizeof(info) };
    if (!GetMonitorInfoW(monitor, &info)) {
        return false;
    }
    *bar = (Bar){ .monitor = info.rcMonitor,
                  .primary = (info.dwFlags & MONITORINFOF_PRIMARY) != 0,
                  .bottom  = config->bottom };
    monitor_name(monitor, bar->monitor_name);
    bar->number = number_of(bar->monitor_name);
    bar->window = CreateWindowExW(WS_EX_NOREDIRECTIONBITMAP | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TOPMOST,
                                  window_class, L"brim", WS_POPUP, bar->monitor.left, bar->monitor.top, 1, 1, nullptr,
                                  nullptr, GetModuleHandleW(nullptr), nullptr);
    if (bar->window == nullptr) {
        return false;
    }
    if (config->reserve_space && !config->auto_hide) {
        appbar_message(bar, ABM_NEW, nullptr);
        bar->reserved = true;
    }
    bar->cover = foreground_fullscreen(&bar->monitor, nullptr);
    bar_place(bar, config);
    LONG  width = bar->rect.right - bar->rect.left, height = bar->rect.bottom - bar->rect.top;
    float dpi    = (float)GetDpiForWindow(bar->window);
    bar->width   = (float)width * 96 / dpi;
    bar->surface = surface_create(renderer, bar->window, (uint32_t)width, (uint32_t)height, dpi);
    if (bar->surface == nullptr) {
        bar_destroy(bar);
        return false;
    }
    return true;
}

void bar_destroy(Bar *bar) {
    accessible_close(&bar->accessible);
    surface_destroy(bar->surface);
    if (bar->reserved) {
        appbar_message(bar, ABM_REMOVE, nullptr);
    }
    DestroyWindow(bar->window);
    *bar = (Bar){};
}

static void slide(const Bar *bar, bool out) {
    LONG  height  = bar->rect.bottom - bar->rect.top;
    float seconds = motion_enabled() ? SLIDE_SECONDS : 0;
    surface_slide(bar->surface, !out ? 0 : (float)(bar->bottom ? height : -height), seconds);
    if (bar->bottom ? bar->area.bottom > bar->rect.bottom : bar->area.top < bar->rect.top) {
        surface_fade(bar->surface, out ? 1 : 0, out ? 0 : 1, seconds); // It ends before the edge of the screen
    }
}

// Windows would show it in the invisible strip, too
static void show_backdrop(const Bar *bar, bool shown) {
    if (bar->backdrop.kind != BACKDROP_NONE) {
        backdrop_set(bar->window, shown ? &bar->backdrop : &(Backdrop){});
    }
}

void bar_set_backdrop(Bar *bar, Backdrop backdrop) {
    BackdropKind before = bar->backdrop.kind;
    bar->backdrop       = backdrop;
    if (before != backdrop.kind && before != BACKDROP_NONE) {
        backdrop_set(bar->window, &(Backdrop){});
    }
    show_backdrop(bar, bar->state == BAR_SHOWN);
}

void bar_reveal(Bar *bar) {
    bar->away = 0;
    if (bar->state != BAR_SHOWN) {
        bar->state = BAR_SHOWN;
        move_window(bar);
        show_backdrop(bar, true);
        slide(bar, false);
    }
}

bool bar_step(Bar *bar, bool busy) {
    POINT at;
    if (bar->state == BAR_HIDING) { // The slide is over by now
        bar->state = BAR_HIDDEN;
        move_window(bar);
    }
    if (bar->state == BAR_HIDDEN) {
        return false;
    }
    bar->away = busy || (GetCursorPos(&at) && PtInRect(&bar->area, at)) ? 0 : bar->away + 1;
    if (bar->away > STEPS_AWAY) {
        bar->state = BAR_HIDING;
        show_backdrop(bar, false);
        slide(bar, true);
    }
    return true;
}
