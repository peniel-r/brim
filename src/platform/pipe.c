#include "platform/pipe.h"

#include <sddl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

constexpr DWORD PIPE_BUFFER = 4096;
constexpr DWORD LINGER_MS   = 500;
constexpr DWORD POST_MS     = 2000; // For each step of pipe_post

// Finishes an overlapped operation, or cancels it on timeout or stop. False if nothing completed.
static bool finish_io(Pipe *pipe, OVERLAPPED *ov, BOOL started, DWORD timeout_ms, DWORD *done) {
    if (!started && GetLastError() != ERROR_IO_PENDING) {
        return false;
    }
    HANDLE waits[2] = { pipe->io_event, pipe->stop };
    DWORD  count    = pipe->stop != nullptr ? 2 : 1;
    if (WaitForMultipleObjects(count, waits, FALSE, timeout_ms) != WAIT_OBJECT_0) {
        CancelIoEx(pipe->handle, ov);
    }
    // Waits for the cancellation too: `ov` and the buffer must not be in use when we return
    return GetOverlappedResult(pipe->handle, ov, done, TRUE);
}

static bool pipe_read(Pipe *pipe, char *buffer, DWORD cap, DWORD timeout_ms, DWORD *done) {
    OVERLAPPED ov = { .hEvent = pipe->io_event };
    *done         = 0;
    return finish_io(pipe, &ov, ReadFile(pipe->handle, buffer, cap, nullptr, &ov), timeout_ms, done) && *done > 0;
}

static PSECURITY_DESCRIPTOR current_user_only(void) {
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) {
        return nullptr;
    }
    alignas(TOKEN_USER) BYTE user[sizeof(TOKEN_USER) + SECURITY_MAX_SID_SIZE];
    DWORD                    size = 0;
    wchar_t                 *sid  = nullptr;
    PSECURITY_DESCRIPTOR     sd   = nullptr;
    if (GetTokenInformation(token, TokenUser, user, sizeof(user), &size) &&
        ConvertSidToStringSidW(((TOKEN_USER *)user)->User.Sid, &sid)) {
        wchar_t sddl[256];
        swprintf(sddl, 256, L"D:P(A;;GA;;;%ls)", sid);
        if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(sddl, SDDL_REVISION_1, &sd, nullptr)) {
            sd = nullptr;
        }
        LocalFree(sid);
    }
    CloseHandle(token);
    return sd;
}

static bool pipe_open(Pipe *pipe, HANDLE handle, HANDLE stop) {
    if (handle == INVALID_HANDLE_VALUE) {
        return false;
    }
    *pipe = (Pipe){ .handle = handle, .io_event = CreateEventW(nullptr, TRUE, FALSE, nullptr), .stop = stop };
    if (pipe->io_event == nullptr) {
        pipe_close(pipe);
        return false;
    }
    return true;
}

void pipe_session_name(const wchar_t *program, wchar_t *name, size_t cap) {
    DWORD session = 0;
    ProcessIdToSessionId(GetCurrentProcessId(), &session);
    swprintf(name, cap, L"\\\\.\\pipe\\%ls-%lu", program, session);
}

static bool create_instance(Pipe *pipe, const wchar_t *name, HANDLE stop, DWORD first) {
    *pipe                   = (Pipe){};
    PSECURITY_DESCRIPTOR sd = current_user_only();
    if (sd == nullptr) {
        return false;
    }
    SECURITY_ATTRIBUTES sa = { .nLength = sizeof(sa), .lpSecurityDescriptor = sd };
    HANDLE handle = CreateNamedPipeW(name, PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED | first,
                                     PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS,
                                     PIPE_UNLIMITED_INSTANCES, PIPE_BUFFER, PIPE_BUFFER, 0, &sa);
    LocalFree(sd);
    return pipe_open(pipe, handle, stop);
}

bool pipe_listen(Pipe *pipe, const wchar_t *name, HANDLE stop) {
    return create_instance(pipe, name, stop, FILE_FLAG_FIRST_PIPE_INSTANCE);
}

bool pipe_listen_again(Pipe *pipe, const wchar_t *name, HANDLE stop) {
    return create_instance(pipe, name, stop, 0);
}

bool pipe_watch(Pipe *pipe, PipeWatch *watch) {
    *watch           = (PipeWatch){};
    watch->ov.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (watch->ov.hEvent == nullptr) {
        return false;
    }
    if (!ReadFile(pipe->handle, &watch->byte, 1, nullptr, &watch->ov) && GetLastError() != ERROR_IO_PENDING) {
        SetEvent(watch->ov.hEvent); // Closed already
    }
    return true;
}

void pipe_unwatch(Pipe *pipe, PipeWatch *watch) {
    DWORD done = 0;
    if (CancelIoEx(pipe->handle, &watch->ov)) {
        GetOverlappedResult(pipe->handle, &watch->ov, &done, TRUE); // `watch` must not be in use afterwards
    }
    CloseHandle(watch->ov.hEvent);
}

bool pipe_accept(Pipe *pipe) {
    OVERLAPPED ov      = { .hEvent = pipe->io_event };
    DWORD      done    = 0;
    BOOL       started = ConnectNamedPipe(pipe->handle, &ov);
    if (!started && GetLastError() == ERROR_PIPE_CONNECTED) {
        return true;
    }
    return finish_io(pipe, &ov, started, INFINITE, &done);
}

void pipe_disconnect(Pipe *pipe) {
    // Disconnecting discards unread data, so first give the client time to close its end or
    // to read the reply. This ignores `stop`, or the reply to `quit` would be lost.
    Pipe  linger = { .handle = pipe->handle, .io_event = pipe->io_event };
    char  ignored[64];
    DWORD done = 0;
    pipe_read(&linger, ignored, sizeof(ignored), LINGER_MS, &done);
    DisconnectNamedPipe(pipe->handle);
}

bool pipe_connect(Pipe *pipe, const wchar_t *name, HANDLE stop, DWORD timeout_ms) {
    *pipe              = (Pipe){};
    ULONGLONG deadline = GetTickCount64() + timeout_ms;
    for (;;) {
        // The server may identify us but not act as us
        HANDLE handle = CreateFileW(name, GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING,
                                    FILE_FLAG_OVERLAPPED | SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION, nullptr);
        if (handle != INVALID_HANDLE_VALUE) {
            return pipe_open(pipe, handle, stop);
        }
        ULONGLONG now = GetTickCount64();
        if (GetLastError() != ERROR_PIPE_BUSY || now >= deadline) {
            return false;
        }
        WaitNamedPipeW(name, (DWORD)(deadline - now));
    }
}

void pipe_close(Pipe *pipe) {
    if (pipe->handle != nullptr) {
        CloseHandle(pipe->handle);
    }
    if (pipe->io_event != nullptr) {
        CloseHandle(pipe->io_event);
    }
    *pipe = (Pipe){};
}

bool pipe_read_line(Pipe *pipe, LineBuffer *buffer, DWORD timeout_ms, String *line) {
    ULONGLONG deadline = GetTickCount64() + timeout_ms;
    size_t    searched = 0;
    for (;;) {
        char       *start = buffer->data + buffer->start;
        size_t      count = buffer->end - buffer->start;
        const char *end   = count > searched ? memchr(start + searched, '\n', count - searched) : nullptr;
        if (end != nullptr) {
            *line = str_trim(str_view(start, (size_t)(end - start)));
            buffer->start += (size_t)(end - start) + 1;
            return true;
        }
        searched = count;
        if (buffer->start > 0) {
            memmove(buffer->data, start, count);
            buffer->start = 0;
            buffer->end   = count;
        }
        ULONGLONG now  = GetTickCount64();
        DWORD     wait = timeout_ms == INFINITE ? INFINITE : (DWORD)(deadline > now ? deadline - now : 0);
        DWORD     done = 0;
        if (count == buffer->cap || wait == 0 ||
            !pipe_read(pipe, buffer->data + count, (DWORD)(buffer->cap - count), wait, &done)) {
            return false;
        }
        buffer->end += done;
    }
}

bool pipe_write(Pipe *pipe, String text, DWORD timeout_ms) {
    OVERLAPPED ov   = { .hEvent = pipe->io_event };
    DWORD      done = 0;
    return finish_io(pipe, &ov, WriteFile(pipe->handle, text.data, (DWORD)text.length, nullptr, &ov), timeout_ms,
                     &done) &&
           done == text.length;
}

typedef struct {
    wchar_t name[128];
    size_t  length;
    char    request[256];
} Post;

static DWORD WINAPI deliver(void *param) {
    Post *post = param;
    Pipe  pipe;
    if (pipe_connect(&pipe, post->name, nullptr, POST_MS)) {
        ULONG  server = 0;
        char   reply[256];
        String line = {};
        if (GetNamedPipeServerProcessId(pipe.handle, &server)) {
            AllowSetForegroundWindow(server);
        }
        if (pipe_write(&pipe, str_view(post->request, post->length), POST_MS)) {
            pipe_read_line(&pipe, &(LineBuffer){ .data = reply, .cap = sizeof(reply) }, POST_MS, &line);
        }
        pipe_close(&pipe);
    }
    free(post);
    return 0;
}

void pipe_post(const wchar_t *name, String request) {
    Post *post = calloc(1, sizeof(Post));
    if (post == nullptr) {
        return;
    }
    HANDLE thread = nullptr;
    if (request.length <= sizeof(post->request) && wcslen(name) < sizeof(post->name) / sizeof(wchar_t)) {
        wcscpy(post->name, name);
        memcpy(post->request, request.data, request.length);
        post->length = request.length;
        thread       = CreateThread(nullptr, 64 * 1024, deliver, post, STACK_SIZE_PARAM_IS_A_RESERVATION, nullptr);
    }
    if (thread == nullptr) {
        free(post);
        return;
    }
    CloseHandle(thread);
}
