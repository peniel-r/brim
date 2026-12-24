#ifndef BRIM_FORMAT_H
#define BRIM_FORMAT_H

#include "base/text.h"

// Text such as "CPU {percent}%", in which a widget fills in the fields.

typedef struct {
    char  *data;
    size_t cap;
    size_t length;
} Output;

void                               output_text(Output *out, String text);               // Shortened to fit
[[gnu::format(printf, 2, 3)]] void output_format(Output *out, const char *format, ...); // At most 63 bytes

typedef struct {
    char *name; // With its braces
    void (*put)(Output *out, void *state);
    // Writes the widest value, so that the widget can keep its size. nullptr if it has no limit, as with names.
    void (*widest)(Output *out, void *state);
} Field;

typedef struct {
    const Field *items;
    size_t       count;
} FieldList;

#define FIELDS(items) { items, sizeof(items) / sizeof((items)[0]) }

bool format_has(String format, char *field);

// The first field of `format` that is not in the list, or no text
String format_unknown(String format, FieldList fields);

// `state` is handed to the fields
void format_write(Output *out, String format, FieldList fields, void *state);

// The same with the widest values, to be measured. False if no field of `format` has one.
bool format_widest(Output *out, String format, FieldList fields, void *state);

void put_widest_percent(Output *out, void *state); // For `widest`, without the sign

#endif
