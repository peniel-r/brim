#include "client/client.h"

#include "platform/pipe.h"

#include <stdio.h>

constexpr DWORD WRITE_TIMEOUT_MS = 500;
constexpr DWORD REPLY_TIMEOUT_MS = 5000;

static int send_line(String command) {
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
    AllowSetForegroundWindow(ASFW_ANY); // `panel` needs the keyboard, which we may have and the bar does not
    LineBuffer input = { .data = buffer, .cap = sizeof(buffer) };
    if (!pipe_write(&pipe, str_view(line, (size_t)n), WRITE_TIMEOUT_MS) ||
        !pipe_read_line(&pipe, &input, REPLY_TIMEOUT_MS, &reply)) {
        pipe_close(&pipe);
        fprintf(stderr, "brim did not answer\n");
        return 1;
    }
    String success = S("{\"ok\":true");
    bool   ok      = reply.length >= success.length && StrEq(str_view(reply.data, success.length), success);
    do {
        printf(STR_FMT "\n", STR_ARG(reply));
        fflush(stdout); // At once, also into a pipe
    } while (ok && StrEq(command, S("subscribe")) && pipe_read_line(&pipe, &input, INFINITE, &reply));
    pipe_close(&pipe);
    return ok ? 0 : 1;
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
