#ifndef BRIM_WINRT_H
#define BRIM_WINRT_H

#include "base/text.h"

#include <roapi.h>
#include <windows.h>
#include <winstring.h>

// What our users of the Windows Runtime share. The headers of our compilers lack its interfaces, so
// each user declares the tables it needs. All members of a table have to be there in the order of
// the interface; `unused` ones stand for those that are not called.
#define INSPECTABLE(Type)                                                                                              \
    HRESULT(WINAPI *QueryInterface)(Type *, REFIID, void **);                                                          \
    ULONG(WINAPI *AddRef)(Type *);                                                                                     \
    ULONG(WINAPI *Release)(Type *);                                                                                    \
    void *unused_inspectable[3]

#define RELEASE(object)                                                                                                \
    do {                                                                                                               \
        if ((object) != nullptr) {                                                                                     \
            (object)->lpVtbl->Release(object);                                                                         \
            (object) = nullptr;                                                                                        \
        }                                                                                                              \
    } while (0)

typedef INT64 Token; // EventRegistrationToken

// Sets an event when Windows calls it. Works for every handler listed in winrt.c.
typedef struct Delegate Delegate;
struct Delegate {
    const struct {
        HRESULT(WINAPI *QueryInterface)(Delegate *, REFIID, void **);
        ULONG(WINAPI *AddRef)(Delegate *);
        ULONG(WINAPI *Release)(Delegate *);
        HRESULT(WINAPI *Invoke)(Delegate *, void *, void *);
    }            *lpVtbl;
    volatile LONG references;
    HANDLE        event;
};

typedef struct Operation Operation; // IAsyncOperation of anything
struct Operation {
    const struct {
        INSPECTABLE(Operation);
        HRESULT(WINAPI *put_Completed)(Operation *, Delegate *);
        void *unused_get_completed;
        HRESULT(WINAPI *GetResults)(Operation *, void *);
    } *lpVtbl;
};

Delegate *winrt_delegate(void);                                     // nullptr on failure
void     *winrt_factory(const wchar_t *class_name, const GUID *id); // The class's static members, or nullptr
bool      winrt_finish(Operation *operation, void *result);         // Waits, releases it and stores its result
void      winrt_take_text(HSTRING text, char *out, size_t cap);     // Deletes `text`

#endif
