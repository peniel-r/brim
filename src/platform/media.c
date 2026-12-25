#include "platform/media.h"

#include "platform/winrt.h"

#include <stdlib.h>
#include <string.h>

// The header of the Windows SDK has it only for C++
HRESULT WINAPI CreateStreamOverRandomAccessStream(IUnknown *source, REFIID id, void **stream);

// The parts of Windows.Media.Control that are used here, which the headers of our compilers lack.
// All members of a table have to be there in this order; `unused` ones stand for those not called.

typedef struct Properties Properties;
typedef struct Playback   Playback;
typedef struct Session    Session;
typedef struct Manager    Manager;
typedef struct Statics    Statics;
typedef struct Reference  Reference;

struct Reference { // IRandomAccessStreamReference
    const struct {
        INSPECTABLE(Reference);
        HRESULT(WINAPI *OpenReadAsync)(Reference *, Operation **);
    } *lpVtbl;
};

struct Properties {
    const struct {
        INSPECTABLE(Properties);
        HRESULT(WINAPI *get_Title)(Properties *, HSTRING *);
        void *unused[2];
        HRESULT(WINAPI *get_Artist)(Properties *, HSTRING *);
        void *unused_album[5];
        HRESULT(WINAPI *get_Thumbnail)(Properties *, Reference **);
    } *lpVtbl;
};

struct Playback {
    const struct {
        INSPECTABLE(Playback);
        void *unused_controls;
        HRESULT(WINAPI *get_PlaybackStatus)(Playback *, int *);
    } *lpVtbl;
};

struct Session {
    const struct {
        INSPECTABLE(Session);
        void *unused_source;
        HRESULT(WINAPI *TryGetMediaPropertiesAsync)(Session *, Operation **);
        void *unused_timeline;
        HRESULT(WINAPI *GetPlaybackInfo)(Session *, Playback **);
        void *unused_play_to_rewind[6];
        HRESULT(WINAPI *TrySkipNextAsync)(Session *, Operation **);
        HRESULT(WINAPI *TrySkipPreviousAsync)(Session *, Operation **);
        void *unused_channels[2];
        HRESULT(WINAPI *TryTogglePlayPauseAsync)(Session *, Operation **);
        void *unused_modes[4];
        void *unused_timeline_changed[2];
        HRESULT(WINAPI *add_PlaybackInfoChanged)(Session *, Delegate *, Token *);
        HRESULT(WINAPI *remove_PlaybackInfoChanged)(Session *, Token);
        HRESULT(WINAPI *add_MediaPropertiesChanged)(Session *, Delegate *, Token *);
        HRESULT(WINAPI *remove_MediaPropertiesChanged)(Session *, Token);
    } *lpVtbl;
};

struct Manager {
    const struct {
        INSPECTABLE(Manager);
        HRESULT(WINAPI *GetCurrentSession)(Manager *, Session **);
        void *unused_sessions;
        HRESULT(WINAPI *add_CurrentSessionChanged)(Manager *, Delegate *, Token *);
        HRESULT(WINAPI *remove_CurrentSessionChanged)(Manager *, Token);
    } *lpVtbl;
};

struct Statics {
    const struct {
        INSPECTABLE(Statics);
        HRESULT(WINAPI *RequestAsync)(Statics *, Operation **);
    } *lpVtbl;
};

static const wchar_t MANAGER_CLASS[] = L"Windows.Media.Control.GlobalSystemMediaTransportControlsSessionManager";
static const GUID    STATICS_ID = { 0x2050c4ee, 0x11a0, 0x57de, { 0xae, 0xd7, 0xc9, 0x7c, 0x70, 0x33, 0x82, 0x45 } };

struct Media {
    Media *next;
    HWND   window;
    UINT   message;
    WPARAM wparam;
};

// One thread serves all watches and stays until the program ends: Windows loses about 3 KB each time
// the manager is requested, which would add up over many reloads.
static struct {
    SRWLOCK       lock; // Guards everything but `command`
    Media        *watches;
    bool          running;
    bool          present;
    MediaState    state;
    char         *cover; // The file with the picture of state.cover, or of the last one that had one
    size_t        cover_size;
    unsigned      covers; // How many there were
    bool          wants_cover;
    HANDLE        commanded;
    volatile LONG command;
} g_media;

constexpr size_t MAX_COVER_BYTES = 8 * 1024 * 1024;

static void publish(bool present, const MediaState *state) {
    AcquireSRWLockExclusive(&g_media.lock);
    if (present != g_media.present || memcmp(state, &g_media.state, sizeof(*state)) != 0) {
        g_media.present = present;
        g_media.state   = *state;
        for (const Media *watch = g_media.watches; watch != nullptr; watch = watch->next) {
            PostMessageW(watch->window, watch->message, watch->wparam, 0);
        }
    }
    ReleaseSRWLockExclusive(&g_media.lock);
}

// Keeps the file, which is not empty, and returns its number
static unsigned keep_cover(char *file, size_t size) {
    AcquireSRWLockExclusive(&g_media.lock);
    if (size == g_media.cover_size && memcmp(file, g_media.cover, size) == 0) { // Every change asks for it again
        free(file);
    } else {
        free(g_media.cover);
        g_media.cover      = file;
        g_media.cover_size = size;
        g_media.covers++;
    }
    unsigned number = g_media.covers;
    ReleaseSRWLockExclusive(&g_media.lock);
    return number;
}

static unsigned read_stream(IStream *stream) {
    STATSTG about = {};
    if (FAILED(stream->lpVtbl->Stat(stream, &about, STATFLAG_NONAME)) || about.cbSize.QuadPart == 0 ||
        about.cbSize.QuadPart > MAX_COVER_BYTES) {
        return 0;
    }
    size_t size = (size_t)about.cbSize.QuadPart, used = 0;
    char  *file = malloc(size);
    while (file != nullptr && used < size) {
        ULONG count = 0;
        if (FAILED(stream->lpVtbl->Read(stream, file + used, (ULONG)(size - used), &count)) || count == 0) {
            free(file);
            return 0;
        }
        used += count;
    }
    return file != nullptr ? keep_cover(file, size) : 0;
}

static unsigned read_cover(Properties *properties) {
    static const GUID STREAM_ID = { 0x0000000c, 0x0000, 0x0000, { 0xc0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46 } };
    Reference        *reference = nullptr;
    Operation        *operation = nullptr;
    IUnknown         *source    = nullptr;
    IStream          *stream    = nullptr;
    unsigned          number    = 0;
    if (SUCCEEDED(properties->lpVtbl->get_Thumbnail(properties, &reference)) && reference != nullptr &&
        SUCCEEDED(reference->lpVtbl->OpenReadAsync(reference, &operation)) && winrt_finish(operation, &source) &&
        source != nullptr && SUCCEEDED(CreateStreamOverRandomAccessStream(source, &STREAM_ID, (void **)&stream))) {
        number = read_stream(stream);
    }
    RELEASE(stream);
    RELEASE(source);
    RELEASE(reference);
    return number;
}

static bool wants_cover(void) {
    AcquireSRWLockShared(&g_media.lock);
    bool wants = g_media.wants_cover;
    ReleaseSRWLockShared(&g_media.lock);
    return wants;
}

static void read_session(Session *session) {
    MediaState  state;
    Operation  *operation  = nullptr;
    Properties *properties = nullptr;
    Playback   *playback   = nullptr;
    HSTRING     text       = nullptr;
    int         status     = 0;
    memset(&state, 0, sizeof(state)); // Compared with memcmp
    if (session != nullptr && SUCCEEDED(session->lpVtbl->TryGetMediaPropertiesAsync(session, &operation)) &&
        winrt_finish(operation, &properties) && properties != nullptr) {
        if (SUCCEEDED(properties->lpVtbl->get_Title(properties, &text))) {
            winrt_take_text(text, state.title, sizeof(state.title));
        }
        if (SUCCEEDED(properties->lpVtbl->get_Artist(properties, &text))) {
            winrt_take_text(text, state.artist, sizeof(state.artist));
        }
        state.cover = wants_cover() ? read_cover(properties) : 0;
        RELEASE(properties);
    }
    if (session != nullptr && SUCCEEDED(session->lpVtbl->GetPlaybackInfo(session, &playback)) && playback != nullptr) {
        constexpr int PLAYING = 4;
        state.playing         = SUCCEEDED(playback->lpVtbl->get_PlaybackStatus(playback, &status)) && status == PLAYING;
        RELEASE(playback);
    }
    publish(state.title[0] != '\0', &state);
}

static void run_command(Session *session, MediaCommand command) {
    Operation *operation = nullptr;
    if (session == nullptr) {
        return;
    }
    if (command == MEDIA_TOGGLE) {
        session->lpVtbl->TryTogglePlayPauseAsync(session, &operation);
    } else if (command == MEDIA_NEXT) {
        session->lpVtbl->TrySkipNextAsync(session, &operation);
    } else {
        session->lpVtbl->TrySkipPreviousAsync(session, &operation);
    }
    RELEASE(operation); // Its result shows as a change
}

static void follow(Manager *manager, Delegate *switched, Delegate *changed) {
    Session *session        = nullptr;
    Token    playback_token = 0, properties_token = 0;
    HANDLE   handles[] = { g_media.commanded, switched->event, changed->event };
    SetEvent(switched->event); // Starts with the current session
    for (;;) {
        DWORD ready = WaitForMultipleObjects(3, handles, FALSE, INFINITE);
        if (ready == WAIT_OBJECT_0) {
            MediaCommand command = (MediaCommand)InterlockedExchange(&g_media.command, MEDIA_NONE);
            if (command != MEDIA_NONE) {
                run_command(session, command);
                continue;
            }
        }
        if (ready == WAIT_OBJECT_0 + 1) {
            if (session != nullptr) {
                session->lpVtbl->remove_PlaybackInfoChanged(session, playback_token);
                session->lpVtbl->remove_MediaPropertiesChanged(session, properties_token);
                RELEASE(session);
            }
            if (SUCCEEDED(manager->lpVtbl->GetCurrentSession(manager, &session)) && session != nullptr) {
                session->lpVtbl->add_PlaybackInfoChanged(session, changed, &playback_token);
                session->lpVtbl->add_MediaPropertiesChanged(session, changed, &properties_token);
            }
        } else if (ready != WAIT_OBJECT_0 && ready != WAIT_OBJECT_0 + 2) {
            break; // Cannot happen unless a handle is damaged
        }
        read_session(session);
    }
    RELEASE(session);
}
static Manager *request_manager(void) {
    Statics   *statics   = winrt_factory(MANAGER_CLASS, &STATICS_ID);
    Operation *operation = nullptr;
    Manager   *manager   = nullptr;
    if (statics != nullptr && SUCCEEDED(statics->lpVtbl->RequestAsync(statics, &operation)) &&
        !winrt_finish(operation, &manager)) {
        manager = nullptr;
    }
    RELEASE(statics);
    return manager;
}
static DWORD WINAPI run(void *) {
    if (SUCCEEDED(RoInitialize(RO_INIT_MULTITHREADED))) {
        Manager  *manager  = request_manager();
        Delegate *switched = winrt_delegate();
        Delegate *changed  = winrt_delegate();
        Token     token    = 0;
        if (manager != nullptr && switched != nullptr && changed != nullptr &&
            SUCCEEDED(manager->lpVtbl->add_CurrentSessionChanged(manager, switched, &token))) {
            follow(manager, switched, changed);
            manager->lpVtbl->remove_CurrentSessionChanged(manager, token);
        }
        RELEASE(changed);
        RELEASE(switched);
        RELEASE(manager);
        RoUninitialize();
    }
    AcquireSRWLockExclusive(&g_media.lock);
    g_media.running = false; // The next media_open tries again
    ReleaseSRWLockExclusive(&g_media.lock);
    return 0;
}

static bool start(void) {
    if (g_media.commanded == nullptr) {
        g_media.commanded = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    }
    HANDLE thread = g_media.commanded != nullptr ? CreateThread(nullptr, 0, run, nullptr, 0, nullptr) : nullptr;
    if (thread == nullptr) {
        return false;
    }
    CloseHandle(thread);
    return true;
}

Media *media_open(HWND window, UINT message, WPARAM wparam) {
    Media *watch = calloc(1, sizeof(Media));
    if (watch == nullptr) {
        return nullptr;
    }
    AcquireSRWLockExclusive(&g_media.lock);
    g_media.running = g_media.running || start();
    bool running    = g_media.running;
    if (running) {
        *watch          = (Media){ .next = g_media.watches, .window = window, .message = message, .wparam = wparam };
        g_media.watches = watch;
    }
    ReleaseSRWLockExclusive(&g_media.lock);
    if (!running) {
        free(watch);
        return nullptr;
    }
    return watch;
}

void media_close(Media *watch) {
    AcquireSRWLockExclusive(&g_media.lock);
    for (Media **link = &g_media.watches; *link != nullptr; link = &(*link)->next) {
        if (*link == watch) {
            *link = watch->next;
            free(watch);
            break;
        }
    }
    if (g_media.watches == nullptr) {
        free(g_media.cover);
        g_media.cover       = nullptr;
        g_media.cover_size  = 0;
        g_media.state.cover = 0;
        g_media.wants_cover = false;
    }
    ReleaseSRWLockExclusive(&g_media.lock);
}

bool media_get(MediaState *state) {
    AcquireSRWLockShared(&g_media.lock);
    bool present = g_media.present;
    *state       = g_media.state;
    ReleaseSRWLockShared(&g_media.lock);
    return present;
}

void media_want_cover(void) {
    AcquireSRWLockExclusive(&g_media.lock);
    bool wanted         = g_media.wants_cover;
    g_media.wants_cover = true;
    ReleaseSRWLockExclusive(&g_media.lock);
    if (!wanted && g_media.commanded != nullptr) {
        SetEvent(g_media.commanded); // Without a command: reads everything again
    }
}

bool media_cover(unsigned number, Arena *arena, String *file) {
    AcquireSRWLockShared(&g_media.lock);
    bool found = number != 0 && number == g_media.covers && g_media.cover != nullptr;
    if (found) {
        *file = str_view(memcpy(arena_new(arena, char, g_media.cover_size), g_media.cover, g_media.cover_size),
                         g_media.cover_size);
    }
    ReleaseSRWLockShared(&g_media.lock);
    return found;
}

bool media_is_cover(String name) {
    constexpr size_t LENGTH = sizeof(MEDIA_COVER) - 1;
    return name.length >= LENGTH && memcmp(name.data, MEDIA_COVER, LENGTH) == 0;
}

unsigned media_cover_number(String name) {
    unsigned number = 0;
    for (size_t i = sizeof(MEDIA_COVER); media_is_cover(name) && i < name.length; i++) { // After "/"
        number = name.data[i] >= '0' && name.data[i] <= '9' ? number * 10 + (unsigned)(name.data[i] - '0') : 0;
    }
    return number;
}

void media_send(MediaCommand command) {
    if (g_media.commanded != nullptr && command != MEDIA_NONE) {
        InterlockedExchange(&g_media.command, (LONG)command);
        SetEvent(g_media.commanded);
    }
}
