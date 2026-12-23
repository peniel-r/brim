#ifndef BRIM_JSON_H
#define BRIM_JSON_H

#include "base/text.h"

// `s` as a quoted JSON string, null-terminated
String json_quote(Arena *arena, String s);

#endif
