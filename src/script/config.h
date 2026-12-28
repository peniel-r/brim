#ifndef BRIM_CONFIG_H
#define BRIM_CONFIG_H

#include "platform/backdrop.h"
#include "platform/taskbar.h"
#include "platform/look.h"
#include "script/icons.h"
#include "script/script.h"
#include "script/table.h"

typedef enum { SIDE_LEFT, SIDE_CENTER, SIDE_RIGHT, SIDE_COUNT } Side;

// Of a widget. Above 0: the number of a monitor, as in \\.\DISPLAY2
typedef enum { MONITOR_ALL = 0, MONITOR_PRIMARY = -1, MONITOR_SECONDARY = -2 } MonitorChoice;

typedef enum {
    DISPLAY_TEXT,     // The icon, if one is set, and the text
    DISPLAY_TELLTALE, // Only an icon, which follows the status
    DISPLAY_EXTENDED, // That icon and more text
} Display;

typedef enum { SHOW_PINNED, SHOW_ALL, SHOW_NONE } TrayShow; // Which icons of the tray are on the bar

// One of the states that a widget tells apart, with the icon that shows it
typedef struct {
    char *name; // As in the setting `icons`
    char *icon; // As in WidgetConfig
    bool  alert;
} WidgetStatus;

typedef struct {
    const WidgetStatus *items;
    size_t              count;
} StatusList;

// A widget type that a script made with brim.widget
typedef struct {
    String     name, label, panel; // Empty for none
    StatusList statuses;
    uint32_t   interval_ms;
    bool       animated;
    int        update, on_click, on_scroll; // References to functions, as in WidgetConfig
    int        settings;                    // To the table with its own settings and their defaults
} OwnType;

typedef struct {
    OwnType *items;
    size_t   count;
} OwnTypeList;

typedef struct {
    String status;
    String icon;
    bool   for_all; // From the style of all widgets, so not every type knows the status
} StatusIcon;

// What a style changes while a widget has a status. Colors that are 0 stay as they are.
typedef struct {
    String   status;
    bool     for_all;
    uint32_t foreground, background, border;
} StatusLook;

typedef struct {
    String         type;
    const OwnType *own;    // nullptr if the type is one of ours
    String         name;   // For other programs; empty for none. Has no spaces
    String         format; // Empty: the widget's own default
    Display        display;
    bool           display_styled; // Not set for this widget itself, so types that cannot do it ignore it
    bool           clickable;      // Opens the panel that belongs to the type, unless `panel` names one
    uint32_t       interval_ms;    // 0: the widget's own default
    int            monitor;        // MonitorChoice, or a number
    int            update;         // References to Lua functions; not above 0 if there is none
    int            on_click;
    int            on_scroll;
    int            settings;  // To a table for `update`; not above 0 if there is none
    String         panel;     // Opened by a left click; empty for none
    String         icon;      // A name for icons_find or characters of the icon font, shown before the text
    String         image;     // A file with a picture, or MEDIA_COVER, instead of the icon. Empty for none
    String         label;     // For screen readers; empty: the widget's own if there is an icon
    String         icon_font; // Empty: the one of the bar
    uint32_t       alert;     // Instead of the foreground while the status needs attention

    StatusIcon *icons; // Instead of the type's own
    size_t      icon_count;
    StatusLook *looks;
    size_t      look_count;

    String provider; // Only for the type weather, like the next ones. Empty: the first one
    String location;
    bool   has_position, imperial;
    float  latitude, longitude;

    TrayShow show; // Only for the type systray

    uint32_t foreground; // 0: the color of the bar
    uint32_t background; // 0: none
    uint32_t border;     // 0: none
    float    border_width;
    float    max_width;                // Of the text; longer text is shortened
    float    image_size, image_radius; // The size is 0 unless it is set
    float    padding;                  // Left and right of the text
    float    radius;                   // Of the background's corners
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

// Colors that are 0 follow from those of the bar
typedef struct {
    uint32_t background, foreground, hover, border;
    uint32_t accent;  // Sliders, what is on and selected items
    uint32_t control; // Behind inputs and choices
    uint32_t focus;   // Around what the keyboard has selected
    float    border_width, radius;
} PanelLook;

typedef struct {
    String       theme;           // The one in use; empty for none
    char         overridden[128]; // Settings of that theme that the user's own file replaces; empty if there are none
    float        height;
    Margin       margin;  // Between the bar and the edges of the screen, and other windows
    float        padding; // Inside the bar, at both ends
    float        spacing;
    float        radius; // Of the corners of the bar
    BackdropKind backdrop;
    bool         bottom; // At the bottom of the screen instead of the top
    bool         auto_hide;
    bool         reserve_space;
    bool         gpu;
    TaskbarMode  taskbar; // What happens to the taskbar of Windows
    String       font_family;
    float        font_size;
    String       icon_font;
    IconSet      icons;      // Those that Brim uses itself
    Palette      colors;     // The names that the user gave to colors
    uint32_t     background; // 0xAARRGGBB
    uint32_t     foreground;
    uint32_t     hover;  // Behind a widget that reacts to the mouse, while the pointer is on it
    uint32_t     border; // 0: none
    float        border_width;
    PanelLook    panel;
    WidgetList   widgets[SIDE_COUNT];
    OwnTypeList  types;
    PanelList    panels;
    bool         settings_dropped; // Something in settings.toml no longer counts, so the file has to be written again
    char         warning[256];     // Names unknown settings and a missing font; empty if there are none
} Config;

typedef struct {
    String         source;   // The user's configuration; empty: only the defaults
    String         settings; // The content of settings.toml
    String         theme;    // Instead of the one that these two name; empty: none
    const wchar_t *themes;   // The folder with the user's themes, or nullptr
    WindowsLook    look;     // For themes that follow it
} ConfigInput;

// Applies the default look (themes/default.toml), the other defaults (examples/brim.lua), the theme, the user's
// configuration and what they changed in a panel, each on top of the last. Text and lists are allocated from `arena`;
// Lua functions stay in `script`.
bool config_load(Config *config, Script *script, Arena *arena, const ConfigInput *input, char *error, size_t cap);

#endif
