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

// Received text that has not been handed out yet. Set `data` and `cap`; the rest starts at zero.
typedef struct {
    char  *data;
    size_t cap;
    size_t start, end;
} LineBuffer;

// The name `program` uses in this Windows session: \\.\pipe\<program>-<session id>
void pipe_session_name(const wchar_t *program, wchar_t *name, size_t cap);

// Only the current user can connect. Fails if another process already listens on this name.
bool pipe_listen(Pipe *pipe, const wchar_t *name, HANDLE stop);
bool pipe_accept(Pipe *pipe);     // Waits for a client; false when stopped
void pipe_disconnect(Pipe *pipe); // Gives the client a moment to read the last reply

bool pipe_connect(Pipe *pipe, const wchar_t *name, HANDLE stop, DWORD timeout_ms);
void pipe_close(Pipe *pipe);

// `line` points into `buffer`, without the line break, until the next call. INFINITE waits for `stop`.
// Fails if the line does not fit.
bool pipe_read_line(Pipe *pipe, LineBuffer *buffer, DWORD timeout_ms, String *line);
bool pipe_write(Pipe *pipe, String text, DWORD timeout_ms);

// Sends one request, including its line break, from a thread of its own, so the caller never waits.
// Nobody learns the reply. The server may bring a window to the front, as after a click on it.
void pipe_post(const wchar_t *name, String request);

#endif
