#include "platform/file.h"

#include <windows.h>

bool file_read(Arena *arena, const wchar_t *path, size_t max, String *text) {
    *text       = (String){};
    HANDLE file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                              OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        DWORD error = GetLastError();
        return error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND;
    }
    LARGE_INTEGER size = {};
    bool          ok   = GetFileSizeEx(file, &size) && size.QuadPart >= 0 && (uint64_t)size.QuadPart <= max;
    if (ok && size.QuadPart > 0) {
        char *data = arena_new(arena, char, (size_t)size.QuadPart);
        DWORD done = 0;
        ok         = ReadFile(file, data, (DWORD)size.QuadPart, &done, nullptr);
        *text      = str_view(data, ok ? done : 0);
    }
    CloseHandle(file);
    return ok;
}

uint64_t file_stamp(const wchar_t *path) {
    WIN32_FILE_ATTRIBUTE_DATA data;
    if (!GetFileAttributesExW(path, GetFileExInfoStandard, &data)) {
        return 0;
    }
    uint64_t time = ((uint64_t)data.ftLastWriteTime.dwHighDateTime << 32) | data.ftLastWriteTime.dwLowDateTime;
    return time ^ ((uint64_t)data.nFileSizeLow << 40);
}

void *file_watch(const wchar_t *path) {
    wchar_t  full[1024];
    wchar_t *name = nullptr;
    DWORD    len  = GetFullPathNameW(path, 1024, full, &name);
    if (len == 0 || len >= 1024 || name == nullptr) {
        return nullptr;
    }
    *name = L'\0';
    HANDLE watch =
        FindFirstChangeNotificationW(full, FALSE, FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_LAST_WRITE);
    return watch != INVALID_HANDLE_VALUE ? watch : nullptr;
}
