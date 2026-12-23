#include "platform/launch.h"

#include <windows.h>

#include <objbase.h>
#include <shellapi.h>
#include <stdlib.h>

constexpr int TEXT_CAP = 1024;

typedef struct {
    wchar_t target[TEXT_CAP];
    wchar_t arguments[TEXT_CAP];
} Launch;

static DWORD WINAPI open_target(void *param) {
    Launch *request = param;
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    SHELLEXECUTEINFOW info = { .cbSize       = sizeof(info),
                               .fMask        = SEE_MASK_NOASYNC | SEE_MASK_DOENVSUBST,
                               .lpFile       = request->target,
                               .lpParameters = request->arguments,
                               .nShow        = SW_SHOWNORMAL };
    ShellExecuteExW(&info);
    CoUninitialize();
    free(request);
    return 0;
}

static bool widen(String text, wchar_t *out) {
    int n = text.length > 0 && text.length < TEXT_CAP
                ? MultiByteToWideChar(CP_UTF8, 0, text.data, (int)text.length, out, TEXT_CAP - 1)
                : 0;
    return n > 0 || text.length == 0;
}

bool launch(String target, String arguments) {
    Launch *request = calloc(1, sizeof(Launch));
    HANDLE  thread  = nullptr;
    if (request != nullptr && target.length > 0 && widen(target, request->target) &&
        widen(arguments, request->arguments)) {
        thread = CreateThread(nullptr, 0, open_target, request, 0, nullptr);
    }
    if (thread == nullptr) {
        free(request);
        return false;
    }
    CloseHandle(thread);
    return true;
}
