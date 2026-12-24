// brimc: the same as `brim msg`, as a console program, so that shells wait for it
#include "client/client.h"

#include <windows.h>

#include <shellapi.h>
#include <stdio.h>

int main(void) {
    int       argc = 0;
    wchar_t **argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (argv == nullptr || argc < 2 || argv[1][0] == L'-') {
        fputs("brimc <command>: send a command to the running Brim: stats, reload, quit,\n"
              "                 set <name> <text>, subscribe, panel <name>, startup [on|off], focus,\n"
              "                 theme [name], check, log\n",
              stderr);
        return 2;
    }
    return client_send(argc - 1, argv + 1);
}
