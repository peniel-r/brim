#include "app/app.h"
#include "app/ipc.h"

#include <shellapi.h>
#include <stdio.h>
#include <wchar.h>

static const char USAGE[] = "brim " BRIM_VERSION ": a status bar for Windows\n"
                            "\n"
                            "  brim                     Show the bar\n"
                            "  brim --config <path>     Use this file instead of %APPDATA%\\brim\\brim.lua\n"
                            "  brim msg <command>       Send a command to the running bar: stats, reload, quit\n"
                            "  brim --version, --help\n";

// A program without a console window has to borrow the one it was started from.
// Output that already goes to a file or a pipe must stay there.
static void attach_output(void) {
    DWORD type = GetFileType(GetStdHandle(STD_OUTPUT_HANDLE));
    if (type != FILE_TYPE_DISK && type != FILE_TYPE_PIPE && AttachConsole(ATTACH_PARENT_PROCESS)) {
        FILE *ignored = nullptr;
        freopen_s(&ignored, "CONOUT$", "w", stdout);
        freopen_s(&ignored, "CONOUT$", "w", stderr);
    }
}

static int send_command(int count, wchar_t **words) {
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
    return ipc_send(s(command));
}

int main(void) {
    int       argc = 0;
    wchar_t **argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    wchar_t   path[MAX_PATH];
    DWORD     len = ExpandEnvironmentStringsW(L"%APPDATA%\\brim\\brim.lua", path, MAX_PATH);
    if (argv == nullptr || len == 0 || len > MAX_PATH) {
        return 1;
    }
    if (argc == 1) {
        return app_run(path);
    }
    if (argc == 3 && wcscmp(argv[1], L"--config") == 0) {
        return app_run(argv[2]);
    }
    attach_output();
    if (argc >= 3 && wcscmp(argv[1], L"msg") == 0) {
        return send_command(argc - 2, argv + 2);
    }
    if (argc == 2 && wcscmp(argv[1], L"--version") == 0) {
        puts("brim " BRIM_VERSION);
        return 0;
    }
    bool help = argc == 2 && wcscmp(argv[1], L"--help") == 0;
    fputs(USAGE, help ? stdout : stderr);
    return help ? 0 : 2;
}
