#include "platform/startup.h"
#include "test.h"

#include <windows.h>

#include <wchar.h>

// Uses a key of its own in place of the user's registry
static void test_entries(void) {
    static const wchar_t NAME[] = L"Brim", COMMAND[] = L"\"C:\\a b\\brim.exe\"";
    static const wchar_t APPROVED[]  = L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\StartupApproved\\Run";
    BYTE                 enabled[12] = { 2 }, disabled[12] = { 3 };
    CHECK(startup_get(NAME, COMMAND) == STARTUP_OFF);
    CHECK(startup_set(NAME, nullptr)); // Nothing to remove
    CHECK(startup_set(NAME, COMMAND) && startup_get(NAME, COMMAND) == STARTUP_ON);
    CHECK(startup_get(NAME, L"\"C:\\other\\brim.exe\"") == STARTUP_OFF);
    CHECK(RegSetKeyValueW(HKEY_CURRENT_USER, APPROVED, NAME, REG_BINARY, disabled, sizeof(disabled)) == ERROR_SUCCESS);
    CHECK(startup_get(NAME, COMMAND) == STARTUP_BLOCKED);
    CHECK(startup_set(NAME, COMMAND) && startup_get(NAME, COMMAND) == STARTUP_BLOCKED); // The user's choice stays
    CHECK(RegSetKeyValueW(HKEY_CURRENT_USER, APPROVED, NAME, REG_BINARY, enabled, sizeof(enabled)) == ERROR_SUCCESS);
    CHECK(startup_get(NAME, COMMAND) == STARTUP_ON);
    CHECK(startup_set(NAME, nullptr) && startup_get(NAME, COMMAND) == STARTUP_OFF);

    wchar_t long_value[600]; // What others wrote there may have any length
    wmemset(long_value, L'x', 599);
    long_value[599] = L'\0';
    CHECK(startup_set(NAME, long_value) && startup_get(NAME, COMMAND) == STARTUP_OFF);
}

void test_startup(void) {
    wchar_t command[STARTUP_COMMAND_CAP], path[400], key_name[64];
    CHECK(startup_command(nullptr, command) && command[0] == L'"' && wcsstr(command, L"tests.exe\"") != nullptr);
    CHECK(startup_command(L"some\\brim.lua", command) && wcsstr(command, L" --config \"") != nullptr);
    CHECK(wcsstr(command, L":\\") != nullptr && wcsstr(command, L"\\some\\brim.lua\"") != nullptr);
    wmemset(path, L'x', 399);
    path[399] = L'\0';
    CHECK(!startup_command(path, command));

    HKEY key = nullptr;
    swprintf(key_name, 64, L"Software\\BrimTest-%lu", GetCurrentProcessId());
    CHECK(RegCreateKeyExW(HKEY_CURRENT_USER, key_name, 0, nullptr, REG_OPTION_VOLATILE, KEY_ALL_ACCESS, nullptr, &key,
                          nullptr) == ERROR_SUCCESS);
    CHECK(RegOverridePredefKey(HKEY_CURRENT_USER, key) == ERROR_SUCCESS);
    HKEY parent = nullptr; // Below a volatile key everything has to be volatile
    CHECK(RegCreateKeyExW(key, L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", 0, nullptr, REG_OPTION_VOLATILE,
                          KEY_ALL_ACCESS, nullptr, &parent, nullptr) == ERROR_SUCCESS);
    RegCloseKey(parent);
    CHECK(RegCreateKeyExW(key, L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\StartupApproved\\Run", 0,
                          nullptr, REG_OPTION_VOLATILE, KEY_ALL_ACCESS, nullptr, &parent, nullptr) == ERROR_SUCCESS);
    RegCloseKey(parent);
    test_entries();
    CHECK(RegOverridePredefKey(HKEY_CURRENT_USER, nullptr) == ERROR_SUCCESS);
    RegCloseKey(key);
    CHECK(RegDeleteTreeW(HKEY_CURRENT_USER, key_name) == ERROR_SUCCESS);
}
