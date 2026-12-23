#ifndef BRIM_PIPE_H
#define BRIM_PIPE_H

#include "base/text.h"

#include <windows.h>

// One end of a named pipe that carries lines of text. Used for our own server and for clients of
// any program that speaks the same way. Every wait has a timeout and ends early when `stop` is set.
typedef struct {
    HANDLE handle;
    HANDLE io_event;
    HANDLE stop; // Not owned, may be nullptr
} Pipe;

// Only the current user can connect. Fails if another process already listens on this name.
bool pipe_listen(Pipe *pipe, const wchar_t *name, HANDLE stop);
bool pipe_accept(Pipe *pipe);     // Waits for a client; false when stopped
void pipe_disconnect(Pipe *pipe); // Gives the client a moment to read the last reply

bool pipe_connect(Pipe *pipe, const wchar_t *name, HANDLE stop, DWORD timeout_ms);
void pipe_close(Pipe *pipe);

// `line` points into `buffer` and excludes the line break
bool pipe_read_line(Pipe *pipe, char *buffer, size_t cap, DWORD timeout_ms, String *line);
bool pipe_write(Pipe *pipe, String text, DWORD timeout_ms);

#endif
