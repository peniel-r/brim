#ifndef BRIM_THEME_H
#define BRIM_THEME_H

#include "base/text.h"

// Themes are Lua files that return the settings of a look: those of the user in a folder, and those in
// themes/, which are part of the program. One of the user wins over a built-in one with the same name.

constexpr size_t THEMES_MAX = 64;

// The program's own; the first one is the base of all others
String theme_built_in(String name); // Empty if there is none

// `folder` may be nullptr. False with a message in `error` if there is no such theme or it can't be read.
bool   theme_read(Arena *arena, const wchar_t *folder, String name, String *source, char *error, size_t cap);
size_t theme_list(Arena *arena, const wchar_t *folder, String names[static THEMES_MAX]); // Every name once

#endif
