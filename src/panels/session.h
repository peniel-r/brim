#ifndef BRIM_SESSION_H
#define BRIM_SESSION_H

#include "base/edit.h"
#include "panels/panel.h"

// What the user has done in an open panel and must find again after it was built anew: the text they
// typed and how far they scrolled. All zeros is an empty one.

typedef struct {
    int      action; // Of the input
    Edit     edit;
    uint64_t given;     // Stands for the text that the panel last gave it
    bool     submitted; // The panel decides what comes next
    float    offset;    // For the app: how much of the text is hidden at the left
} SessionInput;

typedef struct {
    size_t       input_count, scroll_count;
    SessionInput inputs[PANEL_MAX_INPUTS];
    struct {
        int   id;
        float offset;
    } scrolls[PANEL_MAX_SCROLLS];
} PanelSession;

// Call it after panel_build. An input takes the text of the panel when that has changed or after
// Enter was pressed; otherwise it keeps what was typed.
void session_restore(PanelSession *session, PanelView *view);

SessionInput *session_input(PanelSession *session, int action); // nullptr if there is none

bool session_scroll(PanelSession *session, PanelView *view, size_t scroll, float distance); // Whether it moved
void session_reveal(PanelSession *session, PanelView *view, int action); // Scrolls until the item can be seen

#endif
