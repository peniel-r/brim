#ifndef BRIM_WIDGET_H
#define BRIM_WIDGET_H

#include "platform/feed.h"
#include "script/config.h"

constexpr size_t WIDGET_TEXT_CAP = 256;
constexpr size_t MAX_MONITORS    = 8;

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

// To add a widget: write its WidgetType in a file of its own and list it in widget.c.
struct WidgetType {
    char    *name;
    uint32_t interval_ms;
    bool     per_monitor; // Has a text for every monitor instead of one for all
    // Checks the configuration and prepares the state. Optional.
    bool (*init)(Widget *widget, const WidgetHost *host, char *error, size_t cap);
    // Releases what init created. Optional; also called after a failed init.
    void (*destroy)(Widget *widget);
    // Writes UTF-8 text and returns its length. It must not block.
    size_t (*update)(Widget *widget, const WidgetContext *context, char *text, size_t cap);
    // The left button went down on the text, at a byte offset. Optional. It must not block.
    void (*click)(Widget *widget, const WidgetContext *context, size_t offset);
};

typedef struct {
    size_t length;
    char   data[WIDGET_TEXT_CAP];
} WidgetText;

struct Widget {
    const WidgetType   *type;
    const WidgetConfig *config;
    uint32_t            interval_ms;
    uint64_t            due_ms;
    WidgetText          texts[MAX_MONITORS]; // Only the first is used unless the type is per_monitor
    union {
        struct {
            uint64_t idle, total;
        } cpu;
        Feed *feed;
    } state;
};

extern const WidgetType WIDGET_CLOCK;
extern const WidgetType WIDGET_CPU;
extern const WidgetType WIDGET_LUA;
extern const WidgetType WIDGET_WMSTACK;

// The widget must stay at one address until widget_destroy, which is needed even if this fails
bool widget_init(Widget *widget, const WidgetConfig *config, const WidgetHost *host, char *error, size_t cap);
void widget_destroy(Widget *widget);
void widget_wake(Widget *widget); // Makes it due now

// The text for a monitor, given by its index, as an index into `texts`
static inline size_t widget_text_index(const Widget *widget, size_t monitor) {
    return widget->type->per_monitor ? monitor : 0;
}

// Updates the widget if it is due at `now_ms` (wall clock). Bit i of the result is set if texts[i]
// changed. `monitors` has the names of at most MAX_MONITORS monitors.
uint32_t widget_tick(Widget *widget, Script *script, const String *monitors, size_t count, uint64_t now_ms);

#endif
