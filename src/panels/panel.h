#ifndef BRIM_PANEL_H
#define BRIM_PANEL_H

#include "base/text.h"
#include "platform/audio.h"

// What a pop-up shows, as a list of items, and what clicks on them do. The app owns the window.

constexpr size_t PANEL_MAX_ITEMS = 64;
constexpr float  PANEL_PADDING   = 10;

typedef enum {
    PANEL_TEXT,
    PANEL_DIM,    // Less important text
    PANEL_ACCENT, // Text on a filled background
    PANEL_SLIDER,
} PanelRole;

typedef struct {
    float     x, y, width, height; // Meant for a font size of 13; the app scales them
    PanelRole role;
    int       action; // Handed to panel_click; 0: does not react to the mouse
    bool      icon;   // The text uses the icon font
    float     indent; // Above 0: the text starts this far from the left instead of being centered
    float     level;  // PANEL_SLIDER: 0 to 1
    char      text[64];
} PanelItem;

typedef struct {
    float     width, height;
    size_t    count;
    PanelItem items[PANEL_MAX_ITEMS];
} PanelView;

typedef struct Panel Panel;

// To add a panel: write its PanelType in a file of its own and list it in panel.c
typedef struct {
    char *name;
    // `window` gets `message` with `wparam` when the panel has to be built again. Optional.
    bool (*open)(Panel *panel, HWND window, UINT message, WPARAM wparam);
    void (*close)(Panel *panel); // Optional
    void (*build)(Panel *panel, PanelView *view);
    // `position` is where a slider was clicked, 0 to 1. Returns false to close the panel.
    bool (*click)(Panel *panel, int action, float position);
    void (*scroll)(Panel *panel, int steps); // Optional
} PanelType;

struct Panel {
    const PanelType *type;
    union {
        struct {
            int year, month;
        } calendar;
        Audio *audio;
        int    confirm; // The action that was clicked once
    } state;
};

extern const PanelType PANEL_CALENDAR;
extern const PanelType PANEL_POWER;
extern const PanelType PANEL_VOLUME;

const PanelType *panel_find(String name); // nullptr if there is none

bool panel_open(Panel *panel, const PanelType *type, HWND window, UINT message, WPARAM wparam);
void panel_close(Panel *panel);

void panel_build(Panel *panel, PanelView *view);
bool panel_click(Panel *panel, int action, float position); // False: close the panel
void panel_scroll(Panel *panel, int steps);

// For panels: adds an item, whose text is shortened to fit
void panel_add(PanelView *view, PanelItem item, String text);

#endif
