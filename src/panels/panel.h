#ifndef BRIM_PANEL_H
#define BRIM_PANEL_H

#include "base/history.h"
#include "base/text.h"
#include "platform/meter.h"
#include "platform/service.h"
#include "platform/weather.h"
#include "script/config.h"

// What a pop-up shows, as a list of items, and what clicks on them do. The app owns the window.

constexpr size_t PANEL_MAX_ITEMS = 128;
constexpr float  PANEL_PADDING   = 10;

typedef enum {
    PANEL_TEXT,
    PANEL_DIM,       // Less important text
    PANEL_ACCENT,    // Text on a filled background
    PANEL_ON_ACCENT, // Text that lies on such an item
    PANEL_SLIDER,
    PANEL_GRAPH, // Needs a label
} PanelRole;

typedef struct {
    float          x, y, width, height; // Meant for a font size of 13; the app scales them
    PanelRole      role;
    int            action;                 // Handed to panel_click; 0: does not react to the mouse
    bool           icon;                   // The text uses the icon font
    float          indent;                 // Above 0: the text starts this far from the left instead of being centered
    float          level;                  // PANEL_SLIDER: 0 to 1. PANEL_GRAPH: the value at the top
    const History *graph;                  // PANEL_GRAPH: lives as long as the panel is open
    uint32_t       foreground, background; // 0: as the role says
    char           text[128];
    char           label[64]; // For screen readers, instead of the text; needed where an icon or a slider says it all
} PanelItem;

typedef struct {
    float     width, height;
    size_t    count;
    PanelItem items[PANEL_MAX_ITEMS];
} PanelView;

typedef struct Panel     Panel;
typedef struct PanelType PanelType;

typedef float (*MeasureText)(String text, bool icon); // Its width, in the same units as an item

typedef struct {
    // Gets `message` with `wparam` when the panel has to be built again
    HWND   window;
    UINT   message;
    WPARAM wparam;
    // Only for panels described in Lua
    Script     *script;
    MeasureText measure;
    // HISTORY_SERIES of them, which a widget has measured before the panel opened, or nullptr
    const History       *history;
    const WeatherReport *weather; // The latest one of a widget, or nullptr
} PanelHost;

// Where a panel comes from
typedef struct {
    const PanelType   *type;
    const PanelConfig *config; // nullptr unless it is described in Lua
} PanelSource;

// To add a panel: write its PanelType in a file of its own and list it in panel.c
struct PanelType {
    char *name;
    bool (*open)(Panel *panel, const PanelHost *host); // Optional
    void (*close)(Panel *panel);                       // Optional
    void (*build)(Panel *panel, PanelView *view);
    // `position` is where a slider was clicked, 0 to 1. Returns false to close the panel.
    bool (*click)(Panel *panel, int action, float position);
    void (*scroll)(Panel *panel, int steps); // Optional
    void (*tick)(Panel *panel);              // At every interval, before it is built again. Optional
};

struct Panel {
    const PanelType   *type;
    const PanelConfig *config;
    uint32_t           interval_ms; // How often it is built again without a click; 0: never
    union {
        struct {
            int year, month;
        } calendar;
        Service         *service;
        struct LuaPanel *lua;
        int              confirm; // The action that was clicked once
        struct {
            History history[HISTORY_SERIES];
            union {
                CpuMeter     cpu;
                NetworkMeter network;
            } meter;
        } usage;
        struct {
            bool          known;
            WeatherReport report;
        } weather;
    } state;
};

extern const PanelType PANEL_BATTERY;
extern const PanelType PANEL_CALENDAR;
extern const PanelType PANEL_CPU;
extern const PanelType PANEL_LUA;
extern const PanelType PANEL_MEMORY;
extern const PanelType PANEL_NETWORK;
extern const PanelType PANEL_POWER;
extern const PanelType PANEL_VOLUME;
extern const PanelType PANEL_WEATHER;

// Looks among the user's `own` panels first. False if there is none with this name.
bool panel_find(const PanelList *own, String name, PanelSource *source);

bool panel_open(Panel *panel, const PanelSource *source, const PanelHost *host);
void panel_close(Panel *panel);

void panel_build(Panel *panel, PanelView *view);
bool panel_click(Panel *panel, int action, float position); // False: close the panel
void panel_scroll(Panel *panel, int steps);
void panel_tick(Panel *panel); // Call it every `interval_ms`

// For the keyboard: where to go from the item with `action`, among those that have one
typedef enum { PANEL_NEXT, PANEL_PREVIOUS, PANEL_LEFT, PANEL_RIGHT, PANEL_UP, PANEL_DOWN } PanelMove;
int              panel_move(const PanelView *view, int action, PanelMove move);
const PanelItem *panel_item(const PanelView *view, int action); // nullptr if there is none

// What a screen reader says for an item, with the texts that lie on it. False for decoration and for
// what is said with another item.
bool panel_describe(const PanelView *view, size_t index, char *text, size_t cap);

void panel_label(PanelItem *item, String label);

// For panels: adds an item, whose text is shortened to fit
void panel_add(PanelView *view, PanelItem item, String text);

#endif
