#include <winsock2.h> // Has to come before windows.h

#include <ws2ipdef.h>

#include <iphlpapi.h>
#include <netioapi.h>

#include "platform/network.h"

#include <stdlib.h>

struct NetworkWatch {
    HWND   window;
    UINT   message;
    WPARAM wparam;
    HANDLE handle;
    HANDLE reach; // nullptr before Windows 10 2004
};

// From nldef.h, which the toolchains do not have in full. The functions are looked up, because linking
// to them would keep Brim from starting on older versions of Windows.
typedef struct {
    int     level; // One of the next constants, or something else
    int     cost;
    BOOLEAN near_limit, over_limit, roaming;
} ConnectivityHint;
constexpr int LEVEL_LOCAL       = 2;
constexpr int LEVEL_CONSTRAINED = 4; // Such as a hotel's sign-in page

typedef DWORD(WINAPI *GetHint)(ConnectivityHint *hint);
typedef void(WINAPI *HintChanged)(void *context, ConnectivityHint hint);
typedef DWORD(WINAPI *NotifyHint)(HintChanged callback, void *context, BOOLEAN initial, HANDLE *handle);

static void *find_function(const char *name) {
    HMODULE module = GetModuleHandleW(L"iphlpapi.dll");
    return module != nullptr ? (void *)GetProcAddress(module, name) : nullptr;
}

static bool is_limited(void) {
    GetHint          get  = (GetHint)find_function("GetNetworkConnectivityHint");
    ConnectivityHint hint = {};
    return get != nullptr && get(&hint) == NO_ERROR && (hint.level == LEVEL_LOCAL || hint.level == LEVEL_CONSTRAINED);
}

static bool best_interface(DWORD *index) {
    // Any public address will do: this only looks at the routing table
    SOCKADDR_IN  v4         = { .sin_family = AF_INET };
    SOCKADDR_IN6 v6         = { .sin6_family = AF_INET6 };
    v4.sin_addr.S_un.S_addr = 0x08080808;
    v6.sin6_addr.u.Byte[0]  = 0x20;
    v6.sin6_addr.u.Byte[1]  = 0x01;
    v6.sin6_addr.u.Byte[2]  = 0x48;
    v6.sin6_addr.u.Byte[3]  = 0x60;
    return GetBestInterfaceEx((SOCKADDR *)&v4, index) == NO_ERROR ||
           GetBestInterfaceEx((SOCKADDR *)&v6, index) == NO_ERROR;
}

bool network_get(NetworkState *state) {
    *state            = (NetworkState){};
    DWORD       index = 0;
    MIB_IF_ROW2 row   = {};
    if (!best_interface(&index)) {
        return false;
    }
    row.InterfaceIndex = index;
    if (GetIfEntry2(&row) != NO_ERROR || row.OperStatus != IfOperStatusUp || row.Type == IF_TYPE_SOFTWARE_LOOPBACK) {
        return false;
    }
    WideCharToMultiByte(CP_UTF8, 0, row.Alias, -1, state->name, sizeof(state->name), nullptr, nullptr);
    state->name[sizeof(state->name) - 1] = '\0';
    state->index                         = index;
    state->received                      = row.InOctets;
    state->sent                          = row.OutOctets;
    state->limited                       = is_limited();
    state->kind                          = row.Type == IF_TYPE_IEEE80211         ? NETWORK_WIFI
                                           : row.Type == IF_TYPE_ETHERNET_CSMACD ? NETWORK_ETHERNET
                                                                                 : NETWORK_OTHER;
    return true;
}

static void tell(const NetworkWatch *watch) {
    PostMessageW(watch->window, watch->message, watch->wparam, 0);
}

static void WINAPI changed(void *context, MIB_IPINTERFACE_ROW *, MIB_NOTIFICATION_TYPE) {
    tell(context);
}

static void WINAPI reach_changed(void *context, ConnectivityHint) {
    tell(context);
}

NetworkWatch *network_watch(HWND window, UINT message, WPARAM wparam) {
    NetworkWatch *watch = calloc(1, sizeof(NetworkWatch));
    if (watch == nullptr) {
        return nullptr;
    }
    *watch = (NetworkWatch){ .window = window, .message = message, .wparam = wparam };
    if (NotifyIpInterfaceChange(AF_UNSPEC, changed, watch, FALSE, &watch->handle) != NO_ERROR) {
        free(watch);
        return nullptr;
    }
    NotifyHint notify = (NotifyHint)find_function("NotifyNetworkConnectivityHintChange");
    if (notify != nullptr && notify(reach_changed, watch, FALSE, &watch->reach) != NO_ERROR) {
        watch->reach = nullptr;
    }
    return watch;
}

void network_unwatch(NetworkWatch *watch) {
    if (watch != nullptr) {
        CancelMibChangeNotify2(watch->handle); // Waits for a running call
        if (watch->reach != nullptr) {
            CancelMibChangeNotify2(watch->reach);
        }
        free(watch);
    }
}
