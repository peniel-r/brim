#ifndef BRIM_HISTORY_H
#define BRIM_HISTORY_H

#include <stddef.h>
#include <stdint.h>

// The latest values of something that is measured at an interval, for a graph

constexpr size_t HISTORY_CAP    = 60;
constexpr size_t HISTORY_SERIES = 2; // As many as a widget or a panel can have

typedef struct {
    float    values[HISTORY_CAP];
    size_t   next, count;
    uint32_t step_ms; // The time between two values
    uint64_t last_ms;
} History;

// Leaves out a value that comes much too early, and starts again after a pause longer than the graph
void  history_add(History *history, uint32_t step_ms, uint64_t now_ms, float value);
float history_at(const History *history, size_t index); // 0 is the oldest; `index` must be below `count`
float history_highest(const History *history);          // 0 without any

#endif
