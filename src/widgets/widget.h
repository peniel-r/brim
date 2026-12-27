#ifndef BRIM_WIDGET_H
#define BRIM_WIDGET_H

#include "base/history.h"
#include "platform/feed.h"
#include "platform/foreground.h"
#include "platform/media.h"
#include "platform/meter.h"
#include "platform/service.h"
#include "platform/tray_table.h"
#include "platform/weather.h"
#include "script/config.h"
#include "script/settings.h"
#include "widgets/format.h"

constexpr size_t WIDGET_TEXT_CAP = 256;
constexpr size_t IMAGE_NAME_CAP  = 512;
constexpr size_t MAX_BARS        = 8;

typedef struct Widget     Widget;
typedef struct WidgetType WidgetType;

// Where a widget reports that it has something new before its interval is over: `window` gets
// `message` with the widget's address as wParam and passes it to widget_wake.
typedef struct {
    HWND window;
    UINT message;
} WidgetHost;

typedef struct {
    Script *script;
    String  monitor; // Windows' name for it, such as \\.\DISPLAY1. Empty unless the type is per_monitor
} WidgetContext;

typedef enum { MOUSE_LEFT, MOUSE_RIGHT, MOUSE_MIDDLE, MOUSE_SCROLL } MouseAction;

typedef struct {
    MouseAction action;
    int         steps;  // MOUSE_SCROLL: notches of the wheel, above 0 when it was turned away from the user
    size_t      offset; // Byte offset in the widget's text, or SIZE_MAX beside it
    // Only for widgets with a strip
    size_t part;        // The icon; `count` is the arrow, and SIZE_MAX beside them
    POINT  at;          // On the screen, in its pixels
    bool   by_keyboard; // Or by a screen reader
} MouseInput;

// To add a widget: write its WidgetType in a file of its own and list it in widget.c.
struct WidgetType {
    char    *name;
    char    *label; // What a screen reader says in place of the icon. Optional
    uint32_t interval_ms;
    bool     per_monitor;  // Has a text for every monitor instead of one for all
    bool     always_shown; // Also without text, which hides other widgets
    bool     animated;     // Changes fade; for texts that change because something happened
    bool     names_status; // The extended text does not say what the icon shows, so a screen reader has to
    bool     needs_more;   // Shows nothing useful without settings of its own, so a panel has to ask for them
    char    *format;       // Used if the configuration has none. Optional
    char    *extended;     // The same for DISPLAY_EXTENDED; without it, `format` is used
    Display  display;      // Used if the configuration has none
    char    *panel;        // What `clickable` opens. Optional
    bool     opens;        // It opens without that too
    // For the other two displays; `update` chooses one. Without any, they show the `icon`. Optional.
    StatusList statuses;
    // The fields that `format` may contain; without any, the widget has to check it. Optional.
    FieldList fields;
    // Checks the configuration and prepares the state. Optional.
    bool (*init)(Widget *widget, const WidgetHost *host, char *error, size_t cap);
    // Releases what init created. Optional; also called after a failed init.
    void (*destroy)(Widget *widget);
    // Writes UTF-8 text and returns its length, and sets `status`. It must not block. Line breaks become spaces.
    size_t (*update)(Widget *widget, const WidgetContext *context, char *text, size_t cap);
    // Takes a text from another program. Optional.
    void (*set)(Widget *widget, String text);
    // Reacts to the mouse, or returns false to leave that to on_click and on_scroll. Optional.
    // It must not block.
    bool (*mouse)(Widget *widget, const WidgetContext *context, const MouseInput *input);
};

typedef struct {
    size_t length;
    char   data[WIDGET_TEXT_CAP];
} WidgetText;

struct Widget {
    const WidgetType   *type;
    WidgetType          own; // What `type` points to if a script made it
    const WidgetConfig *config;
    String              format;
    Display             display;
    uint32_t            interval_ms;
    uint64_t            due_ms;
    bool                was_set;                 // With widget_set
    size_t              status;                  // Which of the type's statuses `update` found last
    size_t              statuses[MAX_BARS];      // That of each of the `texts`
    History             history[HISTORY_SERIES]; // For the panel with the same name as the type
    WidgetText          texts[MAX_BARS];         // Only the first is used unless the type is per_monitor
    String              image;                   // Shown instead of the icon; empty for none. See widget_show_image
    bool                image_changed;           // For the app, which resets it
    char                image_data[IMAGE_NAME_CAP];
    TrayStrip          *strip;         // Icons to show instead of the text; nullptr for most types
    bool                strip_changed; // For the app, which resets it
    WidgetText          widest;        // Its width is kept free, so changing values move nothing. Often empty
    union {
        CpuMeter cpu;
        struct {
            Service     *service;
            NetworkMeter meter;
        } network;
        WidgetText given; // By another program
        Feed      *feed;
        Service   *service;
        struct {
            Weather      *source;
            WeatherReport report; // If it is known
            bool          known;
        } weather;
    } state;
};

extern const WidgetType WIDGET_CLOCK;
extern const WidgetType WIDGET_BATTERY;
extern const WidgetType WIDGET_BUTTON;
extern const WidgetType WIDGET_CPU;
extern const WidgetType WIDGET_KEYBOARD;
extern const WidgetType WIDGET_LUA;
extern const WidgetType WIDGET_MEDIA;
extern const WidgetType WIDGET_MEMORY;
extern const WidgetType WIDGET_NETWORK;
extern const WidgetType WIDGET_NOTIFICATIONS;
extern const WidgetType WIDGET_SYSTRAY;
extern const WidgetType WIDGET_TEXT;
extern const WidgetType WIDGET_TITLE;
extern const WidgetType WIDGET_VOLUME;
extern const WidgetType WIDGET_WEATHER;
extern const WidgetType WIDGET_WMSTACK;

// For the type systray, and its tests: fills the strip and returns whether it has changed
bool   systray_choose(const TrayIcon *icons, size_t count, TrayShow show, TrayStrip *strip);
size_t systray_names(const TrayStrip *strip, char *text, size_t cap); // What it says as a text. Returns the length

size_t widget_list(SettingsWidget *list, size_t max); // All types, for brim.settings

// The widget must stay at one address until widget_destroy, which is needed even if this fails
bool widget_init(Widget *widget, const WidgetConfig *config, const WidgetHost *host, char *error, size_t cap);
void widget_destroy(Widget *widget);
void widget_wake(Widget *widget); // Makes it due now

// For `update`: sets `widest` from the format. `state` is what format_write gets.
void widget_reserve(Widget *widget, void *state);

// For `update`: what to show instead of the icon. Empty: the icon. A name that is too long counts as empty.
void widget_show_image(Widget *widget, String image);

// For `update`: adds a measured value to `history`
void widget_record(Widget *widget, size_t series, float value);

// Whether its icon follows the status
static inline bool widget_shows_status(const Widget *widget) {
    return widget->display != DISPLAY_TEXT && widget->type->statuses.count > 0;
}

String widget_icon(const Widget *widget, size_t status);   // The one to show; empty for none
bool   widget_alerts(const Widget *widget, size_t status); // Whether it shows that this needs attention

// What a style changes for a status, or nullptr. Also applies to widgets that show no icon for it.
const StatusLook *widget_look(const Widget *widget, size_t status);

const WeatherReport *widget_weather(const Widget *widget); // nullptr unless it is of that type and knows it

bool widget_set(Widget *widget, String text); // Makes it due. False if it does not take a text

// Gives a text that was set to the widget of the same name after a reload
void widget_inherit(Widget *widget, const Widget *previous);

const char *widget_button_name(MouseAction action);

String widget_panel(const Widget *widget); // What a left click opens; empty for none

bool widget_reacts(const Widget *widget); // To the mouse

// Writes what a screen reader says for texts[index] and returns the length
size_t widget_describe(const Widget *widget, size_t index, char *text, size_t cap);

// Handles mouse input and makes the widget due. If a Lua function fails, writes a message to `error`.
void widget_mouse(Widget *widget, const WidgetContext *context, const MouseInput *input, char *error, size_t cap);

// The text for a monitor, given by its index, as an index into `texts`
static inline size_t widget_text_index(const Widget *widget, size_t monitor) {
    return widget->type->per_monitor ? monitor : 0;
}

// Updates the widget if it is due at `now_ms` (wall clock). Bit i of the result is set if texts[i]
// changed. `monitors` has the names of at most MAX_BARS monitors.
uint32_t widget_tick(Widget *widget, Script *script, const String *monitors, size_t count, uint64_t now_ms);

#endif
