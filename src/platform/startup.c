#include "platform/startup.h"

#include <windows.h>

#include <wchar.h>

static const wchar_t RUN_KEY[]      = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
static const wchar_t APPROVED_KEY[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\StartupApproved\\Run";

StartupState startup_get(const wchar_t *name, const wchar_t *command) {
    wchar_t value[STARTUP_COMMAND_CAP];
    BYTE    approved[64] = {};
    DWORD   size         = sizeof(value);
    if (RegGetValueW(HKEY_CURRENT_USER, RUN_KEY, name, RRF_RT_REG_SZ, nullptr, value, &size) != ERROR_SUCCESS ||
        _wcsicmp(value, command) != 0) {
        return STARTUP_OFF;
    }
    size = sizeof(approved);
    // Windows' settings leave the entry alone and set the lowest bit here
    LSTATUS found = RegGetValueW(HKEY_CURRENT_USER, APPROVED_KEY, name, RRF_RT_REG_BINARY, nullptr, approved, &size);
    return found == ERROR_SUCCESS && (approved[0] & 1) != 0 ? STARTUP_BLOCKED : STARTUP_ON;
}

bool startup_set(const wchar_t *name, const wchar_t *command) {
    if (command == nullptr) {
        LSTATUS deleted = RegDeleteKeyValueW(HKEY_CURRENT_USER, RUN_KEY, name);
        return deleted == ERROR_SUCCESS || deleted == ERROR_FILE_NOT_FOUND;
    }
    DWORD size = (DWORD)((wcslen(command) + 1) * sizeof(wchar_t));
    return RegSetKeyValueW(HKEY_CURRENT_USER, RUN_KEY, name, REG_SZ, command, size) == ERROR_SUCCESS;
}

bool startup_command(const wchar_t *config_path, wchar_t command[static STARTUP_COMMAND_CAP]) {
    wchar_t program[STARTUP_COMMAND_CAP], config[STARTUP_COMMAND_CAP];
    DWORD   length = GetModuleFileNameW(nullptr, program, STARTUP_COMMAND_CAP);
    if (length == 0 || length >= STARTUP_COMMAND_CAP) {
        return false;
    }
    if (config_path == nullptr) {
        return swprintf(command, STARTUP_COMMAND_CAP, L"\"%ls\"", program) > 0;
    }
    // Windows starts it in another folder, so the path has to be complete
    length = GetFullPathNameW(config_path, STARTUP_COMMAND_CAP, config, nullptr);
    return length > 0 && length < STARTUP_COMMAND_CAP &&
           swprintf(command, STARTUP_COMMAND_CAP, L"\"%ls\" --config \"%ls\"", program, config) > 0;
}
