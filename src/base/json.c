#include "base/json.h"

#include <stdckdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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

// Reading. `rest` is what has not been read yet; every function moves it forward.

constexpr int MAX_DEPTH = 32;

static bool skip(String *rest, char c) {
    if (rest->length == 0 || rest->data[0] != c) {
        return false;
    }
    *rest = str_view(rest->data + 1, rest->length - 1);
    return true;
}

static void skip_space(String *rest) {
    while (skip(rest, ' ') || skip(rest, '\n') || skip(rest, '\r') || skip(rest, '\t')) {}
}

static bool skip_word(String *rest, String word) {
    if (rest->length < word.length || !StrEq(str_view(rest->data, word.length), word)) {
        return false;
    }
    *rest = str_view(rest->data + word.length, rest->length - word.length);
    return true;
}

static bool skip_digits(String *rest) {
    size_t before = rest->length;
    while (rest->length > 0 && rest->data[0] >= '0' && rest->data[0] <= '9') {
        skip(rest, rest->data[0]);
    }
    return rest->length < before;
}

static bool skip_number(String *rest) {
    skip(rest, '-');
    if (!skip(rest, '0') && !skip_digits(rest)) {
        return false;
    }
    if (skip(rest, '.') && !skip_digits(rest)) {
        return false;
    }
    if (skip(rest, 'e') || skip(rest, 'E')) {
        if (!skip(rest, '+')) {
            skip(rest, '-');
        }
        return skip_digits(rest);
    }
    return true;
}

static bool read_hex(String *rest, uint32_t *code) {
    *code = 0;
    for (int i = 0; i < 4; i++) {
        char c     = rest->length > 0 ? rest->data[0] : '\0';
        int  digit = c >= '0' && c <= '9'   ? c - '0'
                     : c >= 'a' && c <= 'f' ? c - 'a' + 10
                     : c >= 'A' && c <= 'F' ? c - 'A' + 10
                                            : -1;
        if (digit < 0) {
            return false;
        }
        *code = *code * 16 + (uint32_t)digit;
        skip(rest, c);
    }
    return true;
}

static bool skip_string(String *rest) {
    if (!skip(rest, '"')) {
        return false;
    }
    while (rest->length > 0 && (unsigned char)rest->data[0] >= 0x20) {
        char c = rest->data[0];
        skip(rest, c);
        if (c == '"') {
            return true;
        }
        if (c == '\\') {
            uint32_t code = 0;
            char     next = rest->length > 0 ? rest->data[0] : '\0';
            if (next == '\0' || strchr("\"\\/bfnrtu", next) == nullptr) {
                return false;
            }
            skip(rest, next);
            if (next == 'u' && !read_hex(rest, &code)) {
                return false;
            }
        }
    }
    return false;
}

static bool skip_value(String *rest, int depth);

static bool skip_container(String *rest, char close, int depth) {
    if (depth >= MAX_DEPTH) {
        return false;
    }
    skip(rest, rest->data[0]);
    skip_space(rest);
    if (skip(rest, close)) {
        return true;
    }
    do {
        skip_space(rest);
        if (close == '}') {
            if (!skip_string(rest)) {
                return false;
            }
            skip_space(rest);
            if (!skip(rest, ':')) {
                return false;
            }
            skip_space(rest);
        }
        if (!skip_value(rest, depth + 1)) {
            return false;
        }
        skip_space(rest);
    } while (skip(rest, ','));
    return skip(rest, close);
}

static bool skip_value(String *rest, int depth) {
    switch (rest->length > 0 ? rest->data[0] : '\0') {
        case '{':
            return skip_container(rest, '}', depth);
        case '[':
            return skip_container(rest, ']', depth);
        case '"':
            return skip_string(rest);
        case 't':
            return skip_word(rest, S("true"));
        case 'f':
            return skip_word(rest, S("false"));
        case 'n':
            return skip_word(rest, S("null"));
        default:
            return skip_number(rest);
    }
}

static bool read_value(String *rest, JsonValue *value) {
    skip_space(rest);
    String start = *rest;
    if (!skip_value(rest, 0)) {
        *value = (JsonValue){};
        return false;
    }
    char c      = start.data[0];
    value->raw  = str_view(start.data, start.length - rest->length);
    value->type = c == '{'               ? JSON_OBJECT
                  : c == '['             ? JSON_ARRAY
                  : c == '"'             ? JSON_STRING
                  : c == 'n'             ? JSON_NULL
                  : c == 't' || c == 'f' ? JSON_BOOL
                                         : JSON_NUMBER;
    return true;
}

bool json_parse(String text, JsonValue *value) {
    bool ok = read_value(&text, value);
    skip_space(&text);
    if (!ok || text.length > 0) {
        *value = (JsonValue){};
        return false;
    }
    return true;
}

JsonIterator json_iterate(JsonValue container) {
    if (container.type != JSON_ARRAY && container.type != JSON_OBJECT) {
        return (JsonIterator){};
    }
    return (JsonIterator){ str_view(container.raw.data + 1, container.raw.length - 2), container.type == JSON_OBJECT };
}

bool json_next(JsonIterator *iterator, String *key, JsonValue *value) {
    String *rest = &iterator->rest;
    skip_space(rest);
    skip(rest, ',');
    skip_space(rest);
    if (rest->length == 0) {
        return false;
    }
    if (iterator->object) {
        JsonValue name;
        if (!read_value(rest, &name) || name.type != JSON_STRING) {
            return false;
        }
        if (key != nullptr) {
            *key = str_view(name.raw.data + 1, name.raw.length - 2);
        }
        skip_space(rest);
        skip(rest, ':');
    }
    return read_value(rest, value);
}

JsonValue json_get(JsonValue object, String key) {
    JsonIterator iterator = json_iterate(object);
    String       name     = {};
    JsonValue    value    = {};
    while (iterator.object && json_next(&iterator, &name, &value)) {
        if (StrEq(name, key)) {
            return value;
        }
    }
    return (JsonValue){};
}

bool json_bool(JsonValue value) {
    return value.type == JSON_BOOL && value.raw.data[0] == 't';
}

int64_t json_int(JsonValue value) {
    if (value.type != JSON_NUMBER) {
        return 0;
    }
    int64_t result   = 0;
    bool    negative = skip(&value.raw, '-');
    for (size_t i = 0; i < value.raw.length; i++) {
        int digit = value.raw.data[i] - '0';
        if (digit < 0 || digit > 9 || ckd_mul(&result, result, 10) || ckd_add(&result, result, digit)) {
            return 0;
        }
    }
    return negative ? -result : result;
}

static uint32_t read_escape(String *rest) {
    char c = rest->data[0];
    skip(rest, c);
    switch (c) {
        case 'b':
            return '\b';
        case 'f':
            return '\f';
        case 'n':
            return '\n';
        case 'r':
            return '\r';
        case 't':
            return '\t';
        case 'u':
            break;
        default:
            return (unsigned char)c;
    }
    constexpr uint32_t REPLACEMENT = 0xFFFD;
    uint32_t           code = 0, low = 0;
    read_hex(rest, &code);
    if (code < 0xD800 || code > 0xDFFF) {
        return code;
    }
    // Characters above U+FFFF are written as two escapes
    String after = *rest;
    if (code > 0xDBFF || !skip_word(&after, S("\\u")) || !read_hex(&after, &low) || low < 0xDC00 || low > 0xDFFF) {
        return REPLACEMENT;
    }
    *rest = after;
    return 0x10000 + ((code - 0xD800) << 10) + (low - 0xDC00);
}

static size_t encode_utf8(uint32_t code, char out[static 4]) {
    if (code < 0x80) {
        out[0] = (char)code;
        return 1;
    }
    size_t count = code < 0x800 ? 2 : code < 0x10000 ? 3 : 4;
    for (size_t i = count - 1; i > 0; i--) {
        out[i] = (char)(0x80 | (code & 0x3F));
        code >>= 6;
    }
    static const unsigned char LEAD[] = { 0, 0, 0xC0, 0xE0, 0xF0 };
    out[0]                            = (char)(LEAD[count] | code);
    return count;
}

size_t json_text(JsonValue value, char *text, size_t cap) {
    if (value.type != JSON_STRING) {
        return 0;
    }
    String rest   = str_view(value.raw.data + 1, value.raw.length - 2);
    size_t length = 0;
    while (rest.length > 0) {
        if (skip(&rest, '\\')) {
            char   encoded[4];
            size_t count = encode_utf8(read_escape(&rest), encoded);
            if (count > cap - length) {
                break;
            }
            memcpy(text + length, encoded, count);
            length += count;
            continue;
        }
        const char *escape = memchr(rest.data, '\\', rest.length);
        String      plain  = str_view(rest.data, escape != nullptr ? (size_t)(escape - rest.data) : rest.length);
        size_t      count  = str_clip(plain, cap - length).length;
        memcpy(text + length, plain.data, count);
        length += count;
        if (count < plain.length) {
            break;
        }
        rest = str_view(rest.data + count, rest.length - count);
    }
    return length;
}

double json_number(JsonValue value) {
    char text[64] = {};
    if (value.type != JSON_NUMBER || value.raw.length >= sizeof(text)) {
        return 0;
    }
    memcpy(text, value.raw.data, value.raw.length); // strtod needs its end
    return strtod(text, nullptr);
}
