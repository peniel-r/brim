#ifndef BRIM_TASK_H
#define BRIM_TASK_H

#include "platform/program.h"

// Something that has to be waited for, on a thread of its own: a program, or an answer from the web.
// It sends `message` with `wparam` to `window` when it is done.

constexpr size_t TASK_COMMAND_CAP = 8192;
constexpr size_t TASK_MAX_BYTES   = 1024 * 1024; // Of the text

typedef struct Task Task;

typedef struct {
    ProgramResult program;
    int           status; // Of HTTP, for task_fetch; 0 without an answer
} TaskResult;

typedef struct {
    HWND   window;
    UINT   message;
    WPARAM wparam;
} TaskHost;

// nullptr on failure. A text that a program does not print in UTF-8 is converted from the code page of consoles.
Task *task_exec(const wchar_t *command, const wchar_t *folder, uint32_t limit_ms, const TaskHost *host);
Task *task_fetch(String url, const TaskHost *host); // Only what curl_accepts

const TaskResult *task_result(Task *task); // nullptr until it is done. Valid until task_close
void              task_close(Task *task);  // Ends the program too, and does not wait for that. Accepts nullptr

#endif
