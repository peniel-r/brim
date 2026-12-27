#ifndef BRIM_SERVICE_H
#define BRIM_SERVICE_H

#include "platform/audio.h"

#include <windows.h>

// What Windows and Brim itself report. Each source runs once, while anybody uses it, however many
// widgets, panels and scripts do. Only for the main thread.

typedef enum {
    SERVICE_AUDIO,
    SERVICE_MEDIA,
    SERVICE_NETWORK,
    SERVICE_NOTIFICATIONS,
    SERVICE_FOREGROUND,
    SERVICE_TRAY,    // Tests must not use it; see tray.h
    SERVICE_POWER,   // The next two have no source: service_notify tells of news
    SERVICE_WEATHER, // For a new answer to any weather widget
    SERVICE_COUNT
} ServiceKind;

typedef struct Service Service; // One use of a source

// Sends `message` with `wparam` to `window` when there is news. nullptr on failure.
Service *service_open(ServiceKind kind, HWND window, UINT message, WPARAM wparam);
void     service_close(Service *service); // Accepts nullptr. A message may still be on its way

void service_notify(ServiceKind kind); // Tells everybody who uses it

Audio   *service_audio(void);         // nullptr while nobody uses it
unsigned service_notifications(void); // How many wait; 0 while nobody uses it

#endif
