#include "platform/program.h"

#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>

constexpr DWORD  END_MS     = 5000; // To end after closing the output
constexpr DWORD  DRAIN_MS   = 200;  // For the rest of the output after ending
constexpr size_t FIRST_SIZE = 16 * 1024;
constexpr DWORD  PIPE_SIZE  = 64 * 1024;

typedef struct {
    HANDLE              job; // Has the program and what it starts
    HANDLE              output;
    HANDLE              event;
    PROCESS_INFORMATION info;
} Process;

// A pipe that we can wait for with a time limit. CreatePipe makes only ones without.
static bool create_pipe(HANDLE *ours, HANDLE *theirs) {
    static LONG         number;
    wchar_t             name[64];
    SECURITY_ATTRIBUTES inherit = { .nLength = sizeof(inherit), .bInheritHandle = TRUE };
    swprintf(name, 64, L"\\\\.\\pipe\\brim-output-%lu-%ld", GetCurrentProcessId(), InterlockedIncrement(&number));
    *theirs = INVALID_HANDLE_VALUE;
    *ours   = CreateNamedPipeW(name, PIPE_ACCESS_INBOUND | FILE_FLAG_OVERLAPPED | FILE_FLAG_FIRST_PIPE_INSTANCE,
                               PIPE_TYPE_BYTE | PIPE_REJECT_REMOTE_CLIENTS, 1, 0, PIPE_SIZE, 0, nullptr);
    if (*ours != INVALID_HANDLE_VALUE) {
        *theirs = CreateFileW(name, GENERIC_WRITE, 0, &inherit, OPEN_EXISTING, 0, nullptr);
    }
    return *theirs != INVALID_HANDLE_VALUE;
}

// Only `output` is inherited, so that the program cannot hold on to anything else of ours
static bool create_process(const ProgramRequest *request, HANDLE output, PROCESS_INFORMATION *info) {
    SIZE_T size = 0;
    InitializeProcThreadAttributeList(nullptr, 1, 0, &size);
    LPPROC_THREAD_ATTRIBUTE_LIST list = malloc(size);
    if (list == nullptr) {
        return false;
    }
    bool started = false;
    if (InitializeProcThreadAttributeList(list, 1, 0, &size)) {
        STARTUPINFOEXW startup = {
            .StartupInfo     = { .cb = sizeof(startup), .dwFlags = STARTF_USESTDHANDLES, .hStdOutput = output },
            .lpAttributeList = list,
        };
        // Suspended, so that it is in its job before it can start anything
        started = UpdateProcThreadAttribute(list, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, &output, sizeof(output),
                                            nullptr, nullptr) &&
                  CreateProcessW(request->program, request->command, nullptr, nullptr, TRUE,
                                 CREATE_NO_WINDOW | CREATE_SUSPENDED | EXTENDED_STARTUPINFO_PRESENT, nullptr,
                                 request->folder, &startup.StartupInfo, info);
        DeleteProcThreadAttributeList(list);
    }
    free(list);
    return started;
}

// With `end_all`, closing the job ends the programs in it. That also happens if Brim ends.
static bool limit_job(HANDLE job, bool end_all) {
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits = {};
    limits.BasicLimitInformation.LimitFlags     = end_all ? JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE : 0;
    return SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limits, sizeof(limits));
}

static bool start(Process *process, const ProgramRequest *request) {
    HANDLE theirs;
    *process = (Process){ .job = CreateJobObjectW(nullptr, nullptr), .event = CreateEventW(nullptr, TRUE, 0, nullptr) };
    bool started = create_pipe(&process->output, &theirs) && process->job != nullptr && process->event != nullptr &&
                   limit_job(process->job, true) && create_process(request, theirs, &process->info);
    if (theirs != INVALID_HANDLE_VALUE) {
        CloseHandle(theirs); // Or reading would never end
    }
    if (started && !AssignProcessToJobObject(process->job, process->info.hProcess)) {
        TerminateProcess(process->info.hProcess, 1);
        return false;
    }
    if (started) {
        ResumeThread(process->info.hThread);
    }
    return started;
}

static void finish(Process *process) {
    HANDLE handles[] = { process->job, process->event, process->info.hThread, process->info.hProcess };
    for (size_t i = 0; i < sizeof(handles) / sizeof(handles[0]); i++) {
        if (handles[i] != nullptr) {
            CloseHandle(handles[i]);
        }
    }
    if (process->output != INVALID_HANDLE_VALUE) {
        CloseHandle(process->output);
    }
}

static bool make_room(ProgramResult *result, size_t *cap, size_t max) {
    if (result->length < *cap) {
        return true;
    }
    size_t next = *cap == 0 ? FIRST_SIZE : *cap * 2;
    next        = next > max + 1 ? max + 1 : next; // One more, to notice that there is too much
    char *text  = next > *cap ? realloc(result->text, next) : nullptr;
    if (text != nullptr) {
        result->text = text;
        *cap         = next;
    }
    return text != nullptr;
}

static DWORD time_left(uint64_t deadline) {
    uint64_t now = GetTickCount64();
    return now < deadline ? (DWORD)(deadline - now) : 0;
}

static ProgramEnd read_all(Process *process, const ProgramRequest *request, uint64_t deadline, ProgramResult *result) {
    size_t cap     = 0;
    bool   running = true;
    for (;;) {
        OVERLAPPED ov    = { .hEvent = process->event };
        DWORD      count = 0;
        if (!make_room(result, &cap, request->max)) {
            return PROGRAM_TOO_LONG;
        }
        if (!ReadFile(process->output, result->text + result->length, (DWORD)(cap - result->length), nullptr, &ov) &&
            GetLastError() != ERROR_IO_PENDING) {
            return PROGRAM_ENDED;
        }
        DWORD ready;
        do {
            HANDLE handles[3]   = { process->event };
            DWORD  handle_count = 1, stop = MAXDWORD, ended = MAXDWORD;
            if (request->stop != nullptr) {
                stop                    = handle_count;
                handles[handle_count++] = request->stop;
            }
            if (running) {
                ended                   = handle_count;
                handles[handle_count++] = process->info.hProcess;
            }
            ready = WaitForMultipleObjects(handle_count, handles, FALSE, time_left(deadline));
            if (ready == ended) { // What it started may keep the output open
                running         = false;
                uint64_t latest = GetTickCount64() + DRAIN_MS;
                deadline        = latest < deadline ? latest : deadline;
                continue;
            }
            if (ready != WAIT_OBJECT_0) {
                CancelIoEx(process->output, &ov);
                GetOverlappedResult(process->output, &ov, &count, TRUE);
                result->length += count;
                return ready == stop ? PROGRAM_STOPPED : running ? PROGRAM_TOO_SLOW : PROGRAM_ENDED;
            }
        } while (ready != WAIT_OBJECT_0);
        if (!GetOverlappedResult(process->output, &ov, &count, FALSE)) {
            return PROGRAM_ENDED;
        }
        result->length += count;
        if (result->length > request->max) {
            return PROGRAM_TOO_LONG;
        }
    }
}

void program_run(const ProgramRequest *request, ProgramResult *result) {
    Process  process;
    uint64_t deadline = GetTickCount64() + request->limit_ms;
    *result           = (ProgramResult){ .end = PROGRAM_NOT_STARTED };
    if (start(&process, request)) {
        result->end = read_all(&process, request, deadline, result);
        if (result->end == PROGRAM_ENDED && (WaitForSingleObject(process.info.hProcess, END_MS) != WAIT_OBJECT_0 ||
                                             !GetExitCodeProcess(process.info.hProcess, &result->code))) {
            result->end = PROGRAM_TOO_SLOW;
        }
        if (result->end == PROGRAM_ENDED) {
            limit_job(process.job, false);
        } else {
            TerminateJobObject(process.job, 1);
        }
    }
    finish(&process);
}

static bool put(wchar_t *command, size_t cap, size_t *length, wchar_t c, size_t count) {
    while (count > 0 && *length + 1 < cap) {
        command[(*length)++] = c;
        count--;
    }
    command[*length] = L'\0';
    return count == 0;
}

// Backslashes count only before a quote; there each needs another one
bool program_add_argument(wchar_t *command, size_t cap, String argument) {
    Arena     *arena  = arena_create(1024);
    WideString wide   = str_to_wide(arena, argument);
    size_t     length = wcslen(command), slashes = 0;
    bool       plain = wide.length > 0 && wcspbrk(wide.data, L" \t\"") == nullptr;
    bool       ok    = (length == 0 || put(command, cap, &length, L' ', 1)) && wcslen(wide.data) == wide.length;
    ok               = ok && (plain || put(command, cap, &length, L'"', 1));
    for (size_t i = 0; ok && i < wide.length; i++) {
        wchar_t c = wide.data[i];
        ok        = (c != L'"' || put(command, cap, &length, L'\\', slashes + 1)) && put(command, cap, &length, c, 1);
        slashes   = c == L'\\' ? slashes + 1 : 0;
    }
    ok = ok && (plain || (put(command, cap, &length, L'\\', slashes) && put(command, cap, &length, L'"', 1)));
    ArenaFree(arena);
    return ok;
}
