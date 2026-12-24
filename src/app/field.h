#ifndef BRIM_FIELD_H
#define BRIM_FIELD_H

#include "base/edit.h"

#include <windows.h>

// What the keyboard, the clipboard and input methods do to a text that is being edited in a window

typedef enum {
    FIELD_IGNORED, // The key means nothing here
    FIELD_USED,    // At most the caret or what is selected has changed
    FIELD_CHANGED,
} FieldResult;

// Call it when a text starts or stops getting the characters. Input methods are off otherwise.
void field_focus(HWND window, bool on);
void field_place(HWND window, RECT caret); // In pixels. Input methods and screen magnifiers follow it

FieldResult field_key(HWND window, Edit *edit, WPARAM key); // WM_KEYDOWN
FieldResult field_character(Edit *edit, wchar_t unit);      // WM_CHAR

#endif
