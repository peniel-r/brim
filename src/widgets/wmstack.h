#ifndef BRIM_WMSTACK_H
#define BRIM_WMSTACK_H

#include "base/text.h"

// Fills in `format` from WMStack's reply to `query`, for the monitor that has the selected zone:
//   {layout}  name of the layout
//   {zones}   one mark per zone: ● selected, ○ has windows, · empty, then the number of windows if above one
//   {title}   title of the visible window in the selected zone
//   {mode}    "floating" or "fullscreen" if the focused window is
// Returns the length of the text, which is 0 if the reply cannot be used.
size_t wmstack_describe(String state, String format, char *text, size_t cap);

#endif
