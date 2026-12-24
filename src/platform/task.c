#include "platform/task.h"

#include "platform/curl.h"

#include <stdlib.h>
#include <string.h>
#include <wchar.h>

struct Task {
    LONG       users; // The owner and the thread
    LONG       done;  // `result` is only for the thread before that, and for the owner afterwards
    HANDLE     stop;
    TaskHost   host;
    TaskResult result;
    bool       fetch;
    uint32_t   limit_ms;
    wchar_t    folder[MAX_PATH]; // Empty for none
    size_t     length;
    union {
        wchar_t command[TASK_COMMAND_CAP];
        char    url[TASK_COMMAND_CAP];
    } what;
};

static void release(Task *task) {
    if (InterlockedDecrement(&task->users) == 0) {
        CloseHandle(task->stop);
        free(task->result.program.text);
        free(task);
    }
}

static void to_utf8(ProgramResult *result) {
    if (result->length == 0 || str_is_utf8(str_view(result->text, result->length))) {
        return;
    }
    int      length = (int)result->length; // At most TASK_MAX_BYTES
    wchar_t *wide   = malloc((size_t)length * sizeof(wchar_t));
    char    *text   = malloc((size_t)length * 3); // No character of a code page needs more
    if (wide != nullptr && text != nullptr) {
        int count      = MultiByteToWideChar(CP_OEMCP, 0, result->text, length, wide, length);
        result->length = (size_t)WideCharToMultiByte(CP_UTF8, 0, wide, count, text, length * 3, nullptr, nullptr);
        free(result->text);
        result->text = text;
        text         = nullptr;
    }
    free(wide);
    free(text);
}

static DWORD WINAPI run(void *param) {
    Task *task = param;
    if (task->fetch) {
        curl_fetch(str_view(task->what.url, task->length), task->stop, TASK_MAX_BYTES, &task->result.program,
                   &task->result.status);
    } else {
        program_run(&(ProgramRequest){ .command  = task->what.command,
                                       .folder   = task->folder[0] != L'\0' ? task->folder : nullptr,
                                       .stop     = task->stop,
                                       .limit_ms = task->limit_ms,
                                       .max      = TASK_MAX_BYTES },
                    &task->result.program);
        to_utf8(&task->result.program);
    }
    TaskHost host = task->host;
    InterlockedExchange(&task->done, 1);
    PostMessageW(host.window, host.message, host.wparam, 0);
    release(task);
    return 0;
}

static Task *create(const TaskHost *host) {
    Task *task = calloc(1, sizeof(Task));
    if (task != nullptr) {
        *task = (Task){ .users = 1, .host = *host, .stop = CreateEventW(nullptr, TRUE, FALSE, nullptr) };
        if (task->stop == nullptr) {
            free(task);
            return nullptr;
        }
    }
    return task;
}

static Task *start(Task *task) {
    task->users   = 2;
    HANDLE thread = CreateThread(nullptr, 0, run, task, 0, nullptr);
    if (thread == nullptr) {
        task->users = 1;
        release(task);
        return nullptr;
    }
    CloseHandle(thread);
    return task;
}

Task *task_exec(const wchar_t *command, const wchar_t *folder, uint32_t limit_ms, const TaskHost *host) {
    if (wcslen(command) >= TASK_COMMAND_CAP || (folder != nullptr && wcslen(folder) >= MAX_PATH)) {
        return nullptr;
    }
    Task *task = create(host);
    if (task == nullptr) {
        return nullptr;
    }
    wcscpy(task->what.command, command);
    wcscpy(task->folder, folder != nullptr ? folder : L"");
    task->limit_ms = limit_ms;
    return start(task);
}

Task *task_fetch(String url, const TaskHost *host) {
    Task *task = url.length < TASK_COMMAND_CAP ? create(host) : nullptr;
    if (task == nullptr) {
        return nullptr;
    }
    memcpy(task->what.url, url.data, url.length);
    task->length = url.length;
    task->fetch  = true;
    return start(task);
}

const TaskResult *task_result(Task *task) {
    return InterlockedCompareExchange(&task->done, 0, 0) != 0 ? &task->result : nullptr;
}

void task_close(Task *task) {
    if (task != nullptr) {
        SetEvent(task->stop);
        release(task);
    }
}
