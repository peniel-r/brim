#include "base/json.h"

#include <stdio.h>

String json_quote(Arena *arena, String s) {
    constexpr size_t LONGEST_ESCAPE = 6; // \u001f
    char            *out            = arena_new(arena, char, s.length *LONGEST_ESCAPE + 3);
    size_t           n              = 0;
    out[n++]                        = '"';
    for (size_t i = 0; i < s.length; i++) {
        unsigned char c = (unsigned char)s.data[i];
        if (c < 0x20) {
            n += (size_t)snprintf(out + n, LONGEST_ESCAPE + 1, "\\u%04x", c);
            continue;
        }
        if (c == '"' || c == '\\') {
            out[n++] = '\\';
        }
        out[n++] = (char)c;
    }
    out[n++] = '"';
    out[n]   = '\0';
    return str_view(out, n);
}
