#ifndef BRIM_INPUT_H
#define BRIM_INPUT_H

#include "app/state.h"
#include "panels/panel.h"

// What the mouse, the keyboard and screen readers do to the bars

Item *input_item_at(size_t bar, float x);       // The widget that reacts to the mouse there, or nullptr
void  input_hover(size_t bar, LPARAM position); // For WM_MOUSEMOVE
void  input_leave(void);                        // The pointer is on none
void  input_mouse(size_t bar, float x, MouseInput input);
// A button. Widgets act when it goes down, but the parts of a strip when it comes up on the same one: the menu that a
// program opens would take the release for a choice.
void input_press(size_t bar, float x, MouseAction action);
void input_release(size_t bar, float x, MouseAction action);
bool input_key(size_t bar, WPARAM key); // False if it does nothing

void input_select(size_t bar, Item *item);    // By keyboard; nullptr for none
bool input_focus_bar(size_t bar, Item *item); // Gives it the keyboard, with `item` or the first widget selected
void input_leave_bar(void);

void input_list_widgets(HWND window, AccessibleParts *parts); // For accessible_answer
void input_obey(size_t bar, int id, LPARAM what);             // Handles WM_BRIM_ACCESS

// Opens a panel beside a widget, or in the middle of the bar without one
bool        input_open_panel(size_t bar, const Item *item, const PanelSource *source, bool by_keyboard);
const Item *input_opener(size_t bar, String panel); // The visible widget there that opens this panel, or nullptr

// Around a reload that the open panel has caused, so it stays open. See popup_detach.
typedef struct {
    char     name[128]; // Of the panel; empty for none
    HMONITOR monitor;
    int      center_x;
} HeldPanel;
void input_hold_panel(HeldPanel *held);
void input_restore_panel(const HeldPanel *held);

#endif
