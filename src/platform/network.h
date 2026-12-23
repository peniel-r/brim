#ifndef BRIM_NETWORK_H
#define BRIM_NETWORK_H

#include <stdint.h>
#include <windows.h>

// The connection that leads to the internet. Nothing is sent to find it.
typedef struct {
    char     name[256]; // UTF-8, as in Windows' network settings, such as "Wi-Fi"
    uint32_t index;     // Another one after switching connections
    uint64_t received;  // Bytes so far
    uint64_t sent;
} NetworkState;

bool network_get(NetworkState *state); // False when offline

// Sends `message` with `wparam` to `window` when a connection changes. nullptr on failure.
typedef struct NetworkWatch NetworkWatch;
NetworkWatch               *network_watch(HWND window, UINT message, WPARAM wparam);
void                        network_unwatch(NetworkWatch *watch); // Accepts nullptr. No message is sent afterwards

#endif
