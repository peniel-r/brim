#ifndef BRIM_BATTERY_H
#define BRIM_BATTERY_H

#include "base/text.h"

#include <windows.h>

// Fills in `format`. Returns the length of the text, which is 0 without a battery.
size_t battery_describe(const SYSTEM_POWER_STATUS *status, String format, char *text, size_t cap);

// Which of the widget's statuses this is
typedef enum { BATTERY_EMPTY, BATTERY_LOW, BATTERY_HALF, BATTERY_HIGH, BATTERY_FULL, BATTERY_CHARGING } BatteryStatus;
BatteryStatus battery_status(const SYSTEM_POWER_STATUS *status);

#endif
