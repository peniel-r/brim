#ifndef BRIM_EVENTS_H
#define BRIM_EVENTS_H

#include "ipc/ipc.h"
#include "widgets/widget.h"

// What subscribers are told, one line of JSON each. Only widgets with a name are reported.
// `scratch` is cleared afterwards. `to` is one subscriber, or nullptr for all.

void event_subscribed(Subscriber *to);
void event_reload(void);
void event_log(String line); // May be called while something else uses the scratch arena

// texts[index] of the widget, with the name of the monitor if it differs between them
void event_text(Arena **scratch, Subscriber *to, const Widget *widget, size_t index, String monitor);
void event_mouse(Arena **scratch, const Widget *widget, const MouseInput *input);

#endif
