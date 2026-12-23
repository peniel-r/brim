#include "platform/feed.h"
#include "platform/pipe.h"
#include "test.h"

#include <stdio.h>
#include <string.h>

static wchar_t g_name[64];
static HANDLE  g_posted; // Set when the server has got the text sent with pipe_post

static DWORD WINAPI echo_server(void *param) {
    Pipe *server = param;
    char  buffer[32];
    while (pipe_accept(server)) {
        String line = {};
        if (pipe_read_line(server, &(LineBuffer){ .data = buffer, .cap = sizeof(buffer) }, 200, &line)) {
            CHECK(line.data >= buffer && line.data + line.length < buffer + sizeof(buffer)); // A view
            buffer[line.data - buffer + line.length] = '\n';
            bool posted                              = StrEq(line, S("posted"));
            pipe_write(server, str_view(line.data, line.length + 1), 200);
            if (posted) {
                SetEvent(g_posted);
            }
        }
        pipe_disconnect(server);
    }
    return 0;
}

static bool ask(String first, String second, String expected) {
    Pipe   client;
    char   buffer[32];
    String reply = {};
    CHECK(pipe_connect(&client, g_name, nullptr, 3000));
    bool ok = pipe_write(&client, first, 200);
    if (second.length > 0) {
        Sleep(20);
        ok = ok && pipe_write(&client, second, 200);
    }
    ok = ok && pipe_read_line(&client, &(LineBuffer){ .data = buffer, .cap = sizeof(buffer) }, 1000, &reply) &&
         StrEq(reply, expected);
    pipe_close(&client);
    return ok;
}

static bool feed_shows(Feed *feed, String expected) {
    for (int i = 0; i < 500; i++) {
        bool equal = StrEq(feed_lock(feed), expected);
        feed_unlock(feed);
        if (equal) {
            return true;
        }
        Sleep(10);
    }
    return false;
}

static void test_feed(void) {
    Pipe   server;
    char   buffer[32];
    String line = {};
    CHECK(pipe_listen(&server, g_name, nullptr));
    HWND  window = CreateWindowExW(0, L"STATIC", nullptr, 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, nullptr, nullptr);
    Feed *feed   = feed_open(&(FeedOptions){ g_name, S("go\n"), window, WM_APP, 7 });
    CHECK(window != nullptr && feed != nullptr && feed_shows(feed, S("")));
    for (int round = 0; round < 2; round++) { // The second time, it has to connect again
        CHECK(pipe_accept(&server));
        CHECK(pipe_read_line(&server, &(LineBuffer){ .data = buffer, .cap = sizeof(buffer) }, 1000, &line));
        CHECK(StrEq(line, S("go")));
        CHECK(pipe_write(&server, S("one\ntwo\nthr"), 1000) && feed_shows(feed, S("two"))); // Several at once
        CHECK(pipe_write(&server, S("ee\n"), 1000) && feed_shows(feed, S("three")));
        DisconnectNamedPipe(server.handle);
        CHECK(feed_shows(feed, S("")));
    }
    MSG message;
    CHECK(PeekMessageW(&message, window, WM_APP, WM_APP, PM_REMOVE) && message.wParam == 7);
    CHECK(pipe_accept(&server)); // Closing works while connected and waiting
    feed_close(feed);
    feed_close(nullptr);
    pipe_close(&server);
    DestroyWindow(window);
}

void test_pipe(void) {
    swprintf(g_name, 64, L"\\\\.\\pipe\\brim-test-%lu", GetCurrentProcessId());
    Pipe   server, other;
    HANDLE stop = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    CHECK(!pipe_connect(&other, g_name, nullptr, 0));
    CHECK(pipe_listen(&server, g_name, stop));
    CHECK(!pipe_listen(&other, g_name, stop)); // One server per name

    HANDLE thread = CreateThread(nullptr, 0, echo_server, &server, 0, nullptr);
    CHECK(ask(S("hello\r\n"), S(""), S("hello")));
    CHECK(ask(S("in two "), S("parts\n"), S("in two parts")));
    CHECK(!ask(S("no line break"), S(""), S("")));                          // Times out
    CHECK(!ask(S("longer than the buffer of the server\n"), S(""), S(""))); // Refused
    CHECK(ask(S("still fine\n"), S(""), S("still fine")));

    g_posted = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    pipe_post(g_name, S("posted\n"));
    CHECK(WaitForSingleObject(g_posted, 5000) == WAIT_OBJECT_0);

    SetEvent(stop); // Ends a wait for a client
    CHECK(WaitForSingleObject(thread, 3000) == WAIT_OBJECT_0);
    CloseHandle(thread);
    CloseHandle(g_posted);
    CloseHandle(stop);
    pipe_close(&server);
    test_feed();
}
