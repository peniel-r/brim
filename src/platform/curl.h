#ifndef BRIM_CURL_H
#define BRIM_CURL_H

#include <stddef.h>

// Gets a text from the web with the curl.exe that is part of Windows, so Brim itself needs no network
// code. Waits for up to 20 seconds: not for the main thread. `url` must be made of characters that
// need no escaping. False if there is no answer, or if it has `cap` bytes
// or more. An answer that reports an error is one too.
bool curl_get(const char *url, char *text, size_t cap, size_t *length);

#endif
