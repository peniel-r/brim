#include "platform/tray.h"

#include "platform/foreground.h"

#include <objbase.h>
#include <shellapi.h>
#include <shlobj.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

constexpr UINT      PASS_ON_MS    = 4000; // As long as Shell_NotifyIcon itself waits for the tray
constexpr DWORD     NEWS_MS       = 100;  // Some programs animate their icon
constexpr int       MAX_SIDE      = 64;   // Of a picture; larger ones are made smaller
constexpr size_t    MAX_MESSAGE   = 4096; // Of what is passed on once more. Today it has 1484 bytes
constexpr ULONG_PTR RESERVE_SPACE = 0;    // What a WM_COPYDATA is about: this or
constexpr ULONG_PTR COPY_ICON     = 1;    // this. Others ask where an icon is
constexpr uint64_t  CALM_MS       = 400;  // The taskbar comes to the front several times while bars reserve their space
constexpr uint64_t  CALM_MAX_MS   = 3000;
constexpr wchar_t   TRAY_CLASS[]  = L"Shell_TrayWnd";
constexpr wchar_t   PINS_KEY[]    = L"Control Panel\\NotifyIconSettings";

typedef struct {
    uint32_t id; // Of the icon; 0: free
    unsigned picture;
    int      width, height;
    char    *data;
} Pixels;

typedef struct { // An icon that the user wants to see beside the clock
    wchar_t  path[MAX_PATH];
    GUID     guid; // All zero: it is known by `uid`
    uint32_t uid;
} Pin;

struct Tray {
    TrayTable table; // This and the next are guarded by g_lock
    Pixels    pixels[TRAY_MAX_ICONS];

    HWND   window;
    UINT   message;
    WPARAM wparam;
    HANDLE thread, stop;

    // Only for the thread
    HWND          listener; // Hears when the tray of Windows is back
    HWND          stand_in; // nullptr while there is no real tray
    HWND          real;
    HANDLE        shell; // The process of the real one
    HWINEVENTHOOK hook;
    UINT          created;   // The message with which Windows says that its tray has started
    bool          restarted; // It has arrived
    bool          asked;     // The programs for their icons
    uint64_t      attached_ms;
    uint64_t      first_ms; // Since when the stand-in is in front
    bool          news;
    uint64_t      told_ms;
    HKEY          pins_key;
    HANDLE        pins_changed;
    Pin           pins[TRAY_MAX_ICONS];
    size_t        pin_count;
};

static SRWLOCK
    g_lock; // Outlives the tray, because pictures are read on another thread. Never held while a message is sent
static Tray *g_tray; // Guarded for that thread too. The callbacks of Windows get no pointer

// Pictures

// Draws the icon in front of black and of white. The difference is how much shines through, which also works for icons
// without an alpha channel, and what is there on black is premultiplied already.
static bool read_pixels(HICON icon, Pixels *out) {
    ICONINFO info;
    BITMAP   bitmap = {};
    if (!GetIconInfo(icon, &info)) {
        return false;
    }
    GetObjectW(info.hbmColor != nullptr ? info.hbmColor : info.hbmMask, sizeof(bitmap), &bitmap);
    int width  = bitmap.bmWidth;
    int height = info.hbmColor != nullptr ? bitmap.bmHeight : bitmap.bmHeight / 2; // Then both masks are in one
    DeleteObject(info.hbmMask);
    if (info.hbmColor != nullptr) {
        DeleteObject(info.hbmColor);
    }
    width  = width < MAX_SIDE ? width : MAX_SIDE;
    height = height < MAX_SIDE ? height : MAX_SIDE;
    if (width <= 0 || height <= 0) {
        return false;
    }
    size_t     half   = (size_t)width * (size_t)height;
    BITMAPINFO layout = { .bmiHeader = { .biSize     = sizeof(BITMAPINFOHEADER),
                                         .biWidth    = width,
                                         .biHeight   = -2 * height, // From the top; the two are below each other
                                         .biPlanes   = 1,
                                         .biBitCount = 32 } };
    uint8_t   *drawn  = nullptr;
    HDC        canvas = CreateCompatibleDC(nullptr);
    HBITMAP    both   = CreateDIBSection(canvas, &layout, DIB_RGB_COLORS, (void **)&drawn, nullptr, 0);
    uint8_t   *data   = both != nullptr ? malloc(half * 4) : nullptr;
    bool       ok     = false;
    if (data != nullptr) {
        HGDIOBJ before = SelectObject(canvas, both);
        memset(drawn, 0, half * 4);
        memset(drawn + half * 4, 0xFF, half * 4);
        ok = DrawIconEx(canvas, 0, 0, icon, width, height, 0, nullptr, DI_NORMAL) &&
             DrawIconEx(canvas, 0, height, icon, width, height, 0, nullptr, DI_NORMAL);
        GdiFlush();
        for (size_t i = 0; ok && i < half * 4; i += 4) {
            const uint8_t *black = drawn + i, *white = drawn + half * 4 + i;
            int            shine = white[1] - black[1];
            uint8_t        alpha = (uint8_t)(255 - (shine > 0 ? shine : 0));
            for (size_t channel = 0; channel < 3; channel++) {
                data[i + channel] = black[channel] < alpha ? black[channel] : alpha;
            }
            data[i + 3] = alpha;
        }
        SelectObject(canvas, before);
    }
    if (both != nullptr) {
        DeleteObject(both);
    }
    DeleteDC(canvas);
    if (!ok) {
        free(data);
        return false;
    }
    out->width  = width;
    out->height = height;
    out->data   = (char *)data;
    return true;
}

static Pixels *find_pixels(Tray *tray, uint32_t id) {
    for (size_t i = 0; i < TRAY_MAX_ICONS; i++) {
        if (tray->pixels[i].id == id) {
            return &tray->pixels[i];
        }
    }
    return nullptr;
}

static bool is_known(const Tray *tray, uint32_t id) {
    for (size_t i = 0; i < tray->table.count; i++) {
        if (tray->table.icons[i].id == id) {
            return true;
        }
    }
    return false;
}

static void drop_pixels(Tray *tray) {
    for (size_t i = 0; i < TRAY_MAX_ICONS; i++) {
        Pixels *pixels = &tray->pixels[i];
        if (pixels->id != 0 && !is_known(tray, pixels->id)) {
            free(pixels->data);
            *pixels = (Pixels){};
        }
    }
}

// The picture keeps its number if the program sends the same one again, as some do again and again
static void take_picture(Tray *tray, TrayIcon *icon, HICON picture) {
    Pixels  next = { .id = icon->id, .picture = icon->picture };
    Pixels *kept = find_pixels(tray, icon->id);
    if (!read_pixels(picture, &next)) {
        icon->picture = kept != nullptr ? kept->picture : 0;
        return;
    }
    if (kept != nullptr && kept->width == next.width && kept->height == next.height &&
        memcmp(kept->data, next.data, (size_t)next.width * (size_t)next.height * 4) == 0) {
        icon->picture = kept->picture;
        free(next.data);
        return;
    }
    kept = kept != nullptr ? kept : find_pixels(tray, 0); // There are as many places as icons
    free(kept->data);
    *kept = next;
}

// Pins

// {1AC14E77-02E7-4E5D-B744-2EB1AE5198B7}\a.exe is in the folder with that number
static void expand_path(wchar_t *path) {
    constexpr size_t GUID_LENGTH = 38;
    wchar_t          name[GUID_LENGTH + 1], whole[MAX_PATH];
    wchar_t         *folder = nullptr;
    GUID             guid;
    if (path[0] != L'{' || wcslen(path) <= GUID_LENGTH) {
        return;
    }
    wmemcpy(name, path, GUID_LENGTH);
    name[GUID_LENGTH] = L'\0';
    if (SUCCEEDED(CLSIDFromString(name, &guid)) && SUCCEEDED(SHGetKnownFolderPath(&guid, 0, nullptr, &folder)) &&
        swprintf(whole, MAX_PATH, L"%ls%ls", folder, path + GUID_LENGTH) >= 0) {
        wcscpy(path, whole);
    }
    CoTaskMemFree(folder);
}

static bool read_pin(HKEY key, const wchar_t *name, Pin *pin) {
    DWORD   promoted = 0, size = sizeof(promoted);
    wchar_t guid[64];
    *pin = (Pin){};
    if (RegGetValueW(key, name, L"IsPromoted", RRF_RT_REG_DWORD, nullptr, &promoted, &size) != ERROR_SUCCESS ||
        promoted == 0) {
        return false;
    }
    size = sizeof(pin->path);
    if (RegGetValueW(key, name, L"ExecutablePath", RRF_RT_REG_SZ, nullptr, pin->path, &size) != ERROR_SUCCESS) {
        return false;
    }
    expand_path(pin->path);
    size = sizeof(guid);
    if (RegGetValueW(key, name, L"IconGuid", RRF_RT_REG_SZ, nullptr, guid, &size) == ERROR_SUCCESS &&
        SUCCEEDED(CLSIDFromString(guid, &pin->guid))) {
        return true;
    }
    size = sizeof(pin->uid);
    return RegGetValueW(key, name, L"UID", RRF_RT_REG_DWORD, nullptr, &pin->uid, &size) == ERROR_SUCCESS;
}

static void read_pins(Tray *tray) {
    wchar_t name[64];
    tray->pin_count = 0;
    for (DWORD i = 0; tray->pins_key != nullptr && tray->pin_count < TRAY_MAX_ICONS; i++) {
        DWORD length = 64;
        LONG  result = RegEnumKeyExW(tray->pins_key, i, name, &length, nullptr, nullptr, nullptr, nullptr);
        if (result != ERROR_SUCCESS) {
            break;
        }
        tray->pin_count += read_pin(tray->pins_key, name, &tray->pins[tray->pin_count]);
    }
}

static bool is_pinned(const Tray *tray, const TrayIcon *icon) {
    static const GUID NONE = {};
    wchar_t           path[MAX_PATH];
    DWORD             process_id = 0, length = MAX_PATH;
    bool              own = memcmp(&icon->guid, &NONE, sizeof(GUID)) != 0;
    if (tray->pin_count == 0) {
        return false;
    }
    GetWindowThreadProcessId(icon->window, &process_id);
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, process_id);
    bool   found   = process != nullptr && QueryFullProcessImageNameW(process, 0, path, &length);
    if (process != nullptr) {
        CloseHandle(process);
    }
    for (size_t i = 0; found && i < tray->pin_count; i++) {
        const Pin *pin = &tray->pins[i];
        if (memcmp(&pin->guid, &icon->guid, sizeof(GUID)) == 0 && (own || pin->uid == icon->uid) &&
            _wcsicmp(pin->path, path) == 0) {
            return true;
        }
    }
    return false;
}

// Asks Windows to set `pins_changed` the next time, and reads them
static void check_pins(Tray *tray) {
    if (tray->pins_key != nullptr && tray->pins_changed != nullptr) {
        RegNotifyChangeKeyValue(tray->pins_key, TRUE, REG_NOTIFY_CHANGE_NAME | REG_NOTIFY_CHANGE_LAST_SET,
                                tray->pins_changed, TRUE);
    }
    read_pins(tray);
    AcquireSRWLockExclusive(&g_lock);
    for (size_t i = 0; i < tray->table.count; i++) {
        bool pinned                 = is_pinned(tray, &tray->table.icons[i]);
        tray->news                  = tray->news || pinned != tray->table.icons[i].pinned;
        tray->table.icons[i].pinned = pinned;
    }
    ReleaseSRWLockExclusive(&g_lock);
}

// The stand-in

static void take(Tray *tray, const COPYDATASTRUCT *data, bool refused) {
    AcquireSRWLockExclusive(&g_lock);
    TrayNews news = tray_table_take(&tray->table, data->lpData, data->cbData, refused);
    if (news.index != SIZE_MAX) {
        TrayIcon *icon = &tray->table.icons[news.index];
        if (news.icon != nullptr) {
            take_picture(tray, icon, news.icon);
            news.changed = news.changed && !(news.only_picture && icon->picture == news.before);
        }
        icon->pinned = news.changed && !news.only_picture ? is_pinned(tray, icon) : icon->pinned;
    }
    drop_pixels(tray);
    ReleaseSRWLockExclusive(&g_lock);
    tray->news = tray->news || news.changed;
}

// Returns whether the real tray has answered
static bool pass_on(const Tray *tray, UINT message, WPARAM wparam, LPARAM lparam, LRESULT *answer) {
    DWORD_PTR result = 0;
    bool answered    = SendMessageTimeoutW(tray->real, message, wparam, lparam, SMTO_ABORTIFHUNG, PASS_ON_MS, &result);
    *answer          = (LRESULT)result;
    return answered;
}

static LRESULT pass_on_icon(const Tray *tray, WPARAM wparam, const COPYDATASTRUCT *data, bool *refused) {
    LRESULT                answer = 0;
    alignas(TrayWire) char copy[MAX_MESSAGE];
    *refused = pass_on(tray, WM_COPYDATA, wparam, (LPARAM)data, &answer) && answer == 0;
    if (!*refused || data->lpData == nullptr || data->cbData < sizeof(TrayWire) || data->cbData > MAX_MESSAGE) {
        return answer;
    }
    memcpy(copy, data->lpData, data->cbData);
    TrayWire *wire = (TrayWire *)copy;
    if (wire->message == NIM_ADD) {
        // Windows refuses an icon that it has already. The program has announced it again because of us, and some give
        // up when that fails.
        COPYDATASTRUCT again = { data->dwData, data->cbData, copy };
        wire->message        = NIM_MODIFY;
        *refused             = pass_on(tray, WM_COPYDATA, wparam, (LPARAM)&again, &answer) && answer == 0;
    }
    return answer;
}

// What SHAppBarMessage sends, by which bars reserve their space. Not documented.
typedef struct {
    char     bar[40]; // An APPBARDATA
    uint32_t message, unused;
    uint64_t shared;  // Memory for the answer, or 0
    uint32_t process; // For which it was made: the one that owns the tray
    uint32_t unused_too;
} SpaceWire;
static_assert(sizeof(SpaceWire) == 64);

// Our own bars reserve space too, and find the stand-in. Within one process Windows shares a bare pointer, which means
// nothing to the real tray, so that gets memory of its own. The requests of other programs can be passed on as they
// are.
static LRESULT pass_on_space(const Tray *tray, WPARAM wparam, const COPYDATASTRUCT *data) {
    typedef HANDLE(WINAPI * Share)(const void *data, DWORD size, DWORD process);
    typedef void *(WINAPI * Lock)(HANDLE shared, DWORD process);
    typedef BOOL(WINAPI * Unlock)(void *data);
    typedef BOOL(WINAPI * Free)(HANDLE shared, DWORD process);
    DWORD     own = GetCurrentProcessId(), sender = 0, shell = 0;
    LRESULT   answer = 0;
    SpaceWire wire   = {};
    if (data->lpData != nullptr && data->cbData == sizeof(wire)) {
        memcpy(&wire, data->lpData, sizeof(wire));
    }
    GetWindowThreadProcessId((HWND)wparam, &sender);
    GetWindowThreadProcessId(tray->real, &shell);
    if (sender != own || wire.process != own || wire.shared == 0) {
        pass_on(tray, WM_COPYDATA, wparam, (LPARAM)data, &answer);
        return answer;
    }
    static HMODULE library; // Stays loaded. Not linked, because the import library of Zig lacks these four
    library = library != nullptr ? library : LoadLibraryExW(L"shlwapi.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (library == nullptr) {
        return 0;
    }
    Share  share   = (Share)(void *)GetProcAddress(library, "SHAllocShared");
    Lock   lock    = (Lock)(void *)GetProcAddress(library, "SHLockShared");
    Unlock unlock  = (Unlock)(void *)GetProcAddress(library, "SHUnlockShared");
    Free   release = (Free)(void *)GetProcAddress(library, "SHFreeShared");
    if (share == nullptr || lock == nullptr || unlock == nullptr || release == nullptr) {
        return 0;
    }
    void  *mine = lock((HANDLE)(uintptr_t)wire.shared, own);
    HANDLE copy = mine != nullptr ? share(mine, sizeof(wire.bar), shell) : nullptr;
    if (copy != nullptr) {
        wire.shared  = (uintptr_t)copy;
        wire.process = shell;
        pass_on(tray, WM_COPYDATA, wparam, (LPARAM) & (COPYDATASTRUCT){ data->dwData, sizeof(wire), &wire }, &answer);
        void *theirs = lock(copy, shell);
        if (theirs != nullptr) {
            memcpy(mine, theirs, sizeof(wire.bar));
            unlock(theirs);
        }
        release(copy, shell);
    }
    if (mine != nullptr) {
        unlock(mine);
    }
    return answer;
}

// It has the place of the real one for programs that open something beside their icon: Windows reads it from there
static void take_place(const Tray *tray) {
    RECT real, own;
    if (GetWindowRect(tray->real, &real) && GetWindowRect(tray->stand_in, &own) && !EqualRect(&real, &own)) {
        SetWindowPos(tray->stand_in, nullptr, real.left, real.top, real.right - real.left, real.bottom - real.top,
                     SWP_NOACTIVATE | SWP_NOZORDER);
    }
}

// Programs take the first window of the class, and that is the one in front
static void come_first(Tray *tray) {
    if (tray->stand_in != nullptr) {
        take_place(tray);
        if (FindWindowW(TRAY_CLASS, nullptr) != tray->stand_in) {
            tray->first_ms = GetTickCount64();
            SetWindowPos(tray->stand_in, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOACTIVATE | SWP_NOMOVE | SWP_NOSIZE);
        }
    }
}

static LRESULT CALLBACK stand_in_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    Tray   *tray   = g_tray;
    LRESULT answer = 0;
    if (tray == nullptr || window != tray->stand_in) {
        return DefWindowProcW(window, message, wparam, lparam); // Being created or destroyed
    }
    if (message == WM_COPYDATA) {
        const COPYDATASTRUCT *data = (const COPYDATASTRUCT *)lparam;
        if (data->dwData != COPY_ICON) {
            take_place(tray); // Perhaps the question where an icon is
            return data->dwData == RESERVE_SPACE ? pass_on_space(tray, wparam, data)
                                                 : (pass_on(tray, message, wparam, lparam, &answer), answer);
        }
        bool refused = false;
        answer       = pass_on_icon(tray, wparam, data, &refused);
        take(tray, data, refused);
        return answer;
    }
    // Scripts send commands to the taskbar, such as one that minimizes all windows. Closing it asks whether to shut
    // down, but would destroy this window.
    if ((message >= WM_USER && message < 0xC000) || message == WM_COMMAND || message == WM_SYSCOMMAND ||
        message == WM_CLOSE) {
        pass_on(tray, message, wparam, lparam, &answer);
        return answer;
    }
    if (message == WM_WINDOWPOSCHANGING) { // A program that shows and hides the taskbar must not show this
        ((WINDOWPOS *)lparam)->flags &= ~(UINT)SWP_SHOWWINDOW;
        return 0;
    }
    return DefWindowProcW(window, message, wparam, lparam);
}

static LRESULT CALLBACK listener_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    if (g_tray != nullptr && message == g_tray->created && message != 0) {
        g_tray->restarted = true; // Not here: this may arrive while something is passed on
        return 0;
    }
    return DefWindowProcW(window, message, wparam, lparam);
}

// That of the desktop's process. Other bars may stand in for it too, and passing on to each other would never end.
static HWND find_real(void) {
    DWORD own = GetCurrentProcessId(), shell = 0, owner = 0;
    HWND  first = nullptr;
    GetWindowThreadProcessId(GetShellWindow(), &shell);
    for (HWND window = nullptr; (window = FindWindowExW(nullptr, window, TRAY_CLASS, nullptr)) != nullptr;) {
        GetWindowThreadProcessId(window, &owner);
        if (owner == shell && owner != own) {
            return window;
        }
        first = first == nullptr && owner != own ? window : first;
    }
    return shell == 0 ? first : nullptr;
}

static void CALLBACK shell_moved(HWINEVENTHOOK, DWORD, HWND, LONG, LONG, DWORD, DWORD) {
    if (g_tray != nullptr) {
        come_first(g_tray);
    }
}

static BOOL CALLBACK ask(HWND window, LPARAM created) {
    DWORD owner = 0;
    GetWindowThreadProcessId(window, &owner);
    if (owner != GetCurrentProcessId()) { // Brim would build its bars again
        SendNotifyMessageW(window, (UINT)created, 0, 0);
    }
    return TRUE;
}

static void attach(Tray *tray) {
    DWORD process = 0;
    tray->real    = find_real();
    if (tray->real == nullptr) {
        return; // Windows says when it is there
    }
    GetWindowThreadProcessId(tray->real, &process);
    tray->shell    = OpenProcess(SYNCHRONIZE, FALSE, process);
    tray->hook     = SetWinEventHook(EVENT_OBJECT_SHOW, EVENT_OBJECT_REORDER, nullptr, shell_moved, process, 0,
                                     WINEVENT_OUTOFCONTEXT);
    tray->stand_in = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, TRAY_CLASS, L"", WS_POPUP, 0, 0, 0, 0, nullptr,
                                     nullptr, GetModuleHandleW(nullptr), nullptr);
    if (tray->stand_in != nullptr) {
        ChangeWindowMessageFilterEx(tray->stand_in, WM_COPYDATA, MSGFLT_ALLOW, nullptr); // As the real one does
        tray->asked       = false;
        tray->attached_ms = tray->first_ms = GetTickCount64();
        come_first(tray);
    }
}

// Programs announce their icons again when they hear that the tray has started. After a real start they hear it twice,
// because some have answered before we were there. What they send while the taskbar is in front would be lost, so this
// waits until that is over. Returns how long that may take.
static DWORD ask_when_calm(Tray *tray) {
    uint64_t now = GetTickCount64();
    if (tray->stand_in == nullptr || tray->asked) {
        return INFINITE;
    }
    uint64_t calm = tray->first_ms + CALM_MS, last = tray->attached_ms + CALM_MAX_MS;
    uint64_t when = calm < last ? calm : last;
    if (now < when) {
        return (DWORD)(when - now);
    }
    tray->asked = true;
    EnumWindows(ask, (LPARAM)tray->created);
    return INFINITE;
}

static void detach(Tray *tray) {
    HWND window    = tray->stand_in;
    tray->stand_in = nullptr;
    tray->real     = nullptr;
    if (window != nullptr) {
        DestroyWindow(window);
    }
    if (tray->hook != nullptr) {
        UnhookWinEvent(tray->hook);
        tray->hook = nullptr;
    }
    if (tray->shell != nullptr) {
        CloseHandle(tray->shell);
        tray->shell = nullptr;
    }
}

static void forget_icons(Tray *tray) {
    AcquireSRWLockExclusive(&g_lock);
    tray->news        = tray->news || tray->table.count > 0;
    tray->table.count = 0;
    drop_pixels(tray);
    ReleaseSRWLockExclusive(&g_lock);
}

// Returns how long there is until the next news may be told
static DWORD tell_news(Tray *tray) {
    uint64_t now = GetTickCount64();
    if (!tray->news) {
        return INFINITE;
    }
    if (now - tray->told_ms < NEWS_MS) {
        return (DWORD)(tray->told_ms + NEWS_MS - now);
    }
    tray->news    = false;
    tray->told_ms = now;
    PostMessageW(tray->window, tray->message, tray->wparam, 0);
    return INFINITE;
}

static void follow(Tray *tray) {
    for (;;) {
        HANDLE handles[3] = { tray->stop };
        DWORD  count = 1, pins = 0, shell = 0;
        if (tray->pins_changed != nullptr) {
            pins             = count;
            handles[count++] = tray->pins_changed;
        }
        if (tray->shell != nullptr) {
            shell            = count;
            handles[count++] = tray->shell;
        }
        DWORD calm = ask_when_calm(tray), news = tell_news(tray);
        DWORD ready =
            MsgWaitForMultipleObjectsEx(count, handles, calm < news ? calm : news, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
        if (ready == WAIT_OBJECT_0 || ready == WAIT_FAILED) {
            return;
        }
        if (pins != 0 && ready == WAIT_OBJECT_0 + pins) {
            check_pins(tray);
        } else if (shell != 0 && ready == WAIT_OBJECT_0 + shell) {
            // The next one could take our window for that of a shell that runs already
            detach(tray);
            forget_icons(tray);
        }
        MSG message;
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
            DispatchMessageW(&message);
        }
        if (tray->restarted) {
            tray->restarted = false;
            if (tray->real == nullptr || tray->real != find_real()) { // Windows also says so after a change of scaling
                detach(tray);
                attach(tray);
            }
        }
    }
}

static DWORD WINAPI run(void *context) {
    static const wchar_t LISTENER[] = L"BrimTray";
    Tray                *tray       = context;
    HINSTANCE            instance   = GetModuleHandleW(nullptr);
    RegisterClassW(&(WNDCLASSW){ .lpfnWndProc = stand_in_proc, .hInstance = instance, .lpszClassName = TRAY_CLASS });
    RegisterClassW(&(WNDCLASSW){ .lpfnWndProc = listener_proc, .hInstance = instance, .lpszClassName = LISTENER });
    tray->created = RegisterWindowMessageW(L"TaskbarCreated");
    // A top-level window, because message-only windows do not get that message
    tray->listener =
        CreateWindowExW(WS_EX_TOOLWINDOW, LISTENER, L"", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, instance, nullptr);
    if (RegOpenKeyExW(HKEY_CURRENT_USER, PINS_KEY, 0, KEY_READ, &tray->pins_key) != ERROR_SUCCESS) {
        tray->pins_key = nullptr; // Windows 10 keeps the pins where nobody can read them
    }
    tray->pins_changed = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    check_pins(tray);
    attach(tray);
    follow(tray);
    detach(tray);
    DestroyWindow(tray->listener);
    if (tray->pins_key != nullptr) {
        RegCloseKey(tray->pins_key); // Sets the event for the last time
    }
    if (tray->pins_changed != nullptr) {
        CloseHandle(tray->pins_changed);
    }
    return 0;
}

Tray *tray_open(HWND window, UINT message, WPARAM wparam) {
    Tray *tray = g_tray == nullptr ? calloc(1, sizeof(Tray)) : nullptr;
    if (tray == nullptr) {
        return nullptr;
    }
    tray->window  = window;
    tray->message = message;
    tray->wparam  = wparam;
    tray->stop    = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    AcquireSRWLockExclusive(&g_lock);
    g_tray = tray;
    ReleaseSRWLockExclusive(&g_lock);
    tray->thread = tray->stop != nullptr ? CreateThread(nullptr, 0, run, tray, 0, nullptr) : nullptr;
    if (tray->thread == nullptr) {
        tray_close(tray);
        return nullptr;
    }
    return tray;
}

void tray_close(Tray *tray) {
    if (tray == nullptr) {
        return;
    }
    if (tray->thread != nullptr) {
        SetEvent(tray->stop);
        WaitForSingleObject(tray->thread, INFINITE); // It never waits for this thread, and passing on has a limit
        CloseHandle(tray->thread);
    }
    if (tray->stop != nullptr) {
        CloseHandle(tray->stop);
    }
    AcquireSRWLockExclusive(&g_lock);
    g_tray            = nullptr;
    tray->table.count = 0;
    drop_pixels(tray);
    ReleaseSRWLockExclusive(&g_lock);
    free(tray);
}

static bool is_window(HWND window) {
    return IsWindow(window);
}

size_t tray_list(TrayIcon *icons, size_t max) {
    size_t count = 0;
    if (g_tray == nullptr) {
        return 0;
    }
    AcquireSRWLockExclusive(&g_lock);
    if (tray_table_prune(&g_tray->table, is_window)) { // Programs that crashed did not say goodbye
        drop_pixels(g_tray);
    }
    for (size_t i = 0; i < g_tray->table.count && count < max; i++) {
        const TrayIcon *icon = &g_tray->table.icons[i];
        if (!icon->hidden && !tray_is_system(&icon->guid)) {
            icons[count++] = *icon;
        }
    }
    ReleaseSRWLockExclusive(&g_lock);
    for (size_t i = 0; i < count; i++) {
        if (icons[i].name[0] == '\0') {
            icons[i].name[foreground_app(icons[i].window, icons[i].name, TRAY_NAME_CAP - 1)] = '\0';
        }
    }
    return count;
}

void tray_click(uint32_t id, TrayAction action, POINT at) {
    static uint32_t last_id; // Of the last left click, or 0 if that was the second of two
    static uint64_t last_ms;
    TrayIcon        icon = {};
    TrayMessage     messages[TRAY_MAX_MESSAGES];
    DWORD           process = 0;
    if (g_tray == nullptr) {
        return;
    }
    AcquireSRWLockShared(&g_lock);
    for (size_t i = 0; i < g_tray->table.count; i++) {
        icon = g_tray->table.icons[i].id == id ? g_tray->table.icons[i] : icon;
    }
    ReleaseSRWLockShared(&g_lock);
    if (icon.id == 0 || !IsWindow(icon.window)) {
        return;
    }
    uint64_t now   = GetTickCount64();
    bool     twice = action == TRAY_LEFT && id == last_id && now - last_ms <= GetDoubleClickTime();
    last_id        = action == TRAY_LEFT && !twice ? id : 0;
    last_ms        = now;
    GetWindowThreadProcessId(icon.window, &process);
    AllowSetForegroundWindow(process); // Or its menu would not close by a click elsewhere
    size_t count = tray_messages(&icon, action, twice, at, messages);
    for (size_t i = 0; i < count; i++) {
        PostMessageW(icon.window, icon.callback, messages[i].wparam, messages[i].lparam);
    }
}

bool tray_picture(uint32_t id, unsigned picture, Arena *arena, TrayPixels *out) {
    AcquireSRWLockShared(&g_lock);
    const Pixels *pixels = g_tray != nullptr && id != 0 ? find_pixels(g_tray, id) : nullptr;
    bool          found  = pixels != nullptr && pixels->picture == picture;
    if (found) {
        size_t size = (size_t)pixels->width * (size_t)pixels->height * 4;
        *out        = (TrayPixels){ (uint32_t)pixels->width, (uint32_t)pixels->height,
                                    str_view(memcpy(arena_new(arena, char, size), pixels->data, size), size) };
    }
    ReleaseSRWLockShared(&g_lock);
    return found;
}
