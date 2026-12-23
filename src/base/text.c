#define BASE_IMPLEMENTATION
#include "base/text.h"

String str_trim(String s) {
    while (s.length > 0 && is_space(s.data[0])) {
        s.data++;
        s.length--;
    }
    while (s.length > 0 && is_space(s.data[s.length - 1])) {
        s.length--;
    }
    return s;
}

String str_clip(String s, size_t max) {
    if (s.length > max) {
        s.length = max;
        while (s.length > 0 && ((unsigned char)s.data[s.length] & 0xC0) == 0x80) {
            s.length--;
        }
    }
    return s;
}

WideString str_to_wide(Arena *arena, String s) {
    if (s.length > INT_MAX) {
        s.length = 0;
    }
    // UTF-16 never needs more units than UTF-8 needs bytes
    wchar_t *wide = arena_new(arena, wchar_t, s.length + 1);
    int      n    = s.length > 0 ? MultiByteToWideChar(CP_UTF8, 0, s.data, (int)s.length, wide, (int)s.length) : 0;
    return (WideString){ (size_t)n, wide };
}

size_t str_byte_offset(String s, size_t wide_offset) {
    size_t i = 0;
    for (size_t units = 0; i < s.length; i++) {
        unsigned char byte = (unsigned char)s.data[i];
        if ((byte & 0xC0) == 0x80) {
            continue; // Belongs to the character before
        }
        units += byte >= 0xF0 ? 2 : 1;
        if (units > wide_offset) {
            break;
        }
    }
    return i;
}

Arena *arena_create(size_t chunk_size) {
#ifdef BRIM_ASAN
    chunk_size = 1; // Anything larger than a chunk is allocated on its own
#endif
    return ArenaCreate(chunk_size);
}

void arena_clear(Arena **arena) {
#ifdef BRIM_ASAN
    ArenaFree(*arena);
    *arena = arena_create(1);
#else
    ArenaReset(*arena);
#endif
}
