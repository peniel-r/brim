#define COBJMACROS
#define INITGUID // This file holds the definitions of the interface IDs
#include "platform/audio.h"

#include <endpointvolume.h>
#include <mmdeviceapi.h>
#include <stddef.h>
#include <stdlib.h>

// Windows calls the two interfaces below on threads of its own. They only post a message; everything
// else happens on the thread that opened the object.
struct Audio {
    IAudioEndpointVolumeCallback volume_events;
    IMMNotificationClient        device_events;
    volatile LONG                references;
    volatile LONG                device_changed;
    HWND                         window;
    UINT                         message;
    WPARAM                       wparam;
    IMMDeviceEnumerator         *devices;
    IAudioEndpointVolume        *endpoint; // nullptr without a device
};

static void notify(const Audio *audio) {
    PostMessageW(audio->window, audio->message, audio->wparam, 0);
}

static ULONG add_reference(Audio *audio) {
    return (ULONG)InterlockedIncrement(&audio->references);
}

static ULONG release(Audio *audio) {
    LONG left = InterlockedDecrement(&audio->references);
    if (left == 0) {
        free(audio);
    }
    return (ULONG)left;
}

static HRESULT query(Audio *audio, REFIID wanted, REFIID own, void *self, void **out) {
    if (!IsEqualIID(wanted, own) && !IsEqualIID(wanted, &IID_IUnknown)) {
        *out = nullptr;
        return E_NOINTERFACE;
    }
    add_reference(audio);
    *out = self;
    return S_OK;
}

static Audio *from_volume(IAudioEndpointVolumeCallback *self) {
    return (Audio *)((char *)self - offsetof(Audio, volume_events));
}
static HRESULT WINAPI volume_query(IAudioEndpointVolumeCallback *self, REFIID id, void **out) {
    return query(from_volume(self), id, &IID_IAudioEndpointVolumeCallback, self, out);
}
static ULONG WINAPI volume_add_reference(IAudioEndpointVolumeCallback *self) {
    return add_reference(from_volume(self));
}
static ULONG WINAPI volume_release(IAudioEndpointVolumeCallback *self) {
    return release(from_volume(self));
}
static HRESULT WINAPI volume_changed(IAudioEndpointVolumeCallback *self, AUDIO_VOLUME_NOTIFICATION_DATA *) {
    notify(from_volume(self));
    return S_OK;
}
static IAudioEndpointVolumeCallbackVtbl g_volume_events = {
    .QueryInterface = volume_query,
    .AddRef         = volume_add_reference,
    .Release        = volume_release,
    .OnNotify       = volume_changed,
};

static Audio *from_device(IMMNotificationClient *self) {
    return (Audio *)((char *)self - offsetof(Audio, device_events));
}
static HRESULT WINAPI device_query(IMMNotificationClient *self, REFIID id, void **out) {
    return query(from_device(self), id, &IID_IMMNotificationClient, self, out);
}
static ULONG WINAPI device_add_reference(IMMNotificationClient *self) {
    return add_reference(from_device(self));
}
static ULONG WINAPI device_release(IMMNotificationClient *self) {
    return release(from_device(self));
}
static HRESULT WINAPI device_state(IMMNotificationClient *, LPCWSTR, DWORD) {
    return S_OK;
}
static HRESULT WINAPI device_added(IMMNotificationClient *, LPCWSTR) {
    return S_OK;
}
static HRESULT WINAPI device_removed(IMMNotificationClient *, LPCWSTR) {
    return S_OK;
}
static HRESULT WINAPI device_default(IMMNotificationClient *self, EDataFlow flow, ERole role, LPCWSTR) {
    if (flow == eRender && role == eMultimedia) {
        Audio *audio = from_device(self);
        InterlockedExchange(&audio->device_changed, 1);
        notify(audio);
    }
    return S_OK;
}
static HRESULT WINAPI device_property(IMMNotificationClient *, LPCWSTR, const PROPERTYKEY) {
    return S_OK;
}
static IMMNotificationClientVtbl g_device_events = {
    .QueryInterface         = device_query,
    .AddRef                 = device_add_reference,
    .Release                = device_release,
    .OnDeviceStateChanged   = device_state,
    .OnDeviceAdded          = device_added,
    .OnDeviceRemoved        = device_removed,
    .OnDefaultDeviceChanged = device_default,
    .OnPropertyValueChanged = device_property,
};

static void detach(Audio *audio) {
    if (audio->endpoint != nullptr) {
        IAudioEndpointVolume_UnregisterControlChangeNotify(audio->endpoint, &audio->volume_events);
        IAudioEndpointVolume_Release(audio->endpoint);
        audio->endpoint = nullptr;
    }
}

static void attach(Audio *audio) {
    IMMDevice *device = nullptr;
    detach(audio);
    if (FAILED(IMMDeviceEnumerator_GetDefaultAudioEndpoint(audio->devices, eRender, eMultimedia, &device))) {
        return;
    }
    if (FAILED(IMMDevice_Activate(device, &IID_IAudioEndpointVolume, CLSCTX_INPROC_SERVER, nullptr,
                                  (void **)&audio->endpoint))) {
        audio->endpoint = nullptr;
    } else {
        IAudioEndpointVolume_RegisterControlChangeNotify(audio->endpoint, &audio->volume_events);
    }
    IMMDevice_Release(device);
}

Audio *audio_open(HWND window, UINT message, WPARAM wparam) {
    Audio *audio = calloc(1, sizeof(Audio));
    if (audio == nullptr) {
        return nullptr;
    }
    audio->volume_events.lpVtbl = &g_volume_events;
    audio->device_events.lpVtbl = &g_device_events;
    audio->references           = 1;
    audio->device_changed       = 1; // Attaches on first use
    audio->window               = window;
    audio->message              = message;
    audio->wparam               = wparam;
    if (FAILED(CoCreateInstance(&CLSID_MMDeviceEnumerator, nullptr, CLSCTX_INPROC_SERVER, &IID_IMMDeviceEnumerator,
                                (void **)&audio->devices))) {
        free(audio);
        return nullptr;
    }
    IMMDeviceEnumerator_RegisterEndpointNotificationCallback(audio->devices, &audio->device_events);
    return audio;
}

void audio_close(Audio *audio) {
    if (audio == nullptr) {
        return;
    }
    detach(audio);
    IMMDeviceEnumerator_UnregisterEndpointNotificationCallback(audio->devices, &audio->device_events);
    IMMDeviceEnumerator_Release(audio->devices);
    release(audio); // A call that is still running holds a reference
}

bool audio_get(Audio *audio, AudioState *state) {
    if (InterlockedExchange(&audio->device_changed, 0) != 0) {
        attach(audio);
    }
    BOOL muted = FALSE;
    *state     = (AudioState){};
    if (audio->endpoint == nullptr ||
        FAILED(IAudioEndpointVolume_GetMasterVolumeLevelScalar(audio->endpoint, &state->level)) ||
        FAILED(IAudioEndpointVolume_GetMute(audio->endpoint, &muted))) {
        return false;
    }
    state->muted = muted;
    return true;
}

void audio_set(Audio *audio, AudioState state) {
    if (audio->endpoint != nullptr) {
        float level = state.level < 0 ? 0 : state.level > 1 ? 1 : state.level;
        IAudioEndpointVolume_SetMasterVolumeLevelScalar(audio->endpoint, level, nullptr);
        IAudioEndpointVolume_SetMute(audio->endpoint, state.muted, nullptr);
    }
}
