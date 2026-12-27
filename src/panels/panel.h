#ifndef BRIM_PANEL_H
#define BRIM_PANEL_H

#include "base/history.h"
#include "base/text.h"
#include "platform/meter.h"
#include "platform/service.h"
#include "platform/tray_table.h"
#include "platform/weather.h"
#include "script/config.h"

// What a pop-up shows, as a list of items, and what clicks on them do. The app owns the window.

constexpr size_t PANEL_MAX_ITEMS   = 256;
constexpr size_t PANEL_MAX_SCROLLS = 8;
constexpr size_t PANEL_MAX_INPUTS  = 16;
constexpr float  PANEL_PADDING     = 10;

typedef enum {
    PANEL_TEXT,
    PANEL_DIM,       // Less important text
    PANEL_ACCENT,    // Text on a filled background
    PANEL_ON_ACCENT, // Text that lies on such an item
    PANEL_SLIDER,
    PANEL_GRAPH, // Needs a label
    PANEL_PROGRESS,
    PANEL_INPUT,  // The text is what it shows while it is empty
    PANEL_SWITCH, // This and the next one only react; what the user sees lies on them
    PANEL_CHECK,
    PANEL_KNOB,   // The picture of a switch
    PANEL_TICK,   // and of a check box
    PANEL_CHOICE, // Shows its options while it is on
    PANEL_OPTION,
    PANEL_PICTURE, // Of a file. `on`: lies on an accent
} PanelRole;

typedef struct {
    float          x, y, width, height; // Meant for a font size of 13; the app scales them
    PanelRole      role;
    int            action; // Handed to panel_click; 0: does not react to the mouse
    bool           icon;   // The text is a name for icons_find, or uses the icon font
    float          indent; // Above 0: the text starts this far from the left instead of being centered
    bool           on;
    bool           submits;                // PANEL_INPUT: Enter does something
    int            owner;                  // PANEL_OPTION: the action of its choice
    size_t         clip;                   // Above 0: it is in view->scrolls[clip - 1]
    String         value;                  // PANEL_INPUT: lives until the panel is built again
    String         image;                  // PANEL_PICTURE: its name, as in app/pictures.h. Lives as long
    float          image_radius;           // PANEL_PICTURE: of its corners
    float          level;                  // PANEL_SLIDER, PANEL_PROGRESS: 0 to 1. PANEL_GRAPH: the value at the top
    const History *graph;                  // PANEL_GRAPH: lives as long as the panel is open
    uint32_t       foreground, background; // 0: as the role says
    char           text[128];
    char           label[64]; // For screen readers, instead of the text; needed where an icon or a slider says it all
} PanelItem;

// An area whose content may be higher than itself
typedef struct {
    int   id; // Above 0; stays the same when the panel is built again
    float x, y, width, height;
    float content; // The height of what is in it
    float offset;  // How far it is scrolled. The items are where that puts them
} PanelScroll;

typedef struct {
    float       width, height;
    size_t      count, scroll_count;
    PanelItem   items[PANEL_MAX_ITEMS];
    PanelScroll scrolls[PANEL_MAX_SCROLLS];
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
    const TrayStrip     *strip;   // What is on the bar, so the panel leaves it out, or nullptr. Stays until it closes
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
    bool (*menu)(Panel *panel, int action,
                 bool middle); // A right click, the key for menus, or a middle click. Optional
    // For a PANEL_INPUT: the user has changed the text or, if `done`, pressed Enter. Optional
    bool (*edit)(Panel *panel, int action, String text, bool done);
    void (*scroll)(Panel *panel, int steps); // Optional
    void (*tick)(Panel *panel);              // At every interval, before it is built again. Optional
};

struct Panel {
    const PanelType   *type;
    const PanelConfig *config;
    POINT              at;          // Where on the screen the last click was, in its pixels
    bool               by_keyboard; // or the item, if this is true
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
        struct {
            Service         *service;
            const TrayStrip *strip;
        } tray;
    } state;
};

extern const PanelType PANEL_BATTERY;
extern const PanelType PANEL_CALENDAR;
extern const PanelType PANEL_CPU;
extern const PanelType PANEL_LUA;
extern const PanelType PANEL_MEMORY;
extern const PanelType PANEL_NETWORK;
extern const PanelType PANEL_POWER;
extern const PanelType PANEL_SYSTRAY;
extern const PanelType PANEL_VOLUME;
extern const PanelType PANEL_WEATHER;

// Looks among the user's `own` panels first. False if there is none with this name.
bool panel_find(const PanelList *own, String name, PanelSource *source);

bool panel_open(Panel *panel, const PanelSource *source, const PanelHost *host);
void panel_close(Panel *panel);

void panel_build(Panel *panel, PanelView *view);
bool panel_click(Panel *panel, int action, float position);        // False: close the panel
bool panel_menu(Panel *panel, int action, bool middle);            // The same
bool panel_edit(Panel *panel, int action, String text, bool done); // The same
void panel_scroll(Panel *panel, int steps);
void panel_tick(Panel *panel); // Call it every `interval_ms`

// For the keyboard: where to go from the item with `action`, among those that have one
typedef enum { PANEL_NEXT, PANEL_PREVIOUS, PANEL_LEFT, PANEL_RIGHT, PANEL_UP, PANEL_DOWN } PanelMove;
int              panel_move(const PanelView *view, int action, PanelMove move);
const PanelItem *panel_item(const PanelView *view, int action); // nullptr if there is none

// The middle of an item, wherever its area is scrolled to
typedef struct {
    float x, y;
} PanelPlace;
PanelPlace panel_place(const PanelView *view, const PanelItem *item);
// For a selected item that has gone: the one that is now nearest to its place, or nullptr
const PanelItem *panel_nearest(const PanelView *view, PanelPlace place);

// Whether any of it can be seen where its area is scrolled to
bool panel_visible(const PanelView *view, const PanelItem *item);
// Moves the items in an area, as far as its content goes. Returns whether they have moved.
bool panel_scroll_to(PanelView *view, size_t scroll, float offset);

// What a screen reader says for an item, with the texts that lie on it. False for decoration and for
// what is said with another item.
bool panel_describe(const PanelView *view, size_t index, char *text, size_t cap);

void panel_label(PanelItem *item, String label);

// For the panel systray, and its tests: a row for each icon that is not in the strip, with its `id` as the action
void systray_rows(PanelView *view, const TrayIcon *icons, size_t count, const TrayStrip *strip);

// For panels: adds an item, whose text is shortened to fit
void panel_add(PanelView *view, PanelItem item, String text);

#endif
