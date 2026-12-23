#ifndef BRIM_WIDGET_H
#define BRIM_WIDGET_H

#include "script/config.h"

constexpr size_t WIDGET_TEXT_CAP = 256;

typedef struct Widget     Widget;
typedef struct WidgetType WidgetType;

// To add a widget: write its WidgetType in a file of its own and list it in widget.c.
struct WidgetType {
    char    *name;
    uint32_t interval_ms;
    // Checks the configuration and prepares the state. Optional.
    bool (*init)(Widget *widget, char *error, size_t cap);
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
    } state;
};

extern const WidgetType WIDGET_CLOCK;
extern const WidgetType WIDGET_CPU;
extern const WidgetType WIDGET_LUA;

bool widget_init(Widget *widget, const WidgetConfig *config, char *error, size_t cap);

// Updates the widget if it is due at `now_ms` (wall clock). True if its text changed.
bool widget_tick(Widget *widget, Script *script, uint64_t now_ms);

#endif
