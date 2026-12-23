#include "platform/pipe.h"
#include "test.h"

#include <stdio.h>
#include <string.h>

static wchar_t g_name[64];

static DWORD WINAPI echo_server(void *param) {
    Pipe *server = param;
    char  buffer[32];
    while (pipe_accept(server)) {
        String line = {};
        if (pipe_read_line(server, buffer, sizeof(buffer), 200, &line)) {
            CHECK(line.data >= buffer && line.data + line.length < buffer + sizeof(buffer)); // A view
            buffer[line.data - buffer + line.length] = '\n';
            pipe_write(server, str_view(line.data, line.length + 1), 200);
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
    ok = ok && pipe_read_line(&client, buffer, sizeof(buffer), 1000, &reply) && StrEq(reply, expected);
    pipe_close(&client);
    return ok;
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

    SetEvent(stop); // Ends a wait for a client
    CHECK(WaitForSingleObject(thread, 3000) == WAIT_OBJECT_0);
    CloseHandle(thread);
    CloseHandle(stop);
    pipe_close(&server);
}
