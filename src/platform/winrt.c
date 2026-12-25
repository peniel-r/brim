#include "platform/winrt.h"

#include <stdlib.h>

constexpr DWORD ANSWER_LIMIT_MS = 5000;

// The handlers that Windows asks a Delegate for. They all have the same shape.
static const GUID DELEGATE_IDS[] = {
    // IUnknown and IAgileObject: may be called on any thread
    { 0x00000000, 0x0000, 0x0000, { 0xc0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46 } },
    { 0x94ea2b94, 0xe9cc, 0x49e0, { 0xc0, 0xff, 0xee, 0x64, 0xca, 0x8f, 0x5b, 0x90 } },
    // Completed: the media manager, the media properties, the list of notifications
    { 0x10f0074e, 0x923d, 0x5510, { 0x8f, 0x4a, 0xdd, 0xe3, 0x77, 0x54, 0xca, 0x0e } },
    { 0x84593a3d, 0x951a, 0x55b6, { 0x83, 0x53, 0x52, 0x05, 0xe5, 0x77, 0x79, 0x7b } },
    { 0x9e42ed08, 0x45b3, 0x5643, { 0xb5, 0xc7, 0xb2, 0x16, 0xf5, 0x78, 0x15, 0x94 } },
    // and the picture of what is playing
    { 0x3dddecf4, 0x1d39, 0x58e8, { 0x83, 0xb1, 0xdb, 0xed, 0x54, 0x1c, 0x7f, 0x35 } },
    // Changed: the media properties, the playback, the current session
    { 0x0f2ce2b7, 0xafa7, 0x5ed0, { 0x8c, 0xb6, 0x8c, 0x40, 0xcf, 0x9b, 0x3a, 0x5f } },
    { 0x2bdf1426, 0xd41f, 0x5896, { 0x89, 0x7f, 0xef, 0xc0, 0xb0, 0xfa, 0x73, 0x92 } },
    { 0x228bd0ed, 0x1fa2, 0x5e9b, { 0xa6, 0xec, 0x42, 0x56, 0x61, 0x73, 0x10, 0x3b } },
};

static ULONG WINAPI delegate_add_reference(Delegate *delegate) {
    return (ULONG)InterlockedIncrement(&delegate->references);
}

static ULONG WINAPI delegate_release(Delegate *delegate) {
    LONG left = InterlockedDecrement(&delegate->references);
    if (left == 0) {
        CloseHandle(delegate->event);
        free(delegate);
    }
    return (ULONG)left;
}

static HRESULT WINAPI delegate_query(Delegate *delegate, REFIID id, void **out) {
    for (size_t i = 0; i < sizeof(DELEGATE_IDS) / sizeof(DELEGATE_IDS[0]); i++) {
        if (IsEqualIID(id, &DELEGATE_IDS[i])) {
            delegate_add_reference(delegate);
            *out = delegate;
            return S_OK;
        }
    }
    *out = nullptr;
    return E_NOINTERFACE;
}

static HRESULT WINAPI delegate_invoke(Delegate *delegate, void *, void *) {
    SetEvent(delegate->event);
    return S_OK;
}

Delegate *winrt_delegate(void) {
    static const typeof(*((Delegate *)nullptr)->lpVtbl) TABLE    = { delegate_query, delegate_add_reference,
                                                                     delegate_release, delegate_invoke };
    Delegate                                           *delegate = calloc(1, sizeof(Delegate));
    if (delegate != nullptr) {
        *delegate = (Delegate){ &TABLE, 1, CreateEventW(nullptr, FALSE, FALSE, nullptr) };
        if (delegate->event == nullptr) {
            free(delegate);
            return nullptr;
        }
    }
    return delegate;
}

bool winrt_finish(Operation *operation, void *result) {
    bool      ok   = false;
    Delegate *done = winrt_delegate();
    if (done != nullptr && SUCCEEDED(operation->lpVtbl->put_Completed(operation, done))) {
        ok = WaitForSingleObject(done->event, ANSWER_LIMIT_MS) == WAIT_OBJECT_0 &&
             SUCCEEDED(operation->lpVtbl->GetResults(operation, result));
    }
    RELEASE(done);
    RELEASE(operation);
    return ok;
}

void winrt_take_text(HSTRING text, char *out, size_t cap) {
    UINT32         length                                 = 0;
    const wchar_t *wide                                   = WindowsGetStringRawBuffer(text, &length);
    out[str_from_wide(wide, length, out, cap - 1).length] = '\0';
    WindowsDeleteString(text);
}

void *winrt_factory(const wchar_t *class_name, const GUID *id) {
    HSTRING_HEADER header;
    HSTRING        name    = nullptr; // Refers to `class_name`, so it is not deleted
    void          *factory = nullptr;
    if (FAILED(WindowsCreateStringReference(class_name, (UINT32)wcslen(class_name), &header, &name)) ||
        FAILED(RoGetActivationFactory(name, id, &factory))) {
        return nullptr;
    }
    return factory;
}
