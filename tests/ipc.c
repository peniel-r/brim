#include "ipc/ipc.h"
#include "platform/pipe.h"
#include "test.h"

#include <stdio.h>
#include <string.h>

// The main thread plays the app: it owns the window and handles messages while it waits

static wchar_t g_program[32], g_pipe[64];
static size_t  g_refused;

static void reply(IpcRequest *request, String text) {
    CHECK(text.length <= request->cap);
    memcpy(request->reply, text.data, text.length);
    request->length = text.length;
}

static LRESULT CALLBACK handle(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    if (message != WM_BRIM_IPC) {
        return DefWindowProcW(window, message, wparam, lparam);
    }
    IpcRequest *request = (IpcRequest *)lparam;
    if (!StrEq(request->command, S("subscribe"))) {
        reply(request, S("pong\n"));
        return 0;
    }
    Subscriber *subscriber = ipc_subscribe(request);
    if (subscriber != nullptr) {
        ipc_publish(subscriber, S("welcome\n"));
    } else {
        g_refused++;
        reply(request, S("refused\n"));
    }
    return 0;
}

static void pump(void) {
    MSG message;
    MsgWaitForMultipleObjects(0, nullptr, FALSE, 5, QS_ALLINPUT);
    while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
        DispatchMessageW(&message);
    }
}

typedef struct {
    Pipe       pipe;
    LineBuffer input;
    char       buffer[256];
} Client;

static void send(Client *client, String command) {
    CHECK(pipe_connect(&client->pipe, g_pipe, nullptr, 3000));
    client->input = (LineBuffer){ .data = client->buffer, .cap = sizeof(client->buffer) };
    CHECK(pipe_write(&client->pipe, command, 1000));
}

static bool receives(Client *client, String expected) {
    String line = {};
    for (int i = 0; i < 400; i++) { // Short steps, because the answer needs this thread
        pump();
        if (pipe_read_line(&client->pipe, &client->input, 5, &line)) {
            return StrEq(line, expected);
        }
    }
    return false;
}

static bool subscribers_left(bool expected) {
    for (int i = 0; i < 400 && ipc_has_subscribers() != expected; i++) {
        pump();
    }
    return ipc_has_subscribers() == expected;
}

static void test_subscribers(void) {
    static Client first, second, other;
    send(&first, S("subscribe\n"));
    CHECK(receives(&first, S("welcome")) && ipc_has_subscribers());
    send(&second, S("subscribe\n"));
    CHECK(receives(&second, S("welcome")));

    send(&other, S("ping\n")); // Others are still served
    CHECK(receives(&other, S("pong")));
    pipe_close(&other.pipe);

    ipc_publish(nullptr, S("one\n"));
    ipc_publish(nullptr, S("two\nthree\n"));
    CHECK(receives(&first, S("one")) && receives(&first, S("two")) && receives(&first, S("three")));
    CHECK(receives(&second, S("one")) && receives(&second, S("two")) && receives(&second, S("three")));

    pipe_close(&first.pipe); // Noticed without sending anything
    Sleep(50);
    ipc_publish(nullptr, S("four\n"));
    CHECK(receives(&second, S("four")));
    CHECK(pipe_write(&second.pipe, S("a subscriber only listens\n"), 1000));
    CHECK(subscribers_left(false));
    pipe_close(&second.pipe);
}

static void test_slow_subscriber(void) {
    static Client slow, fast;
    static char   block[1000];
    memset(block, 'x', sizeof(block));
    block[sizeof(block) - 1] = '\n';
    send(&slow, S("subscribe\n"));
    CHECK(receives(&slow, S("welcome")));
    ULONGLONG start = GetTickCount64();
    for (int i = 0; i < 200; i++) {
        ipc_publish(nullptr, str_view(block, sizeof(block)));
    }
    CHECK(GetTickCount64() - start < 300); // Did not wait for it
    CHECK(subscribers_left(false));
    pipe_close(&slow.pipe);
    send(&fast, S("subscribe\n"));
    CHECK(receives(&fast, S("welcome")));
    pipe_close(&fast.pipe);
    CHECK(subscribers_left(false));
}

static void test_limit_and_stop(HWND window) {
    static Client clients[9];
    for (size_t i = 0; i < 9; i++) {
        send(&clients[i], S("subscribe\n"));
        CHECK(receives(&clients[i], i < 8 ? S("welcome") : S("refused")));
    }
    CHECK(g_refused == 1);
    ipc_publish(nullptr, S("last\n"));
    CHECK(receives(&clients[7], S("last")));
    DestroyWindow(window);
    ipc_stop(); // With all of them connected
    String line = {};
    CHECK(!pipe_read_line(&clients[7].pipe, &clients[7].input, 1000, &line));
    for (size_t i = 0; i < 9; i++) {
        pipe_close(&clients[i].pipe);
    }
}

void test_ipc(void) {
    WNDCLASSW class = { .lpfnWndProc   = handle,
                        .hInstance     = GetModuleHandleW(nullptr),
                        .lpszClassName = L"BrimTestIpc" };
    CHECK(RegisterClassW(&class));
    HWND window = CreateWindowExW(0, class.lpszClassName, nullptr, 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr,
                                  class.hInstance, nullptr);
    swprintf(g_program, 32, L"brim-ipc-test-%lu", GetCurrentProcessId());
    pipe_session_name(g_program, g_pipe, 64);
    CHECK(window != nullptr && ipc_start(window, g_program));
    Pipe second;
    CHECK(!pipe_listen(&second, g_pipe, nullptr)); // Still only one program per name
    CHECK(!ipc_has_subscribers());
    ipc_publish(nullptr, S("nobody listens\n"));
    test_subscribers();
    CHECK(!pipe_listen(&second, g_pipe, nullptr)); // Also after handing a connection over
    test_slow_subscriber();
    test_limit_and_stop(window);
}
