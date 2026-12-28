#ifndef BRIM_TASKBAR_H
#define BRIM_TASKBAR_H

#include <windows.h>

// Hides the taskbar of Windows, so a bar of ours can take its place.

typedef enum {
    TASKBAR_SHOW,      // As the user has set it
    TASKBAR_AUTO_HIDE, // The setting of Windows: it slides away and reserves no space. The pointer brings it back.
    TASKBAR_HIDDEN,    // Also invisible; Windows does not support that, so it is hidden again whenever it shows
} TaskbarMode;

// What `ABM_SETSTATE` should be told when the user's setting was `original`. Pure, so it can be tested.
UINT taskbar_state_for(UINT original, TaskbarMode mode);

// Applies `mode`; TASKBAR_SHOW gives back what was there. The user's setting is kept in the registry meanwhile, so the
// next start can restore it if Brim was killed. Call on the thread that runs the messages: it needs them for its hook.
void taskbar_apply(TaskbarMode mode);

// For when Explorer has started again, which has forgotten all of it
void taskbar_refresh(void);

#endif
