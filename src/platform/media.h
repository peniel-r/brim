#ifndef BRIM_MEDIA_H
#define BRIM_MEDIA_H

#include <windows.h>

// What the program that Windows' own media controls belong to is playing

typedef struct Media Media; // A watch for changes

typedef struct {
    char title[256]; // UTF-8, shortened to fit
    char artist[256];
    bool playing;
} MediaState;

typedef enum { MEDIA_NONE, MEDIA_TOGGLE, MEDIA_NEXT, MEDIA_PREVIOUS } MediaCommand;

// Sends `message` with `wparam` to `window` when something changes. nullptr on failure; having nothing
// to play is not one. The first call starts a thread that stays until the program ends.
Media *media_open(HWND window, UINT message, WPARAM wparam);
void   media_close(Media *media); // Accepts nullptr. No message is sent afterwards

// For use while there is a watch
bool media_get(MediaState *state); // False if there is nothing to play
void media_send(MediaCommand command);

#endif
