#include "platform/notifications.h"

#include "platform/winrt.h"

#include <stdlib.h>

// Windows reports changes only to programs from its store ("element not found" for others). Its own
// shell learns of them through a state in the kernel, which has no documentation. So that is only a
// hint to ask, and without it we still ask now and then. Not more often than needed: each time takes
// milliseconds, and Windows loses about 250 bytes.
constexpr DWORD    LONGEST_WAIT_MS     = 5 * 60 * 1000;
constexpr DWORD    SHORTEST_WAIT_MS    = 300; // Changes come in bursts
constexpr uint64_t SHELL_NOTIFICATIONS = 0x0D83063EA3BC1035;

typedef LONG(NTAPI *StateChanged)(uint64_t state, ULONG stamp, void *type, void *context, const void *data, ULONG size);
typedef LONG(NTAPI *SubscribeState)(void **subscription, uint64_t state, ULONG stamp, StateChanged callback,
                                    void *context, void *type, ULONG group, ULONG flags);
typedef LONG(NTAPI *UnsubscribeState)(void *subscription); // Waits for a callback that is running
typedef struct List     List;
typedef struct Listener Listener;
typedef struct Statics  Statics;

struct List { // IVectorView of notifications
    const struct {
        INSPECTABLE(List);
        void *unused_get_at;
        HRESULT(WINAPI *get_Size)(List *, UINT32 *);
    } *lpVtbl;
};

struct Listener {
    const struct {
        INSPECTABLE(Listener);
        void *unused_request;
        HRESULT(WINAPI *GetAccessStatus)(Listener *, int *);
        void *unused_changed[2];
        HRESULT(WINAPI *GetNotificationsAsync)(Listener *, unsigned, Operation **);
    } *lpVtbl;
};

struct Statics {
    const struct {
        INSPECTABLE(Statics);
        HRESULT(WINAPI *get_Current)(Statics *, Listener **);
    } *lpVtbl;
};

static const wchar_t LISTENER_CLASS[] = L"Windows.UI.Notifications.Management.UserNotificationListener";
static const GUID    STATICS_ID = { 0xff6123cf, 0x4386, 0x4aa3, { 0xb7, 0x3d, 0xb8, 0x04, 0xe5, 0xb6, 0x3b, 0x23 } };

struct Notifications {
    SRWLOCK       lock;   // Guards `window`
    HWND          window; // nullptr once it is closed
    UINT          message;
    WPARAM        wparam;
    HANDLE        stop;
    volatile LONG count;
    volatile LONG users; // The thread and the owner; the last one frees it
};

static void release(Notifications *watch) {
    if (InterlockedDecrement(&watch->users) == 0) {
        CloseHandle(watch->stop);
        free(watch);
    }
}

static unsigned ask(Listener *listener) {
    constexpr int      ALLOWED   = 1;
    constexpr unsigned TOASTS    = 1;
    Operation         *operation = nullptr;
    List              *list      = nullptr;
    int                access    = 0;
    UINT32             count     = 0;
    if (SUCCEEDED(listener->lpVtbl->GetAccessStatus(listener, &access)) && access == ALLOWED &&
        SUCCEEDED(listener->lpVtbl->GetNotificationsAsync(listener, TOASTS, &operation)) &&
        winrt_finish(operation, &list) && list != nullptr) {
        list->lpVtbl->get_Size(list, &count);
        RELEASE(list);
    }
    return count;
}

static LONG NTAPI state_changed(uint64_t, ULONG, void *, void *event, const void *, ULONG) {
    SetEvent(event);
    return 0;
}

// Sets `event` when something changes. nullptr if this Windows has no such state.
static void *subscribe(HMODULE ntdll, HANDLE event) {
    SubscribeState function = (SubscribeState)(void *)GetProcAddress(ntdll, "RtlSubscribeWnfStateChangeNotification");
    void          *subscription = nullptr;
    if (function == nullptr || event == nullptr ||
        function(&subscription, SHELL_NOTIFICATIONS, 0, state_changed, event, nullptr, 0, 0) != 0) {
        return nullptr;
    }
    return subscription;
}

// False when the watch was closed
static bool wait_for_change(Notifications *watch, HANDLE changed) {
    HANDLE handles[] = { watch->stop, changed };
    DWORD  ready     = WaitForMultipleObjects(changed != nullptr ? 2 : 1, handles, FALSE, LONGEST_WAIT_MS);
    if (ready == WAIT_OBJECT_0 + 1) {
        ready = WaitForSingleObject(watch->stop, SHORTEST_WAIT_MS);
        ResetEvent(changed); // Before we ask, so nothing is missed
    }
    return ready == WAIT_TIMEOUT;
}

static void follow(Notifications *watch, Listener *listener) {
    HMODULE          ntdll   = GetModuleHandleW(L"ntdll.dll");
    HANDLE           changed = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    UnsubscribeState unsubscribe =
        (UnsubscribeState)(void *)GetProcAddress(ntdll, "RtlUnsubscribeWnfNotificationWaitForCompletion");
    void *subscription = unsubscribe != nullptr ? subscribe(ntdll, changed) : nullptr;
    do {
        LONG count = (LONG)ask(listener);
        if (InterlockedExchange(&watch->count, count) != count) {
            AcquireSRWLockShared(&watch->lock);
            if (watch->window != nullptr) {
                PostMessageW(watch->window, watch->message, watch->wparam, 0);
            }
            ReleaseSRWLockShared(&watch->lock);
        }
    } while (wait_for_change(watch, changed));
    if (subscription != nullptr) {
        unsubscribe(subscription);
    }
    if (changed != nullptr) {
        CloseHandle(changed);
    }
}
static DWORD WINAPI run(void *context) {
    Notifications *watch = context;
    if (SUCCEEDED(RoInitialize(RO_INIT_MULTITHREADED))) {
        Statics  *statics  = winrt_factory(LISTENER_CLASS, &STATICS_ID);
        Listener *listener = nullptr;
        if (statics != nullptr && SUCCEEDED(statics->lpVtbl->get_Current(statics, &listener)) && listener != nullptr) {
            follow(watch, listener);
        }
        RELEASE(listener);
        RELEASE(statics);
        RoUninitialize();
    }
    release(watch);
    return 0;
}

Notifications *notifications_open(HWND window, UINT message, WPARAM wparam) {
    Notifications *watch = calloc(1, sizeof(Notifications));
    if (watch == nullptr) {
        return nullptr;
    }
    *watch        = (Notifications){ .window = window, .message = message, .wparam = wparam, .users = 2 };
    watch->stop   = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    HANDLE thread = watch->stop != nullptr ? CreateThread(nullptr, 0, run, watch, 0, nullptr) : nullptr;
    if (thread == nullptr) {
        if (watch->stop != nullptr) {
            CloseHandle(watch->stop);
        }
        free(watch);
        return nullptr;
    }
    CloseHandle(thread);
    return watch;
}

void notifications_close(Notifications *watch) {
    if (watch != nullptr) {
        AcquireSRWLockExclusive(&watch->lock);
        watch->window = nullptr;
        ReleaseSRWLockExclusive(&watch->lock);
        SetEvent(watch->stop);
        release(watch); // Does not wait for the thread, which may be waiting for Windows
    }
}

unsigned notifications_count(const Notifications *watch) {
    return (unsigned)watch->count;
}
