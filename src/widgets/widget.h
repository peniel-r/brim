#ifndef BRIM_WIDGET_H
#define BRIM_WIDGET_H

#include "platform/feed.h"
#include "script/config.h"

constexpr size_t WIDGET_TEXT_CAP = 256;

typedef struct Widget     Widget;
typedef struct WidgetType WidgetType;

// Where a widget reports that it has something new before its interval is over: `window` gets
// `message` with the widget's address as wParam and passes it to widget_wake.
typedef struct {
    HWND window;
    UINT message;
} WidgetHost;

// To add a widget: write its WidgetType in a file of its own and list it in widget.c.
struct WidgetType {
    char    *name;
    uint32_t interval_ms;
    // Checks the configuration and prepares the state. Optional.
    bool (*init)(Widget *widget, const WidgetHost *host, char *error, size_t cap);
    // Releases what init created. Optional; also called after a failed init.
    void (*destroy)(Widget *widget);
    // Writes UTF-8 text and returns its length. It must not block.
    size_t (*update)(Widget *widget, Script *script, char *text, size_t cap);
};

struct Widget {
    const WidgetType   *type;
    const WidgetConfig *config;
    uint32_t            interval_ms;
    uint64_t            due_ms;
    size_t              length;
    char                text[WIDGET_TEXT_CAP];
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

// Updates the widget if it is due at `now_ms` (wall clock). True if its text changed.
bool widget_tick(Widget *widget, Script *script, uint64_t now_ms);

#endif
