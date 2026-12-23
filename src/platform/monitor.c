#include "platform/monitor.h"

String monitor_name(HMONITOR monitor, char buffer[static MONITOR_NAME_CAP]) {
    MONITORINFOEXW info = { .cbSize = sizeof(info) };
    int            n    = 0;
    if (GetMonitorInfoW(monitor, (MONITORINFO *)&info)) {
        n = WideCharToMultiByte(CP_UTF8, 0, info.szDevice, -1, buffer, (int)MONITOR_NAME_CAP, nullptr, nullptr);
    }
    return str_view(buffer, n > 0 ? (size_t)n - 1 : 0);
}
