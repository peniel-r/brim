#ifndef BRIM_CONFIG_H
#define BRIM_CONFIG_H

#include "script/script.h"

typedef enum { SIDE_LEFT, SIDE_CENTER, SIDE_RIGHT, SIDE_COUNT } Side;

typedef struct {
    String   type;
    String   format;      // Empty: the widget's own default
    uint32_t interval_ms; // 0: the widget's own default
    int      update;      // Reference to a Lua function, or LUA_NOREF
} WidgetConfig;

typedef struct {
    WidgetConfig *items;
    size_t        count;
} WidgetList;

typedef struct {
    float      height;
    float      padding;
    float      spacing;
    bool       reserve_space;
    bool       gpu;
    String     font_family;
    float      font_size;
    uint32_t   background; // 0xAARRGGBB
    uint32_t   foreground;
    WidgetList widgets[SIDE_COUNT];
} Config;

// Applies the built-in defaults (examples/brim.lua), then `source` on top if it isn't empty.
// Text and lists are allocated from `arena`; Lua functions stay in `script`.
bool config_load(Config *config, Script *script, Arena *arena, String source, char *error, size_t cap);

#endif
