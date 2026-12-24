#ifndef BRIM_INPUT_H
#define BRIM_INPUT_H

#include "app/state.h"
#include "panels/panel.h"

// What the mouse, the keyboard and screen readers do to the bars

Item *input_item_at(size_t bar, float x); // The widget that reacts to the mouse there, or nullptr
void  input_hover(size_t bar, Item *item);
void  input_mouse(size_t bar, float x, MouseInput input);
bool  input_key(size_t bar, WPARAM key); // False if it does nothing

void input_select(size_t bar, Item *item);    // By keyboard; nullptr for none
bool input_focus_bar(size_t bar, Item *item); // Gives it the keyboard, with `item` or the first widget selected
void input_leave_bar(void);

void input_list_widgets(HWND window, AccessibleParts *parts); // For accessible_answer
void input_obey(size_t bar, int id, LPARAM what);             // Handles WM_BRIM_ACCESS

// Opens a panel beside a widget, or in the middle of the bar without one
bool input_open_panel(size_t bar, const Item *item, const PanelSource *source, bool by_keyboard);

#endif
