#ifndef BRIM_WMSTACK_H
#define BRIM_WMSTACK_H

#include "base/text.h"

// Fills in `format` from WMStack's reply to `query`, for the monitor with the given device name:
//   {layout}  name of the layout
//   {zones}   one mark per zone: ● selected, ○ has windows, · empty, then the number of windows if above one
//   {title}   title of the visible window in the selected zone, if that is on this monitor
//   {mode}    "floating" or "fullscreen" if the focused window is, on the monitor with the selected zone
// Returns the length of the text, which is 0 if the reply cannot be used or lacks the monitor.
size_t wmstack_describe(String state, String monitor, String format, char *text, size_t cap);

// The number of the zone, from 1, whose mark is at a byte offset in that text, or 0 if there is none.
// The space on both sides of a mark counts too, which makes it easier to hit.
size_t wmstack_zone_at(String state, String monitor, String format, size_t offset);

// The request that selects a zone, including its line break. Without a monitor it means the one with
// the focused window, which WMStack understood from the start; older versions refuse other monitors.
String wmstack_select_request(Arena *arena, String monitor, size_t zone);

#endif
