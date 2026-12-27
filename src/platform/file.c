#include "platform/file.h"

#include <stdio.h>
#include <wchar.h>
#include <windows.h>

bool file_is_name(String name) {
    for (size_t i = 0; i < name.length; i++) {
        unsigned char c = (unsigned char)name.data[i];
        if (c < ' ' || c == '/' || c == '\\' || c == ':' || c == '.' || c == '*' || c == '?' || c == '"') {
            return false;
        }
    }
    return name.length > 0 && name.length < 100;
}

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

static void create_folder_of(const wchar_t *path) {
    wchar_t        folder[MAX_PATH];
    const wchar_t *end = wcsrchr(path, L'\\');
    if (end != nullptr && end - path < MAX_PATH) {
        wmemcpy(folder, path, (size_t)(end - path));
        folder[end - path] = L'\0';
        CreateDirectoryW(folder, nullptr); // Usually fails because it is there
    }
}

bool file_write(const wchar_t *path, String text) {
    wchar_t next[MAX_PATH + 16];
    DWORD   done = 0;
    if (text.length == 0) {
        return DeleteFileW(path) || GetLastError() == ERROR_FILE_NOT_FOUND || GetLastError() == ERROR_PATH_NOT_FOUND;
    }
    if (swprintf(next, MAX_PATH + 16, L"%ls.new", path) < 0) {
        return false;
    }
    create_folder_of(path);
    HANDLE file = CreateFileW(next, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        return false;
    }
    bool ok =
        WriteFile(file, text.data, (DWORD)text.length, &done, nullptr) && done == text.length && FlushFileBuffers(file);
    CloseHandle(file);
    ok = ok && MoveFileExW(next, path, MOVEFILE_REPLACE_EXISTING);
    if (!ok) {
        DeleteFileW(next);
    }
    return ok;
}

static uint64_t stamp_of(const WIN32_FIND_DATAW *data) {
    uint64_t time = ((uint64_t)data->ftLastWriteTime.dwHighDateTime << 32) | data->ftLastWriteTime.dwLowDateTime;
    return time ^ ((uint64_t)data->nFileSizeLow << 40);
}

static uint64_t stamp_folder(const wchar_t *folder, const wchar_t *ending, int depth) {
    WIN32_FIND_DATAW data;
    wchar_t          path[MAX_PATH + 16];
    uint64_t         stamp = 0;
    size_t           tail  = wcslen(ending);
    HANDLE           find =
        swprintf(path, MAX_PATH + 16, L"%ls\\*", folder) > 0 ? FindFirstFileW(path, &data) : INVALID_HANDLE_VALUE;
    if (find == INVALID_HANDLE_VALUE) {
        return 0;
    }
    do {
        size_t length = wcslen(data.cFileName);
        if ((data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0) {
            stamp += length > tail && _wcsicmp(data.cFileName + length - tail, ending) == 0 ? stamp_of(&data) : 0;
        } else if (depth > 0 && data.cFileName[0] != L'.' && // Also skips .git
                   swprintf(path, MAX_PATH + 16, L"%ls\\%ls", folder, data.cFileName) > 0) {
            stamp += stamp_folder(path, ending, depth - 1);
        }
    } while (FindNextFileW(find, &data));
    FindClose(find);
    return stamp;
}

uint64_t file_stamp_tree(const wchar_t *folder, const wchar_t *ending) {
    return stamp_folder(folder, ending, 4);
}

uint64_t file_stamp(const wchar_t *path) {
    WIN32_FIND_DATAW data;
    uint64_t         stamp = 0;
    HANDLE           find  = FindFirstFileW(path, &data);
    if (find == INVALID_HANDLE_VALUE) {
        return 0;
    }
    do {
        stamp += stamp_of(&data);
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

void *file_watch(const wchar_t *path, bool deep) {
    wchar_t  full[1024];
    wchar_t *name = nullptr;
    DWORD    len  = GetFullPathNameW(path, 1024, full, &name);
    if (len == 0 || len >= 1024 || name == nullptr) {
        return nullptr;
    }
    *name = L'\0';
    HANDLE watch =
        FindFirstChangeNotificationW(full, deep, FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_LAST_WRITE);
    return watch != INVALID_HANDLE_VALUE ? watch : nullptr;
}
