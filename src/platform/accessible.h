#ifndef BRIM_ACCESSIBLE_H
#define BRIM_ACCESSIBLE_H

#include "base/text.h"

#include <windows.h>

// Tells screen readers what a window shows, with UI Automation. Costs nothing until one asks.
// Everything happens on the thread of the window.

constexpr size_t ACCESSIBLE_MAX_PARTS = 256;

typedef enum {
    PART_TEXT,
    PART_BUTTON,
    PART_SLIDER,
    PART_SWITCH, // The next three are on or off
    PART_CHECK,
    PART_OPTION,   // One of several, of which one is on
    PART_CHOICE,   // Shows options while it is on
    PART_PROGRESS, // Has a level that the user cannot change
    PART_EDIT,     // Has a text of the user
} PartKind;

typedef struct {
    int      id; // Above 0; stays the same while the part does
    PartKind kind;
    bool     focused; // The one that keys go to
    bool     on;
    float    level; // 0 to 1
    String   value; // PART_EDIT. accessible_add copies it
    RECT     rect;  // In pixels of the client area
    RECT     area;  // The scrolled area it is in, which hides the rest of it. Empty: none
    char     name[320];
} AccessiblePart;

typedef struct {
    char           name[64]; // Of the window
    bool           toolbar;  // Otherwise a dialog
    size_t         count;
    AccessiblePart items[ACCESSIBLE_MAX_PARTS]; // In reading order
    char           values[8192];                // Of the parts
    size_t         used;
} AccessibleParts;

void accessible_add(AccessibleParts *parts, AccessiblePart part, String name); // Ignored if there are too many

void accessible_sort(AccessibleParts *parts); // By position, for parts that were not added in reading order

typedef void (*AccessibleList)(HWND window, AccessibleParts *parts); // Fills an empty list

typedef struct Accessible Accessible; // Of one window; nullptr until something asks

// Handles WM_GETOBJECT. What a screen reader does is posted to the window as `message`, with the id
// of the part as wParam and one of these, or the new level of a slider in thousandths, as lParam.
constexpr LPARAM ACCESSIBLE_USE   = -1;
constexpr LPARAM ACCESSIBLE_FOCUS = -2;
constexpr LPARAM ACCESSIBLE_WRITE = -3; // Into a PART_EDIT, what accessible_written returns
LRESULT accessible_answer(Accessible **accessible, AccessibleList list, UINT message, HWND window, WPARAM wparam,
                          LPARAM lparam);

// These accept nullptr
void   accessible_update(Accessible *accessible); // Call this after the window has changed
String accessible_written(const Accessible *accessible);
void   accessible_announce(Accessible *accessible, String text);
void   accessible_close(Accessible **accessible); // Before the window is destroyed

#endif
