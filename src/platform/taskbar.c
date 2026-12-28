#include "platform/taskbar.h"

#include <shellapi.h>

#include <wchar.h>

constexpr UINT    STATE_MASK    = ABS_AUTOHIDE | ABS_ALWAYSONTOP;
constexpr wchar_t SAVED_KEY[]   = L"Software\\Brim";
constexpr wchar_t SAVED_VALUE[] = L"TaskbarState";

static const wchar_t *const CLASSES[] = { L"Shell_TrayWnd", L"Shell_SecondaryTrayWnd" };

static struct {
    TaskbarMode   mode;
    bool          saved; // `original` is the user's setting
    UINT          original;
    HWINEVENTHOOK hook;
} g_taskbar;

UINT taskbar_state_for(UINT original, TaskbarMode mode) {
    original &= STATE_MASK;
    return mode == TASKBAR_SHOW ? original : original | ABS_AUTOHIDE;
}

static UINT read_state(void) {
    APPBARDATA data = { .cbSize = sizeof(data) };
    return (UINT)SHAppBarMessage(ABM_GETSTATE, &data) & STATE_MASK;
}

static void write_state(UINT state) {
    APPBARDATA data = { .cbSize = sizeof(data), .lParam = (LPARAM)state };
    SHAppBarMessage(ABM_SETSTATE, &data);
}

static DWORD shell_process(void) {
    DWORD shell = 0;
    GetWindowThreadProcessId(GetShellWindow(), &shell);
    return shell;
}

// Another bar may use the same classes, so only Explorer's windows count
static bool is_taskbar(HWND window, DWORD shell) {
    wchar_t name[32];
    DWORD   owner = 0;
    if (shell == 0 || GetClassNameW(window, name, 32) == 0) {
        return false;
    }
    GetWindowThreadProcessId(window, &owner);
    for (size_t i = 0; i < sizeof(CLASSES) / sizeof(CLASSES[0]); i++) {
        if (owner == shell && wcscmp(name, CLASSES[i]) == 0) {
            return true;
        }
    }
    return false;
}

static void show_taskbars(int command) {
    DWORD shell = shell_process();
    for (size_t i = 0; i < sizeof(CLASSES) / sizeof(CLASSES[0]); i++) {
        for (HWND window = nullptr; (window = FindWindowExW(nullptr, window, CLASSES[i], nullptr)) != nullptr;) {
            if (is_taskbar(window, shell)) {
                ShowWindow(window, command);
            }
        }
    }
}

// Explorer shows its taskbar again when the Windows key is pressed, a monitor is added and so on
static void CALLBACK shown(HWINEVENTHOOK, DWORD, HWND window, LONG object, LONG, DWORD, DWORD) {
    if (object == OBJID_WINDOW && window != nullptr && is_taskbar(window, shell_process())) {
        ShowWindow(window, SW_HIDE);
    }
}

static void unhook(void) {
    if (g_taskbar.hook != nullptr) {
        UnhookWinEvent(g_taskbar.hook);
        g_taskbar.hook = nullptr;
    }
}

static void remember(void) {
    DWORD saved = 0, size = sizeof(saved);
    if (g_taskbar.saved) {
        return;
    }
    // A value that is still there means the last Brim never gave the setting back
    if (RegGetValueW(HKEY_CURRENT_USER, SAVED_KEY, SAVED_VALUE, RRF_RT_REG_DWORD, nullptr, &saved, &size) ==
        ERROR_SUCCESS) {
        g_taskbar.original = saved & STATE_MASK;
    } else {
        g_taskbar.original = read_state();
        saved              = g_taskbar.original;
        RegSetKeyValueW(HKEY_CURRENT_USER, SAVED_KEY, SAVED_VALUE, REG_DWORD, &saved, sizeof(saved));
    }
    g_taskbar.saved = true;
}

static void forget(void) {
    write_state(g_taskbar.original);
    RegDeleteKeyValueW(HKEY_CURRENT_USER, SAVED_KEY, SAVED_VALUE);
    g_taskbar.saved = false;
}

void taskbar_apply(TaskbarMode mode) {
    g_taskbar.mode = mode;
    unhook();
    if (mode == TASKBAR_SHOW) {
        if (g_taskbar.saved) {
            show_taskbars(SW_SHOWNA);
            forget();
        }
        return;
    }
    remember();
    write_state(taskbar_state_for(g_taskbar.original, mode));
    if (mode == TASKBAR_HIDDEN) {
        show_taskbars(SW_HIDE);
        DWORD shell = shell_process();
        if (shell != 0) {
            g_taskbar.hook =
                SetWinEventHook(EVENT_OBJECT_SHOW, EVENT_OBJECT_SHOW, nullptr, shown, shell, 0, WINEVENT_OUTOFCONTEXT);
        }
    } else {
        show_taskbars(SW_SHOWNA);
    }
}

void taskbar_refresh(void) {
    if (g_taskbar.mode != TASKBAR_SHOW) {
        taskbar_apply(g_taskbar.mode);
    }
}
