#ifndef BRIM_CURL_H
#define BRIM_CURL_H

#include "platform/program.h"

// Gets texts from the web with the curl.exe that is part of Windows, so Brim itself needs no network
// code. Both wait for up to 20 seconds: not for the main thread.

// `url` must be made of characters that need no escaping. False if there is no answer, or if it has `cap` bytes
// or more. An answer that reports an error is one too.
bool curl_get(const char *url, char *text, size_t cap, size_t *length);

bool curl_accepts(String url); // Whether curl_fetch can use it: http or https, without spaces and quotes

// For addresses that the user chooses. Follows up to five redirects, only to https. Sets `status` to that of HTTP,
// or 0 without an answer. Release the text of the result.
void curl_fetch(String url, HANDLE stop, size_t max, ProgramResult *result, int *status);

#endif
