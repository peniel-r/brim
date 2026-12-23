#ifndef BRIM_PROCESS_H
#define BRIM_PROCESS_H

#include <stddef.h>
#include <stdint.h>

// What this process costs the computer. The benchmark reads it through `brim msg stats`.
typedef struct {
    size_t   private_bytes;
    size_t   working_set_bytes;
    uint64_t cpu_cycles; // Exact, unlike CPU time, which counts in steps of about 16 ms
} ProcessUsage;

ProcessUsage process_usage(void);

#endif
