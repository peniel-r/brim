#include "base/history.h"

void history_add(History *history, uint32_t step_ms, uint64_t now_ms, float value) {
    uint64_t passed = now_ms - history->last_ms;
    if (history->count > 0 && passed < step_ms / 2) {
        return;
    }
    if (passed > (uint64_t)step_ms * HISTORY_CAP) {
        history->count = 0;
    }
    history->values[history->next] = value;
    history->next                  = (history->next + 1) % HISTORY_CAP;
    history->count += history->count < HISTORY_CAP ? 1 : 0;
    history->step_ms = step_ms;
    history->last_ms = now_ms;
}

float history_at(const History *history, size_t index) {
    return history->values[(history->next + HISTORY_CAP - history->count + index) % HISTORY_CAP];
}

float history_highest(const History *history) {
    float highest = 0;
    for (size_t i = 0; i < history->count; i++) {
        float value = history_at(history, i);
        highest     = value > highest ? value : highest;
    }
    return highest;
}
