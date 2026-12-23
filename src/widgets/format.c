#include "widgets/format.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

void output_text(Output *out, String text) {
    size_t count = str_clip(text, out->cap - out->length).length;
    if (count > 0) {
        memcpy(out->data + out->length, text.data, count);
        out->length += count;
    }
}

void output_format(Output *out, const char *format, ...) {
    char    text[64];
    va_list args;
    va_start(args, format);
    int n = vsnprintf(text, sizeof(text), format, args);
    va_end(args);
    if (n > 0) {
        output_text(out, str_view(text, (size_t)n < sizeof(text) ? (size_t)n : sizeof(text) - 1));
    }
}

typedef enum { PART_TEXT, PART_FIELD } PartKind;

// Splits the next part off `format`: a field with its braces, or the text before one
static PartKind next_part(String *format, String *part) {
    const char *brace = memchr(format->data, '{', format->length);
    PartKind    kind  = PART_TEXT;
    *part             = str_view(format->data, brace != nullptr ? (size_t)(brace - format->data) : format->length);
    if (brace == format->data) {
        const char *end = memchr(brace, '}', format->length);
        *part           = str_view(brace, end != nullptr ? (size_t)(end - brace) + 1 : format->length);
        kind            = PART_FIELD;
    }
    *format = str_view(format->data + part->length, format->length - part->length);
    return kind;
}

static const Field *find(FieldList fields, String name) {
    for (size_t i = 0; i < fields.count; i++) {
        if (StrEq(s(fields.items[i].name), name)) {
            return &fields.items[i];
        }
    }
    return nullptr;
}

bool format_has(String format, char *field) {
    String part;
    while (format.length > 0) {
        if (next_part(&format, &part) == PART_FIELD && StrEq(part, s(field))) {
            return true;
        }
    }
    return false;
}

String format_unknown(String format, FieldList fields) {
    String part;
    while (format.length > 0) {
        if (next_part(&format, &part) == PART_FIELD && find(fields, part) == nullptr) {
            return part;
        }
    }
    return (String){};
}

void format_write(Output *out, String format, FieldList fields, void *state) {
    String part;
    while (format.length > 0) {
        const Field *field = next_part(&format, &part) == PART_FIELD ? find(fields, part) : nullptr;
        if (field != nullptr) {
            field->put(out, state);
        } else {
            output_text(out, part);
        }
    }
}
