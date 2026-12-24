#include "platform/clipboard.h"

#include <string.h>
#include <wchar.h>

bool clipboard_write(HWND window, const wchar_t *text, size_t length) {
    HGLOBAL  memory = GlobalAlloc(GMEM_MOVEABLE, (length + 1) * sizeof(wchar_t));
    wchar_t *copy   = memory != nullptr ? GlobalLock(memory) : nullptr;
    bool     ok     = false;
    if (copy != nullptr) {
        memcpy(copy, text, length * sizeof(wchar_t));
        copy[length] = L'\0';
        GlobalUnlock(memory);
        if (OpenClipboard(window)) { // Not while another program has it
            ok = EmptyClipboard() && SetClipboardData(CF_UNICODETEXT, memory) != nullptr;
            CloseClipboard();
        }
    }
    if (!ok && memory != nullptr) {
        GlobalFree(memory); // Otherwise it belongs to Windows now
    }
    return ok;
}

size_t clipboard_read(HWND window, wchar_t *text, size_t cap) {
    size_t length = 0;
    if (!OpenClipboard(window)) {
        return 0;
    }
    HGLOBAL        memory = GetClipboardData(CF_UNICODETEXT);
    const wchar_t *data   = memory != nullptr ? GlobalLock(memory) : nullptr;
    if (data != nullptr) {
        size_t size = GlobalSize(memory) / sizeof(wchar_t); // Another program may have left out the end
        length      = wcsnlen(data, size < cap ? size : cap);
        memcpy(text, data, length * sizeof(wchar_t));
        GlobalUnlock(memory);
    }
    CloseClipboard();
    return length;
}
