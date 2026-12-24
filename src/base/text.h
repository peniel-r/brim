#ifndef BRIM_TEXT_H
#define BRIM_TEXT_H

// base.h supplies String, S(), StrEq, Arena and more. This header adds what it lacks: views that
// share memory instead of copying it, UTF-16, and arenas that AddressSanitizer can check.
#include "base.h"

#if defined(__has_feature)
#if __has_feature(address_sanitizer)
#define BRIM_ASAN 1
#endif
#endif

#define STR_FMT "%.*s"
#define STR_ARG(s) (int)(s).length, (s).data

typedef struct {
    size_t   length;
    wchar_t *data; // Null-terminated
} WideString;

// Views: part of a text that someone else owns. Not null-terminated, and not to be written to.
static inline String str_view(const char *data, size_t length) {
    return (String){ .length = length, .data = (char *)data };
}
String str_trim(String s);             // Unlike StrTrim, leaves the original alone
String str_clip(String s, size_t max); // At most `max` bytes, without splitting a UTF-8 character

bool     str_is_utf8(String s);
uint64_t str_hash(String s); // Whether all of it is valid

WideString str_to_wide(Arena *arena, String s);
String     str_from_wide(const wchar_t *wide, size_t length, char *out, size_t cap); // Shortened to fit
size_t     str_byte_offset(String s, size_t wide_offset); // Where in `s` a position in its UTF-16 form is

// Use these instead of ArenaCreate and ArenaReset. In the asan build every allocation gets a block
// of its own, so overflows and use after a clear are caught; base.h alone would hide them.
Arena *arena_create(size_t chunk_size);
void   arena_clear(Arena **arena);

// Zeroed memory; ends the program if there is none. `count` must have a known upper limit.
#define arena_new(arena, T, count) ((T *)ArenaAllocAligned((arena), sizeof(T) * (count), alignof(T)))

#endif
