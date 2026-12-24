#ifndef BRIM_TOML_H
#define BRIM_TOML_H

#include "script/script.h"

// Reads a TOML document and leaves it as a table on the stack of `script`, so the same code can check settings from
// TOML and from Lua. On failure nothing is left there, and `error` has a message with the line.
bool toml_push(Script *script, String source, char *error, size_t cap);

#endif
