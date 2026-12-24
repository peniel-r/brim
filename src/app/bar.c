#include "app/bar.h"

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
    RECT rect = bar->state == BAR_HIDDEN ? with_height(bar, bar->rect, STRIP_PX) : bar->rect;
    SetWindowPos(bar->window, HWND_TOPMOST, rect.left, rect.top, rect.right - rect.left, rect.bottom - rect.top,
                 SWP_NOACTIVATE | SWP_SHOWWINDOW);
}

void bar_place(Bar *bar, const Config *config) {
    LONG height = MulDiv((int)config->height, (int)GetDpiForWindow(bar->window), 96);
    if (bar->reserved) {
        bar->rect = with_height(bar, bar->monitor, height);
        appbar_message(bar, ABM_QUERYPOS, &bar->rect); // Moves it beside other bars
        bar->rect = with_height(bar, bar->rect, height);
        appbar_message(bar, ABM_SETPOS, &bar->rect);
    } else {
        MONITORINFO info = { .cbSize = sizeof(info) };
        bool        ok   = GetMonitorInfoW(MonitorFromRect(&bar->monitor, MONITOR_DEFAULTTONEAREST), &info);
        bar->rect        = with_height(bar, ok ? info.rcWork : bar->monitor, height); // Does not cover the taskbar
    }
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
    LONG height = bar->rect.bottom - bar->rect.top;
    surface_slide(bar->surface, !out ? 0 : (float)(bar->bottom ? height : -height),
                  motion_enabled() ? SLIDE_SECONDS : 0);
}

void bar_reveal(Bar *bar) {
    bar->away = 0;
    if (bar->state != BAR_SHOWN) {
        bar->state = BAR_SHOWN;
        move_window(bar);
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
    bar->away = busy || (GetCursorPos(&at) && PtInRect(&bar->rect, at)) ? 0 : bar->away + 1;
    if (bar->away > STEPS_AWAY) {
        bar->state = BAR_HIDING;
        slide(bar, true);
    }
    return true;
}
