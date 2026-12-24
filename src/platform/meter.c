#include "platform/meter.h"

#include <stdio.h>

constexpr uint64_t SHORTEST_MS = 500; // Between two readings, or the rate would jump

constexpr BYTE CHARGING = 8;
constexpr BYTE MISSING  = 128;
constexpr BYTE UNKNOWN  = 255; // For every member

static uint64_t ticks(FILETIME t) {
    return ((uint64_t)t.dwHighDateTime << 32) | t.dwLowDateTime;
}

bool cpu_measure(CpuMeter *meter, unsigned *percent) {
    FILETIME idle, kernel, user;
    if (!GetSystemTimes(&idle, &kernel, &user)) {
        return false;
    }
    uint64_t now_idle = ticks(idle), now_total = ticks(kernel) + ticks(user); // Kernel time includes idle time
    uint64_t d_idle = now_idle - meter->idle, d_total = now_total - meter->total;
    *meter   = (CpuMeter){ now_idle, now_total };
    *percent = d_total > 0 && d_idle <= d_total ? (unsigned)((d_total - d_idle) * 100 / d_total) : 0;
    return true;
}

bool network_measure(NetworkMeter *meter, uint64_t now_ms) {
    NetworkState now;
    if (!network_get(&now)) {
        *meter = (NetworkMeter){};
        return false;
    }
    const NetworkState *last    = &meter->last;
    uint64_t            elapsed = now_ms - meter->last_ms;
    bool                same    = now.index == last->index && now.received >= last->received && now.sent >= last->sent;
    if (!same || elapsed >= SHORTEST_MS) {
        meter->down    = same ? (double)(now.received - last->received) * 1000 / (double)elapsed : 0;
        meter->up      = same ? (double)(now.sent - last->sent) * 1000 / (double)elapsed : 0;
        meter->last    = now;
        meter->last_ms = now_ms;
    }
    meter->last.limited = now.limited; // This may change at any time
    return true;
}

size_t rate_text(double bytes, char *text, size_t cap) {
    static const char *const UNITS[] = { "B/s", "KB/s", "MB/s", "GB/s" };
    size_t                   unit    = 0;
    while (bytes >= 1000 && unit + 1 < sizeof(UNITS) / sizeof(UNITS[0])) {
        bytes /= 1024;
        unit++;
    }
    int written = snprintf(text, cap, unit > 1 ? "%.1f %s" : "%.0f %s", bytes, UNITS[unit]);
    return written < 0 ? 0 : (size_t)written < cap ? (size_t)written : cap - 1;
}

bool battery_present(const SYSTEM_POWER_STATUS *status) {
    return status->BatteryFlag != UNKNOWN && (status->BatteryFlag & MISSING) == 0 &&
           status->BatteryLifePercent != UNKNOWN;
}

bool battery_charges(const SYSTEM_POWER_STATUS *status) {
    return (status->BatteryFlag & CHARGING) != 0;
}

char *battery_state(const SYSTEM_POWER_STATUS *status) {
    return battery_charges(status) ? "charging" : status->ACLineStatus == 1 ? "plugged in" : "on battery";
}
