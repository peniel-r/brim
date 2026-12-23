#ifndef BRIM_FILE_H
#define BRIM_FILE_H

#include "base/text.h"

// Reads a whole file of at most `max` bytes. A missing file is not an error: it gives an empty text.
bool file_read(Arena *arena, const wchar_t *path, size_t max, String *text);

#endif
