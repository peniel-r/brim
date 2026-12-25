#include "platform/foreground.h"

#include "base/text.h"

#include <stdlib.h>
#include <wchar.h>

struct ForegroundWatch {
    ForegroundWatch *next;
    HWND             window;
    UINT             message;
    WPARAM           wparam;
};

// Windows passes no pointer to the callbacks, so all watches share one pair of hooks
static ForegroundWatch *g_watches;
static HWINEVENTHOOK    g_window_hook;
static HWINEVENTHOOK    g_update_hook;
static bool             g_filled; // Whether the foreground window filled its monitor when it was last seen

HWND foreground_window(void) {
    static const wchar_t *const SHELL[] = { L"Progman",           L"WorkerW",
                                            L"Shell_TrayWnd",     L"Shell_SecondaryTrayWnd",
                                            L"ForegroundStaging", L"BrimBar",
                                            L"BrimPopup",         L"XamlExplorerHostIslandWindow" };
    wchar_t                     name[64];
    HWND                        window = GetForegroundWindow();
    if (window == nullptr || GetClassNameW(window, name, 64) == 0) {
        return nullptr;
    }
    for (size_t i = 0; i < sizeof(SHELL) / sizeof(SHELL[0]); i++) {
        if (wcscmp(name, SHELL[i]) == 0) {
            return nullptr;
        }
    }
    return window;
}

size_t foreground_title(HWND window, char *text, size_t cap) {
    wchar_t wide[256];
    // For a window of another program this reads a copy that Windows keeps, so it cannot hang
    int length = GetWindowTextW(window, wide, 256);
    return str_from_wide(wide, length > 0 ? (size_t)length : 0, text, cap).length;
}

size_t foreground_app(HWND window, char *text, size_t cap) {
    wchar_t path[1024];
    DWORD   id = 0, length = 1024;
    size_t  written = 0;
    GetWindowThreadProcessId(window, &id);
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, id);
    if (process == nullptr) {
        return 0;
    }
    if (QueryFullProcessImageNameW(process, 0, path, &length)) {
        DWORD start = length, end = length;
        while (start > 0 && path[start - 1] != L'\\') {
            start--;
            end = path[start] == L'.' && end == length ? start : end; // Without the extension
        }
        written = str_from_wide(path + start, end - start, text, cap).length;
    }
    CloseHandle(process);
    return written;
}

static bool fills(HWND window, const RECT *monitor) {
    RECT rect;
    // Ordinary windows keep their border, even where that lies outside the monitor
    return window != nullptr && (GetWindowLongPtrW(window, GWL_STYLE) & WS_THICKFRAME) == 0 &&
           IsWindowVisible(window) && !IsIconic(window) && GetWindowRect(window, &rect) && rect.left <= monitor->left &&
           rect.top <= monitor->top && rect.right >= monitor->right && rect.bottom >= monitor->bottom;
}

// The window, or the one that it is a dialog of, if that fills the monitor. Otherwise nullptr
static HWND filling(HWND window, const RECT *monitor) {
    while (window != nullptr && !fills(window, monitor)) {
        window = GetWindow(window, GW_OWNER);
    }
    return window;
}

static bool fills_its_monitor(HWND window) {
    MONITORINFO info = { .cbSize = sizeof(info) };
    return GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST), &info) &&
           filling(window, &info.rcMonitor) != nullptr;
}

HWND foreground_fullscreen(const RECT *monitor, HWND last) {
    HWND found = filling(foreground_window(), monitor);
    if (found != nullptr) {
        return found;
    }
    HWND front     = GetForegroundWindow(); // May be nullptr for a moment
    bool elsewhere = front == nullptr || MonitorFromWindow(front, MONITOR_DEFAULTTONEAREST) !=
                                             MonitorFromRect(monitor, MONITOR_DEFAULTTONEAREST);
    return elsewhere && fills(last, monitor) ? last : nullptr;
}
static void notify_all(void) {
    for (const ForegroundWatch *watch = g_watches; watch != nullptr; watch = watch->next) {
        PostMessageW(watch->window, watch->message, watch->wparam, 0);
    }
}

static void CALLBACK window_updated(HWINEVENTHOOK, DWORD event, HWND window, LONG object, LONG child, DWORD, DWORD) {
    if (object != OBJID_WINDOW || child != CHILDID_SELF || window != GetForegroundWindow()) {
        return;
    }
    bool filled = fills_its_monitor(window);
    if (event == EVENT_OBJECT_NAMECHANGE || filled != g_filled) { // Not for every step of a window that is dragged
        g_filled = filled;
        notify_all();
    }
}

static void unhook(HWINEVENTHOOK *hook) {
    if (*hook != nullptr) {
        UnhookWinEvent(*hook);
        *hook = nullptr;
    }
}

// Names and places change all the time somewhere, so this listens only to the thread of the foreground window
static void follow_window(void) {
    DWORD process = 0;
    DWORD thread  = GetWindowThreadProcessId(GetForegroundWindow(), &process);
    unhook(&g_update_hook);
    g_filled = fills_its_monitor(GetForegroundWindow());
    if (thread != 0) {
        static_assert(EVENT_OBJECT_LOCATIONCHANGE + 1 == EVENT_OBJECT_NAMECHANGE);
        g_update_hook = SetWinEventHook(EVENT_OBJECT_LOCATIONCHANGE, EVENT_OBJECT_NAMECHANGE, nullptr, window_updated,
                                        process, thread, WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
    }
}

static void CALLBACK window_changed(HWINEVENTHOOK, DWORD, HWND, LONG, LONG, DWORD, DWORD) {
    follow_window();
    notify_all();
}

ForegroundWatch *foreground_watch(HWND window, UINT message, WPARAM wparam) {
    ForegroundWatch *watch = calloc(1, sizeof(ForegroundWatch));
    if (watch == nullptr) {
        return nullptr;
    }
    if (g_window_hook == nullptr) {
        g_window_hook = SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND, nullptr, window_changed, 0, 0,
                                        WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
        if (g_window_hook == nullptr) {
            free(watch);
            return nullptr;
        }
        follow_window();
    }
    *watch    = (ForegroundWatch){ .next = g_watches, .window = window, .message = message, .wparam = wparam };
    g_watches = watch;
    return watch;
}

void foreground_unwatch(ForegroundWatch *watch) {
    for (ForegroundWatch **link = &g_watches; *link != nullptr; link = &(*link)->next) {
        if (*link == watch) {
            *link = watch->next;
            free(watch);
            break;
        }
    }
    if (g_watches == nullptr) {
        unhook(&g_window_hook);
        unhook(&g_update_hook);
    }
}
