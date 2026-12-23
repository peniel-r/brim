#ifndef BRIM_FEED_H
#define BRIM_FEED_H

#include "base/text.h"

#include <windows.h>

// Follows a program that sends a line on its named pipe whenever something changes. A thread of its
// own waits for the lines and connects again when the program restarts.
typedef struct Feed Feed;

typedef struct {
    const wchar_t *pipe_name;
    String         request; // Sent after connecting, including the line break
    HWND           window;  // Gets `message` with `wparam` when feed_lock would return something new
    UINT           message;
    WPARAM         wparam;
} FeedOptions;

Feed *feed_open(const FeedOptions *options); // nullptr on failure
void  feed_close(Feed *feed);                // Accepts nullptr. No message is sent afterwards

// The latest line, or no text while not connected. It is a view that is valid until feed_unlock.
String feed_lock(Feed *feed);
void   feed_unlock(Feed *feed);

#endif
