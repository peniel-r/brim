#include "platform/service.h"

#include "platform/foreground.h"
#include "platform/media.h"
#include "platform/network.h"
#include "platform/notifications.h"
#include "platform/tray.h"

#include <stdlib.h>

constexpr UINT WM_NEWS = WM_APP; // wParam: the kind

struct Service {
    Service    *next;
    ServiceKind kind;
    HWND        window;
    UINT        message;
    WPARAM      wparam;
};

static Service *g_services;
static void    *g_sources[SERVICE_COUNT]; // nullptr while nobody uses it
static HWND     g_window;                 // Gets the messages of the sources, which know only one window

void service_notify(ServiceKind kind) {
    for (const Service *service = g_services; service != nullptr; service = service->next) {
        if (service->kind == kind && service->window != nullptr) {
            PostMessageW(service->window, service->message, service->wparam, 0);
        }
    }
}

static LRESULT CALLBACK proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    if (message == WM_NEWS && wparam < SERVICE_COUNT) {
        service_notify((ServiceKind)wparam);
        return 0;
    }
    return DefWindowProcW(window, message, wparam, lparam);
}

static bool create_window(void) {
    static const wchar_t NAME[]   = L"BrimServices";
    HINSTANCE            instance = GetModuleHandleW(nullptr);
    RegisterClassW(&(WNDCLASSW){ .lpfnWndProc = proc, .hInstance = instance, .lpszClassName = NAME });
    g_window = CreateWindowExW(0, NAME, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, instance, nullptr);
    return g_window != nullptr;
}

static void *open_source(ServiceKind kind) {
    switch (kind) {
        case SERVICE_AUDIO:
            return audio_open(g_window, WM_NEWS, kind);
        case SERVICE_MEDIA:
            return media_open(g_window, WM_NEWS, kind);
        case SERVICE_NETWORK:
            return network_watch(g_window, WM_NEWS, kind);
        case SERVICE_NOTIFICATIONS:
            return notifications_open(g_window, WM_NEWS, kind);
        case SERVICE_FOREGROUND:
            return foreground_watch(g_window, WM_NEWS, kind);
        case SERVICE_TRAY:
            return tray_open(g_window, WM_NEWS, kind);
        default:
            return &g_services; // Anything but nullptr
    }
}

static void close_source(ServiceKind kind) {
    void *source    = g_sources[kind];
    g_sources[kind] = nullptr;
    switch (kind) {
        case SERVICE_AUDIO:
            audio_close(source);
            break;
        case SERVICE_MEDIA:
            media_close(source);
            break;
        case SERVICE_NETWORK:
            network_unwatch(source);
            break;
        case SERVICE_NOTIFICATIONS:
            notifications_close(source);
            break;
        case SERVICE_FOREGROUND:
            foreground_unwatch(source);
            break;
        case SERVICE_TRAY:
            tray_close(source);
            break;
        default:
            break;
    }
}

Service *service_open(ServiceKind kind, HWND window, UINT message, WPARAM wparam) {
    if (g_window == nullptr && !create_window()) {
        return nullptr;
    }
    Service *service = calloc(1, sizeof(Service));
    if (service != nullptr && g_sources[kind] == nullptr) {
        g_sources[kind] = open_source(kind);
    }
    if (service == nullptr || g_sources[kind] == nullptr) {
        free(service);
        return nullptr;
    }
    *service   = (Service){ g_services, kind, window, message, wparam };
    g_services = service;
    return service;
}

void service_close(Service *service) {
    if (service == nullptr) {
        return;
    }
    ServiceKind kind   = service->kind;
    bool        in_use = false;
    for (Service **link = &g_services; *link != nullptr;) {
        if (*link == service) {
            *link = service->next;
            continue;
        }
        in_use = in_use || (*link)->kind == kind;
        link   = &(*link)->next;
    }
    free(service);
    if (!in_use) {
        close_source(kind);
    }
    if (g_services == nullptr) {
        DestroyWindow(g_window);
        g_window = nullptr;
    }
}

Audio *service_audio(void) {
    return g_sources[SERVICE_AUDIO];
}

unsigned service_notifications(void) {
    return g_sources[SERVICE_NOTIFICATIONS] != nullptr ? notifications_count(g_sources[SERVICE_NOTIFICATIONS]) : 0;
}
