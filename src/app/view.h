#ifndef BRIM_VIEW_H
#define BRIM_VIEW_H

#include "app/state.h"

// The windows of the bars with the renderer, and the message that can take the place of the widgets

void view_check_icons(
    Config *config);    // Uses those of Windows if the font or the files of others are missing, and warns
bool view_create(void); // For the active profile
void view_destroy(void);
void view_apply_style(void); // Again, after the configuration or the colors of Windows have changed

size_t view_find_bar(HWND window); // Or NO_BAR
void   view_reveal(Bar *bar);
void   view_hide_bars(void); // Handles TIMER_HIDE

void view_notice(const char *notice); // Shows a message on the bars for a while. An empty one ends that

#endif
