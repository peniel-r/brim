#ifndef BRIM_CLIENT_H
#define BRIM_CLIENT_H

#include <stddef.h>
#include <wchar.h>

constexpr size_t IPC_LINE_MAX  = 1024;
constexpr size_t IPC_REPLY_MAX = 4096;

// Sends the words as one command to the running brim and prints the reply. Returns the exit code.
int client_send(int count, wchar_t **words);

#endif
