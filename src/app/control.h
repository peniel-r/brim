#ifndef BRIM_CONTROL_H
#define BRIM_CONTROL_H

#include "app/style.h"
#include "panels/session.h"

// Draws the items of a panel

constexpr float CONTROL_KNOB = 14; // The width of a slider's knob, in the panel's units

typedef struct {
    Surface     *surface;
    const Style *style;
    float        scale; // From the panel's units to device-independent pixels
} ControlCanvas;

typedef struct {
    bool                selected;    // By the pointer or the keyboard
    bool                by_keyboard; // Then it was the keyboard
    const SessionInput *input;       // For a PANEL_INPUT
    bool                typing;      // It gets the characters
    bool                caret;       // Not in the dark half of its blinking
} ControlState;

void control_draw(const ControlCanvas *canvas, const PanelItem *item, const Text *text, ControlState state);
void control_draw_position(const ControlCanvas *canvas, const PanelScroll *area); // How far it is scrolled

// For a PANEL_INPUT, in device-independent pixels. `text` is what is typed.
void   control_show_caret(const PanelItem *item, float scale, const Text *text, SessionInput *input);
float  control_caret_x(const PanelItem *item, float scale, const Text *text, const SessionInput *input);
size_t control_caret_at(const PanelItem *item, float scale, const Text *text, const SessionInput *input, float x);

#endif
