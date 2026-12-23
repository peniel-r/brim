#include "app/ipc.h"

#include "platform/pipe.h"

#include <stdio.h>

constexpr DWORD READ_TIMEOUT_MS  = 2000;
constexpr DWORD WRITE_TIMEOUT_MS = 500;
constexpr DWORD REPLY_TIMEOUT_MS = 5000;

static struct {
    HWND   window;
    HANDLE thread;
    HANDLE stop;
    Pipe   pipe;
} g_server;

static void pipe_name(wchar_t *out, size_t cap) {
    DWORD session = 0;
    ProcessIdToSessionId(GetCurrentProcessId(), &session);
    swprintf(out, cap, L"\\\\.\\pipe\\brim-%lu", session);
}

static DWORD WINAPI serve(void *) {
    static char line[IPC_LINE_MAX], reply[IPC_REPLY_MAX];
    while (pipe_accept(&g_server.pipe)) {
        IpcRequest request = { .reply = reply, .cap = sizeof(reply) };
        if (pipe_read_line(&g_server.pipe, line, sizeof(line), READ_TIMEOUT_MS, &request.command)) {
            // Returns early if the window is destroyed meanwhile
            SendMessageW(g_server.window, WM_BRIM_IPC, 0, (LPARAM)&request);
            pipe_write(&g_server.pipe, str_view(reply, request.length), WRITE_TIMEOUT_MS);
        }
        pipe_disconnect(&g_server.pipe);
    }
    return 0;
}

bool ipc_start(HWND window) {
    wchar_t name[64];
    pipe_name(name, 64);
    g_server.window = window;
    g_server.stop   = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (g_server.stop != nullptr && pipe_listen(&g_server.pipe, name, g_server.stop)) {
        g_server.thread = CreateThread(nullptr, 64 * 1024, serve, nullptr, STACK_SIZE_PARAM_IS_A_RESERVATION, nullptr);
    }
    if (g_server.thread == nullptr) {
        ipc_stop();
        return false;
    }
    return true;
}

void ipc_stop(void) {
    if (g_server.thread != nullptr) {
        SetEvent(g_server.stop);
        WaitForSingleObject(g_server.thread, INFINITE); // Every wait in serve() is bounded
        CloseHandle(g_server.thread);
        g_server.thread = nullptr;
    }
    pipe_close(&g_server.pipe);
    if (g_server.stop != nullptr) {
        CloseHandle(g_server.stop);
        g_server.stop = nullptr;
    }
}

int ipc_send(String command) {
    wchar_t name[64];
    char    line[IPC_LINE_MAX], buffer[IPC_REPLY_MAX];
    Pipe    pipe;
    String  reply = {};
    pipe_name(name, 64);
    int n = snprintf(line, sizeof(line), STR_FMT "\n", STR_ARG(command));
    if (n < 0 || (size_t)n >= sizeof(line)) {
        fprintf(stderr, "brim: the command is too long\n");
        return 2;
    }
    if (!pipe_connect(&pipe, name, nullptr, REPLY_TIMEOUT_MS)) {
        fprintf(stderr, "brim is not running\n");
        return 1;
    }
    bool ok = pipe_write(&pipe, str_view(line, (size_t)n), WRITE_TIMEOUT_MS) &&
              pipe_read_line(&pipe, buffer, sizeof(buffer), REPLY_TIMEOUT_MS, &reply);
    pipe_close(&pipe);
    if (!ok) {
        fprintf(stderr, "brim did not answer\n");
        return 1;
    }
    printf(STR_FMT "\n", STR_ARG(reply));
    String success = S("{\"ok\":true");
    return reply.length >= success.length && StrEq(str_view(reply.data, success.length), success) ? 0 : 1;
}
