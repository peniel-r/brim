#ifndef BRIM_METER_H
#define BRIM_METER_H

#include "platform/network.h"

#include <stddef.h>

// What the widgets and the panels both measure. A meter starts zeroed and belongs to one of them.

typedef struct {
    uint64_t idle, total;
} CpuMeter;

// Sets the processor use since the last call in percent; the first time, since Windows started
bool cpu_measure(CpuMeter *meter, unsigned *percent);

typedef struct {
    NetworkState last;
    uint64_t     last_ms;
    double       down, up; // Bytes per second
} NetworkMeter;

bool network_measure(NetworkMeter *meter, uint64_t now_ms); // False when offline

size_t rate_text(double bytes, char *text, size_t cap); // Such as "23 KB/s". Returns the length

bool  battery_present(const SYSTEM_POWER_STATUS *status);
bool  battery_charges(const SYSTEM_POWER_STATUS *status);
char *battery_state(const SYSTEM_POWER_STATUS *status); // In words

#endif
