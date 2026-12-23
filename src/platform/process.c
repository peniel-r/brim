#include "platform/process.h"

#include <windows.h>

#include <psapi.h>

ProcessUsage process_usage(void) {
    ProcessUsage               usage  = {};
    PROCESS_MEMORY_COUNTERS_EX memory = { .cb = sizeof(memory) };
    if (GetProcessMemoryInfo(GetCurrentProcess(), (PROCESS_MEMORY_COUNTERS *)&memory, sizeof(memory))) {
        usage.private_bytes     = memory.PrivateUsage;
        usage.working_set_bytes = memory.WorkingSetSize;
    }
    QueryProcessCycleTime(GetCurrentProcess(), &usage.cpu_cycles);
    return usage;
}
