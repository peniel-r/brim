#ifndef BRIM_FILE_H
#define BRIM_FILE_H

#include "base/text.h"

// Reads a whole file of at most `max` bytes. A missing file is not an error: it gives an empty text.
bool file_read(Arena *arena, const wchar_t *path, size_t max, String *text);

// Replaces the whole file at once, so nobody ever reads half of it. Creates its folder. An empty text removes the file.
bool file_write(const wchar_t *path, String text);

// Whether it is the name of something in a folder: one that comes from others must not lead out of it
bool file_is_name(String name);

// Differs after the file was changed. 0 if there is no file. The name may have wildcards: then it stands for all
// files that match.
uint64_t file_stamp(const wchar_t *path);

// The same for all files whose names end in `ending`, such as L".lua", in a folder and four levels below it
uint64_t file_stamp_tree(const wchar_t *folder, const wchar_t *ending);

// Names of the files that match, without their folder and their extension, in no particular order. At most max.
size_t file_list(Arena *arena, const wchar_t *pattern, String *names, size_t max);

// Signaled when anything in the folder of `path` changes, or in those below it if it is `deep`. Continue with
// FindNextChangeNotification and end with FindCloseChangeNotification. nullptr if the folder cannot be watched.
void *file_watch(const wchar_t *path, bool deep);

#endif
