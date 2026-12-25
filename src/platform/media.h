#ifndef BRIM_MEDIA_H
#define BRIM_MEDIA_H

#include "base/text.h"

#include <windows.h>

// What the program that Windows' own media controls belong to is playing

typedef struct Media Media; // A watch for changes

typedef struct {
    char     title[256]; // UTF-8, shortened to fit
    char     artist[256];
    bool     playing;
    unsigned cover; // The number of the picture of what is playing; 0 without one. Another picture has another number
} MediaState;

typedef enum { MEDIA_NONE, MEDIA_TOGGLE, MEDIA_NEXT, MEDIA_PREVIOUS } MediaCommand;

// Sends `message` with `wparam` to `window` when something changes. nullptr on failure; having nothing
// to play is not one. The first call starts a thread that stays until the program ends.
Media *media_open(HWND window, UINT message, WPARAM wparam);
void   media_close(Media *media); // Accepts nullptr. No message is sent afterwards

// For use while there is a watch
bool media_get(MediaState *state); // False if there is nothing to play
void media_send(MediaCommand command);

// Covers cost memory and time, so they are only read from the first call of this on, until the last watch is closed
void media_want_cover(void);
// Copies the file of the current cover, such as a PNG. False if that has another number. For any thread.
bool media_cover(unsigned number, Arena *arena, String *file);

// The name that a cover has where a picture can be shown. Without a number: whatever is playing
#define MEDIA_COVER "media:cover"
bool     media_is_cover(String name);
unsigned media_cover_number(String name); // 0 if it has none

#endif
