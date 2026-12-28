#ifndef BRIM_THEME_H
#define BRIM_THEME_H

#include "script/script.h"

// Themes are TOML files with the settings of a look: those of the user in a folder, and those in themes/, which are
// part of the program. One of the user wins over a built-in one with the same name. A theme may come from a stranger;
// it is only data, and config.c decides what it may set.

constexpr size_t THEMES_MAX = 64;

// Leaves the settings of a theme as a table on the stack, together with those of the theme it `inherits` and of its
// variant for a light or dark Windows. `folder` may be nullptr. On failure nothing is left there.
bool theme_push(Script *script, Arena *arena, const wchar_t *folder, String name, bool dark, char *error, size_t cap);

// Whether it sets `icons` itself. One that only inherits them is left out, because the other one has the same.
bool theme_has_icons(Arena *arena, const wchar_t *folder, String name);

size_t theme_list(Arena *arena, const wchar_t *folder, String names[static THEMES_MAX]); // Every name once

#endif
