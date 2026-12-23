#ifndef BRIM_FILE_H
#define BRIM_FILE_H

#include "base/text.h"

// Reads a whole file of at most `max` bytes. A missing file is not an error: it gives an empty text.
bool file_read(Arena *arena, const wchar_t *path, size_t max, String *text);

// Differs after the file was changed. 0 if there is no file.
uint64_t file_stamp(const wchar_t *path);

// Signaled when anything in the folder of `path` changes. Continue with FindNextChangeNotification and
// end with FindCloseChangeNotification. nullptr if the folder cannot be watched.
void *file_watch(const wchar_t *path);

#endif
