#ifndef BRIM_LAUNCH_H
#define BRIM_LAUNCH_H

#include "base/text.h"

// Opens a program, document or address, as the Run dialog does, from a thread of its own so that the
// caller never waits. Windows tells the user if that fails. False if the text is too long.
bool launch(String target, String arguments);

#endif
