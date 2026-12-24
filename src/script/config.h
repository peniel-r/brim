#ifndef BRIM_CONFIG_H
#define BRIM_CONFIG_H

#include "script/script.h"
#include "script/table.h"

typedef enum { SIDE_LEFT, SIDE_CENTER, SIDE_RIGHT, SIDE_COUNT } Side;

// Of a widget. Above 0: the number of a monitor, as in \\.\DISPLAY2
typedef enum { MONITOR_ALL = 0, MONITOR_PRIMARY = -1, MONITOR_SECONDARY = -2 } MonitorChoice;

typedef struct {
    String   type;
    String   name;        // For other programs; empty for none. Has no spaces
    String   format;      // Empty: the widget's own default
    uint32_t interval_ms; // 0: the widget's own default
    int      monitor;     // MonitorChoice, or a number
    int      update;      // References to Lua functions; not above 0 if there is none
    int      on_click;
    int      on_scroll;
    String   panel;      // Opened by a left click; empty for none
    String   icon;       // Characters of the icon font, shown before the text
    String   label;      // For screen readers; empty: the widget's own if there is an icon
    uint32_t foreground; // 0: the color of the bar
    uint32_t background; // 0: none
    float    max_width;  // Of the text; longer text is shortened
    float    padding;    // Left and right of the text
    float    radius;     // Of the background's corners
} WidgetConfig;

typedef struct {
    WidgetConfig *items;
    size_t        count;
} WidgetList;

// A panel that a Lua function describes
typedef struct {
    String   name;
    int      build;       // Reference to the function
    float    width;       // 0: as wide as its content
    uint32_t interval_ms; // Between calls while it is open; 0: only after clicks

    const Palette *colors;
} PanelConfig;

typedef struct {
    PanelConfig *items;
    size_t       count;
} PanelList;

typedef struct {
    float left, top, right, bottom;
} Margin;

typedef struct {
    float      height;
    Margin     margin;  // Between the bar and the edges of the screen, and other windows
    float      padding; // Inside the bar, at both ends
    float      spacing;
    float      radius; // Of the corners of the bar
    bool       bottom; // At the bottom of the screen instead of the top
    bool       auto_hide;
    bool       reserve_space;
    bool       gpu;
    String     font_family;
    float      font_size;
    String     icon_font;
    Palette    colors;     // The names that the user gave to colors
    uint32_t   background; // 0xAARRGGBB
    uint32_t   foreground;
    uint32_t   hover; // Behind a widget that reacts to the mouse, while the pointer is on it
    WidgetList widgets[SIDE_COUNT];
    PanelList  panels;
    char       warning[256]; // Names unknown settings; empty if there are none
} Config;

// Applies the built-in defaults (examples/brim.lua), then `source` on top if it isn't empty.
// Text and lists are allocated from `arena`; Lua functions stay in `script`.
bool config_load(Config *config, Script *script, Arena *arena, String source, char *error, size_t cap);

#endif
