#include "ipc/ipc.h"

#include "platform/pipe.h"

#include <stdlib.h>
#include <string.h>

constexpr DWORD  READ_TIMEOUT_MS  = 2000;
constexpr DWORD  WRITE_TIMEOUT_MS = 500;
constexpr DWORD  STACK_SIZE       = 64 * 1024;
constexpr size_t MAX_SUBSCRIBERS  = 8;
constexpr size_t QUEUE_CAP        = 16 * 1024;

struct Subscriber {
    Pipe          pipe;
    HANDLE        thread; // nullptr until the connection is handed over
    HANDLE        queued;
    volatile LONG ended; // Set last by the thread, or if it could not start
    SRWLOCK       lock;  // Guards the next three
    bool          overflow;
    size_t        length;
    char          queue[QUEUE_CAP];
    char          sending[QUEUE_CAP]; // Used by the thread only
};

static struct {
    HWND        window;
    HANDLE      thread;
    HANDLE      stop;
    Pipe        pipe;
    wchar_t     name[64];
    Subscriber *subscribers[MAX_SUBSCRIBERS]; // Used by the window's thread only
} g_server;

static bool send_queue(Subscriber *subscriber) {
    AcquireSRWLockExclusive(&subscriber->lock);
    size_t length   = subscriber->length;
    bool   overflow = subscriber->overflow;
    memcpy(subscriber->sending, subscriber->queue, length);
    subscriber->length = 0;
    ReleaseSRWLockExclusive(&subscriber->lock);
    return !overflow &&
           (length == 0 || pipe_write(&subscriber->pipe, str_view(subscriber->sending, length), WRITE_TIMEOUT_MS));
}

static DWORD WINAPI feed_subscriber(void *param) {
    Subscriber *subscriber = param;
    PipeWatch   watch;
    if (pipe_watch(&subscriber->pipe, &watch)) {
        HANDLE handles[] = { g_server.stop, watch.ov.hEvent, subscriber->queued };
        while (WaitForMultipleObjects(3, handles, FALSE, INFINITE) == WAIT_OBJECT_0 + 2 && send_queue(subscriber)) {}
        pipe_unwatch(&subscriber->pipe, &watch);
    }
    pipe_close(&subscriber->pipe);
    InterlockedExchange(&subscriber->ended, 1);
    return 0;
}

// Gives the current connection to the subscriber and waits for others on a new one
static bool hand_over(Subscriber *subscriber) {
    subscriber->pipe   = g_server.pipe;
    g_server.pipe      = (Pipe){};
    subscriber->thread = CreateThread(nullptr, STACK_SIZE, feed_subscriber, subscriber,
                                      STACK_SIZE_PARAM_IS_A_RESERVATION | CREATE_SUSPENDED, nullptr);
    if (subscriber->thread != nullptr) {
        ResumeThread(subscriber->thread); // Only now, so `thread` is known before `ended` can be set
    } else {
        pipe_close(&subscriber->pipe);
        InterlockedExchange(&subscriber->ended, 1);
    }
    return pipe_listen_again(&g_server.pipe, g_server.name, g_server.stop);
}

static DWORD WINAPI serve(void *) {
    static char line[IPC_LINE_MAX], reply[IPC_REPLY_MAX];
    while (pipe_accept(&g_server.pipe)) {
        IpcRequest request = { .reply = reply, .cap = sizeof(reply) };
        LineBuffer input   = { .data = line, .cap = sizeof(line) };
        if (pipe_read_line(&g_server.pipe, &input, READ_TIMEOUT_MS, &request.command)) {
            // Returns early if the window is destroyed meanwhile
            SendMessageW(g_server.window, WM_BRIM_IPC, 0, (LPARAM)&request);
            if (request.subscriber != nullptr) {
                if (!hand_over(request.subscriber)) {
                    break;
                }
                continue;
            }
            pipe_write(&g_server.pipe, str_view(reply, request.length), WRITE_TIMEOUT_MS);
        }
        pipe_disconnect(&g_server.pipe);
    }
    return 0;
}

bool ipc_start(HWND window, const wchar_t *program) {
    pipe_session_name(program, g_server.name, sizeof(g_server.name) / sizeof(wchar_t));
    g_server.window = window;
    g_server.stop   = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (g_server.stop != nullptr && pipe_listen(&g_server.pipe, g_server.name, g_server.stop)) {
        g_server.thread = CreateThread(nullptr, STACK_SIZE, serve, nullptr, STACK_SIZE_PARAM_IS_A_RESERVATION, nullptr);
    }
    if (g_server.thread == nullptr) {
        ipc_stop();
        return false;
    }
    return true;
}

static void free_subscriber(Subscriber **subscriber) {
    if ((*subscriber)->thread != nullptr) {
        WaitForSingleObject((*subscriber)->thread, INFINITE); // Has ended, or is about to
        CloseHandle((*subscriber)->thread);
    }
    CloseHandle((*subscriber)->queued);
    free(*subscriber);
    *subscriber = nullptr;
}

static void free_ended(void) {
    for (size_t i = 0; i < MAX_SUBSCRIBERS; i++) {
        Subscriber **subscriber = &g_server.subscribers[i];
        if (*subscriber != nullptr && InterlockedOr(&(*subscriber)->ended, 0) != 0) {
            free_subscriber(subscriber);
        }
    }
}

void ipc_stop(void) {
    if (g_server.thread != nullptr) {
        SetEvent(g_server.stop);
        WaitForSingleObject(g_server.thread, INFINITE); // Every wait in serve() is bounded
        CloseHandle(g_server.thread);
        g_server.thread = nullptr;
    }
    for (size_t i = 0; i < MAX_SUBSCRIBERS; i++) {
        if (g_server.subscribers[i] != nullptr) {
            free_subscriber(&g_server.subscribers[i]);
        }
    }
    pipe_close(&g_server.pipe);
    if (g_server.stop != nullptr) {
        CloseHandle(g_server.stop);
        g_server.stop = nullptr;
    }
}

Subscriber *ipc_subscribe(IpcRequest *request) {
    free_ended();
    for (size_t i = 0; i < MAX_SUBSCRIBERS; i++) {
        if (g_server.subscribers[i] == nullptr) {
            Subscriber *subscriber = calloc(1, sizeof(Subscriber));
            if (subscriber == nullptr) {
                return nullptr;
            }
            subscriber->queued = CreateEventW(nullptr, FALSE, FALSE, nullptr);
            if (subscriber->queued == nullptr) {
                free(subscriber);
                return nullptr;
            }
            g_server.subscribers[i] = subscriber;
            request->subscriber     = subscriber;
            return subscriber;
        }
    }
    return nullptr;
}

bool ipc_has_subscribers(void) {
    free_ended();
    for (size_t i = 0; i < MAX_SUBSCRIBERS; i++) {
        if (g_server.subscribers[i] != nullptr) {
            return true;
        }
    }
    return false;
}

void ipc_publish(Subscriber *only, String lines) {
    for (size_t i = 0; i < MAX_SUBSCRIBERS; i++) {
        Subscriber *subscriber = g_server.subscribers[i];
        if (subscriber == nullptr || (only != nullptr && only != subscriber)) {
            continue;
        }
        AcquireSRWLockExclusive(&subscriber->lock);
        if (lines.length <= QUEUE_CAP - subscriber->length) {
            memcpy(subscriber->queue + subscriber->length, lines.data, lines.length);
            subscriber->length += lines.length;
        } else {
            subscriber->overflow = true;
        }
        ReleaseSRWLockExclusive(&subscriber->lock);
        SetEvent(subscriber->queued);
    }
}
