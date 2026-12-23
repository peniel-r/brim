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
};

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
    return true;
}

static void WINAPI changed(void *context, MIB_IPINTERFACE_ROW *, MIB_NOTIFICATION_TYPE) {
    const NetworkWatch *watch = context;
    PostMessageW(watch->window, watch->message, watch->wparam, 0);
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
    return watch;
}

void network_unwatch(NetworkWatch *watch) {
    if (watch != nullptr) {
        CancelMibChangeNotify2(watch->handle); // Waits for a running call
        free(watch);
    }
}
