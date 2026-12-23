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
