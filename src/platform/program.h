#ifndef BRIM_PROGRAM_H
#define BRIM_PROGRAM_H

#include "base/text.h"

#include <windows.h>

// Runs a program without a window and collects what it prints

typedef struct {
    const wchar_t *program;  // The full path, or nullptr to look for the first word of `command`, as Windows does
    wchar_t       *command;  // Windows may write to it
    const wchar_t *folder;   // To run it in, or nullptr
    HANDLE         stop;     // Ends the program when it is set. May be nullptr
    uint32_t       limit_ms; // Ends it after this time
    size_t         max;      // Bytes that it may print
} ProgramRequest;

typedef enum { PROGRAM_ENDED, PROGRAM_NOT_STARTED, PROGRAM_TOO_SLOW, PROGRAM_TOO_LONG, PROGRAM_STOPPED } ProgramEnd;

typedef struct {
    ProgramEnd end;
    DWORD      code; // Of PROGRAM_ENDED
    char      *text; // Release it with free. nullptr if there is none
    size_t     length;
} ProgramResult;

// Waits for the program: not for the main thread. A program that this one started may go on if it ended in time.
void program_run(const ProgramRequest *request, ProgramResult *result);

// Adds one argument to a command line, quoted as programs expect it. False if it does not fit.
bool program_add_argument(wchar_t *command, size_t cap, String argument);

#endif
