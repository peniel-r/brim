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

bool str_is_utf8(String s) {
    return s.length == 0 || (s.length <= INT_MAX &&
                             MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s.data, (int)s.length, nullptr, 0) > 0);
}

uint64_t str_hash(String s) { // FNV-1a
    uint64_t result = 14695981039346656037u;
    for (size_t i = 0; i < s.length; i++) {
        result = (result ^ (unsigned char)s.data[i]) * 1099511628211u;
    }
    return result;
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

String str_from_wide(const wchar_t *wide, size_t length, char *out, size_t cap) {
    if (cap > INT_MAX) {
        cap = INT_MAX;
    }
    // Every unit needs at least one byte, so more than `cap` never fit
    for (size_t count = length < cap ? length : cap; count > 0;) {
        if (count < length && IS_HIGH_SURROGATE(wide[count - 1])) {
            count--; // Would split a character
            continue;
        }
        int needed = WideCharToMultiByte(CP_UTF8, 0, wide, (int)count, nullptr, 0, nullptr, nullptr);
        if (needed <= 0) {
            break;
        }
        if ((size_t)needed <= cap) {
            WideCharToMultiByte(CP_UTF8, 0, wide, (int)count, out, (int)cap, nullptr, nullptr);
            return str_view(out, (size_t)needed);
        }
        size_t extra = ((size_t)needed - cap + 2) / 3; // A unit needs at most three bytes
        count -= extra;
    }
    return str_view(out, 0);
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
