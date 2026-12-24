#ifndef BRIM_JSON_H
#define BRIM_JSON_H

#include "base/text.h"

// `s` as a quoted JSON string, null-terminated
String json_quote(Arena *arena, String s);

// Reading. A value is a view into the text it was parsed from, and nothing is allocated. Asking a
// value for something it does not have gives JSON_NONE, 0, false or no text, so lookups can be chained.
typedef enum { JSON_NONE, JSON_NULL, JSON_BOOL, JSON_NUMBER, JSON_STRING, JSON_ARRAY, JSON_OBJECT } JsonType;

typedef struct {
    JsonType type;
    String   raw;
} JsonValue;

typedef struct {
    String rest;
    bool   object;
} JsonIterator;

bool      json_parse(String text, JsonValue *value); // Checks all of the text
JsonValue json_get(JsonValue object, String key);    // Keys with escapes are not found
bool      json_bool(JsonValue value);
int64_t   json_int(JsonValue value); // Whole numbers only
double    json_number(JsonValue value);
size_t    json_text(JsonValue value, char *text, size_t cap); // Decodes a string, shortened to fit; returns its length

JsonIterator json_iterate(JsonValue container);
bool         json_next(JsonIterator *iterator, String *key, JsonValue *value); // `key` may be nullptr

#endif
