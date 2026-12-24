#include "app/app.h"
#include "client/client.h"

#include <windows.h>

#include <shellapi.h>
#include <stdio.h>
#include <wchar.h>

static const char USAGE[] = "brim " BRIM_VERSION ": a status bar for Windows\n"
                            "\n"
                            "  brim                     Show the bar\n"
                            "  brim --config <path>     Use this file instead of %APPDATA%\\brim\\brim.lua\n"
                            "  brim msg <command>       Send a command to the running bar: stats, reload, quit,\n"
                            "                           set <name> <text>, subscribe, panel <name>,\n"
                            "                           startup [on|off], focus, theme [name], check, log\n"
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

int main(void) {
    int       argc = 0;
    wchar_t **argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    wchar_t   path[MAX_PATH];
    DWORD     len = ExpandEnvironmentStringsW(L"%APPDATA%\\brim\\brim.lua", path, MAX_PATH);
    if (argv == nullptr || len == 0 || len > MAX_PATH) {
        return 1;
    }
    if (argc == 1) {
        return app_run(path, true);
    }
    if (argc == 3 && wcscmp(argv[1], L"--config") == 0) {
        return app_run(argv[2], false);
    }
    attach_output();
    if (argc >= 3 && wcscmp(argv[1], L"msg") == 0) {
        return client_send(argc - 2, argv + 2);
    }
    if (argc == 2 && wcscmp(argv[1], L"--version") == 0) {
        puts("brim " BRIM_VERSION);
        return 0;
    }
    bool help = argc == 2 && wcscmp(argv[1], L"--help") == 0;
    fputs(USAGE, help ? stdout : stderr);
    return help ? 0 : 2;
}
