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
    WIN32_FIND_DATAW data;
    uint64_t         stamp = 0;
    HANDLE           find  = FindFirstFileW(path, &data);
    if (find == INVALID_HANDLE_VALUE) {
        return 0;
    }
    do {
        uint64_t time = ((uint64_t)data.ftLastWriteTime.dwHighDateTime << 32) | data.ftLastWriteTime.dwLowDateTime;
        stamp += time ^ ((uint64_t)data.nFileSizeLow << 40);
    } while (FindNextFileW(find, &data));
    FindClose(find);
    return stamp;
}

size_t file_list(Arena *arena, const wchar_t *pattern, String *names, size_t max) {
    WIN32_FIND_DATAW data;
    size_t           count = 0;
    HANDLE           find  = max > 0 ? FindFirstFileW(pattern, &data) : INVALID_HANDLE_VALUE;
    if (find == INVALID_HANDLE_VALUE) {
        return 0;
    }
    do {
        wchar_t *dot = wcsrchr(data.cFileName, L'.');
        if ((data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0) {
            char   name[MAX_PATH * 3];
            size_t length  = dot != nullptr ? (size_t)(dot - data.cFileName) : wcslen(data.cFileName);
            String text    = str_from_wide(data.cFileName, length, name, sizeof(name));
            names[count++] = StrNewSize(arena, text.data, text.length);
        }
    } while (count < max && FindNextFileW(find, &data));
    FindClose(find);
    return count;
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
