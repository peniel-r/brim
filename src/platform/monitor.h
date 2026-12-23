#ifndef BRIM_MONITOR_H
#define BRIM_MONITOR_H

#include "base/text.h"

#include <windows.h>

constexpr size_t MONITOR_NAME_CAP = 96; // Windows allows 31 UTF-16 units, each at most 3 bytes in UTF-8

// Windows' name for the monitor, such as \\.\DISPLAY1, written to `buffer`. No text on failure.
String monitor_name(HMONITOR monitor, char buffer[static MONITOR_NAME_CAP]);

#endif
