#ifndef BRIM_AUDIO_H
#define BRIM_AUDIO_H

#include <windows.h>

// The volume of the default output device. Use it from one thread that has initialized COM.
typedef struct Audio Audio;

typedef struct {
    float level; // 0 to 1
    bool  muted;
} AudioState;

// Sends `message` with `wparam` to `window` when the volume or the default device changes.
// nullptr on failure; a missing device is not one.
Audio *audio_open(HWND window, UINT message, WPARAM wparam);
void   audio_close(Audio *audio); // Accepts nullptr

bool audio_get(Audio *audio, AudioState *state); // False without a device
void audio_set(Audio *audio, AudioState state);

#endif
