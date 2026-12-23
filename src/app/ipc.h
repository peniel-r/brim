#ifndef BRIM_IPC_H
#define BRIM_IPC_H

#include "base/text.h"

#include <windows.h>

constexpr UINT   WM_BRIM_IPC   = WM_APP + 1; // lParam: IpcRequest *, answer before returning
constexpr size_t IPC_LINE_MAX  = 1024;
constexpr size_t IPC_REPLY_MAX = 4096;

// `command` is a view into the connection's buffer. The reply is written straight into the buffer
// that is sent, as one line of JSON.
typedef struct {
    String command;
    char  *reply;
    size_t cap;
    size_t length;
} IpcRequest;

// Listens for commands and sends them to `window` as WM_BRIM_IPC. Fails if brim already runs.
bool ipc_start(HWND window);
void ipc_stop(void); // Call after `window` is destroyed

// Sends a command to the running brim and prints the reply. Returns the exit code.
int ipc_send(String command);

#endif
