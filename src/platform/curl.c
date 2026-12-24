#include "platform/curl.h"

#include <windows.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

constexpr DWORD  END_MS      = 5000; // For curl to end after it closed its output
constexpr size_t COMMAND_CAP = 2048;

// Only `output` is inherited, so that the program cannot hold on to anything else of ours
static bool start(const wchar_t *program, wchar_t *command, HANDLE output, PROCESS_INFORMATION *process) {
    SIZE_T size = 0;
    InitializeProcThreadAttributeList(nullptr, 1, 0, &size);
    LPPROC_THREAD_ATTRIBUTE_LIST list = malloc(size);
    if (list == nullptr) {
        return false;
    }
    bool started = false;
    if (InitializeProcThreadAttributeList(list, 1, 0, &size)) {
        STARTUPINFOEXW info = {
            .StartupInfo     = { .cb = sizeof(info), .dwFlags = STARTF_USESTDHANDLES, .hStdOutput = output },
            .lpAttributeList = list,
        };
        started =
            UpdateProcThreadAttribute(list, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, &output, sizeof(output), nullptr,
                                      nullptr) &&
            CreateProcessW(program, command, nullptr, nullptr, TRUE, CREATE_NO_WINDOW | EXTENDED_STARTUPINFO_PRESENT,
                           nullptr, nullptr, &info.StartupInfo, process);
        DeleteProcThreadAttributeList(list);
    }
    free(list);
    return started;
}

static bool read_all(HANDLE pipe, char *text, size_t cap, size_t *length) {
    DWORD count = 0;
    *length     = 0;
    while (*length < cap && ReadFile(pipe, text + *length, (DWORD)(cap - *length), &count, nullptr) && count > 0) {
        *length += count;
    }
    return *length < cap;
}

bool curl_get(const char *url, char *text, size_t cap, size_t *length) {
    wchar_t             folder[MAX_PATH], program[MAX_PATH + 16], command[COMMAND_CAP];
    SECURITY_ATTRIBUTES inherit = { .nLength = sizeof(inherit), .bInheritHandle = TRUE };
    PROCESS_INFORMATION process = {};
    HANDLE              ours = nullptr, theirs = nullptr;
    UINT                found = GetSystemDirectoryW(folder, MAX_PATH);
    // The full path, so no other curl.exe is started; -q, so the user's settings for curl play no part
    if (found == 0 || found >= MAX_PATH || strpbrk(url, "\" \\") != nullptr ||
        swprintf(program, MAX_PATH + 16, L"%ls\\curl.exe", folder) < 0 ||
        swprintf(command, COMMAND_CAP, L"curl.exe -q --silent --proto =https --max-time 20 --url \"%hs\"", url) < 0 ||
        !CreatePipe(&ours, &theirs, &inherit, 0)) {
        return false;
    }
    bool started = start(program, command, theirs, &process);
    CloseHandle(theirs); // Or reading would never end
    bool ok = started && read_all(ours, text, cap, length);
    CloseHandle(ours);
    if (started) {
        DWORD code = 1;
        if (WaitForSingleObject(process.hProcess, END_MS) != WAIT_OBJECT_0) {
            TerminateProcess(process.hProcess, 1);
        }
        ok = ok && GetExitCodeProcess(process.hProcess, &code) && code == 0;
        CloseHandle(process.hThread);
        CloseHandle(process.hProcess);
    }
    return ok;
}
