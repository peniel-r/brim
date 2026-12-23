#include "platform/power.h"

#include <windows.h>

#include <powrprof.h>

static void allow_shutdown(void) {
    HANDLE           token  = nullptr;
    TOKEN_PRIVILEGES wanted = { .PrivilegeCount = 1, .Privileges = { { .Attributes = SE_PRIVILEGE_ENABLED } } };
    if (OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES, &token)) {
        if (LookupPrivilegeValueW(nullptr, SE_SHUTDOWN_NAME, &wanted.Privileges[0].Luid)) {
            AdjustTokenPrivileges(token, FALSE, &wanted, 0, nullptr, nullptr);
        }
        CloseHandle(token);
    }
}

static DWORD WINAPI sleep_now(void *) {
    SetSuspendState(FALSE, FALSE, FALSE); // Returns after the computer has woken up
    return 0;
}

void power_run(PowerAction action) {
    constexpr DWORD REASON = SHTDN_REASON_MAJOR_OTHER | SHTDN_REASON_FLAG_PLANNED;
    if (action == POWER_LOCK) {
        LockWorkStation();
        return;
    }
    allow_shutdown();
    if (action == POWER_SLEEP) {
        HANDLE thread = CreateThread(nullptr, 0, sleep_now, nullptr, 0, nullptr);
        if (thread != nullptr) {
            CloseHandle(thread);
        }
    } else if (action == POWER_SIGN_OUT) {
        ExitWindowsEx(EWX_LOGOFF, REASON);
    } else if (action == POWER_RESTART) {
        ExitWindowsEx(EWX_REBOOT, REASON);
    } else {
        ExitWindowsEx(EWX_POWEROFF | EWX_HYBRID_SHUTDOWN, REASON);
    }
}
