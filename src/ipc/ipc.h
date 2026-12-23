#ifndef BRIM_IPC_H
#define BRIM_IPC_H

#include "base/text.h"
#include "client/client.h"

#include <windows.h>

constexpr UINT WM_BRIM_IPC = WM_APP + 1; // lParam: IpcRequest *, answer before returning

// A connection that stays open and gets lines without asking
typedef struct Subscriber Subscriber;

// `command` is a view into the connection's buffer. The reply is written straight into the buffer
// that is sent, as one line of JSON.
typedef struct {
    String      command;
    char       *reply;
    size_t      cap;
    size_t      length;
    Subscriber *subscriber; // Set by ipc_subscribe; the reply is not used then
} IpcRequest;

// Listens for commands and sends them to `window` as WM_BRIM_IPC. Fails if `program` already runs.
bool ipc_start(HWND window, const wchar_t *program);
void ipc_stop(void); // Call after `window` is destroyed

// The rest is for the thread of `window`.

// Keeps the connection of a request open. nullptr if there are too many.
Subscriber *ipc_subscribe(IpcRequest *request);
bool        ipc_has_subscribers(void);

// Sends lines, including their line breaks, to one subscriber, or to all if it is nullptr. Never waits:
// a subscriber that does not keep up is disconnected.
void ipc_publish(Subscriber *subscriber, String lines);

#endif
