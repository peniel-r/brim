#include "client/client.h"

#include "platform/pipe.h"

#include <stdio.h>

constexpr DWORD WRITE_TIMEOUT_MS = 500;
constexpr DWORD REPLY_TIMEOUT_MS = 5000;
static int      send_line(String command) {
    wchar_t name[64];
    char    line[IPC_LINE_MAX], buffer[IPC_REPLY_MAX];
    Pipe    pipe;
    String  reply = {};
    pipe_session_name(L"brim", name, 64);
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
              pipe_read_line(&pipe, &(LineBuffer){ .data = buffer, .cap = sizeof(buffer) }, REPLY_TIMEOUT_MS, &reply);
    pipe_close(&pipe);
    if (!ok) {
        fprintf(stderr, "brim did not answer\n");
        return 1;
    }
    printf(STR_FMT "\n", STR_ARG(reply));
    String success = S("{\"ok\":true");
    return reply.length >= success.length && StrEq(str_view(reply.data, success.length), success) ? 0 : 1;
}

int client_send(int count, wchar_t **words) {
    wchar_t wide[IPC_LINE_MAX / 4] = {};
    char    command[IPC_LINE_MAX]  = {};
    for (int i = 0; i < count; i++) {
        if (wcslen(wide) + wcslen(words[i]) + 2 > sizeof(wide) / sizeof(wide[0])) {
            fprintf(stderr, "brim: the command is too long\n");
            return 2;
        }
        wcscat(wide, i > 0 ? L" " : L"");
        wcscat(wide, words[i]);
    }
    WideCharToMultiByte(CP_UTF8, 0, wide, -1, command, sizeof(command), nullptr, nullptr);
    return send_line(s(command));
}
