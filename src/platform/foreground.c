#include "platform/foreground.h"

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
static HWINEVENTHOOK    g_title_hook;

HWND foreground_window(void) {
    static const wchar_t *const SHELL[] = { L"Progman",
                                            L"WorkerW",
                                            L"Shell_TrayWnd",
                                            L"Shell_SecondaryTrayWnd",
                                            L"ForegroundStaging",
                                            L"BrimPopup",
                                            L"XamlExplorerHostIslandWindow" };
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

bool foreground_is_fullscreen(const RECT *monitor) {
    RECT rect;
    HWND window = foreground_window();
    // Ordinary windows keep their border, even where that lies outside the monitor
    return window != nullptr && (GetWindowLongPtrW(window, GWL_STYLE) & WS_THICKFRAME) == 0 &&
           GetWindowRect(window, &rect) && rect.left <= monitor->left && rect.top <= monitor->top &&
           rect.right >= monitor->right && rect.bottom >= monitor->bottom;
}

static void notify_all(void) {
    for (const ForegroundWatch *watch = g_watches; watch != nullptr; watch = watch->next) {
        PostMessageW(watch->window, watch->message, watch->wparam, 0);
    }
}

static void CALLBACK title_changed(HWINEVENTHOOK, DWORD, HWND window, LONG object, LONG child, DWORD, DWORD) {
    if (object == OBJID_WINDOW && child == CHILDID_SELF && window == GetForegroundWindow()) {
        notify_all();
    }
}

static void unhook(HWINEVENTHOOK *hook) {
    if (*hook != nullptr) {
        UnhookWinEvent(*hook);
        *hook = nullptr;
    }
}

// Names change all the time somewhere, so this listens only to the thread of the foreground window
static void follow_title(void) {
    DWORD process = 0;
    DWORD thread  = GetWindowThreadProcessId(GetForegroundWindow(), &process);
    unhook(&g_title_hook);
    if (thread != 0) {
        g_title_hook = SetWinEventHook(EVENT_OBJECT_NAMECHANGE, EVENT_OBJECT_NAMECHANGE, nullptr, title_changed,
                                       process, thread, WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
    }
}

static void CALLBACK window_changed(HWINEVENTHOOK, DWORD, HWND, LONG, LONG, DWORD, DWORD) {
    follow_title();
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
        follow_title();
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
        unhook(&g_title_hook);
    }
}
