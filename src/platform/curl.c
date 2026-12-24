#include "platform/curl.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

constexpr uint32_t LIMIT_MS    = 25000; // A little more than curl's own limit
constexpr size_t   COMMAND_CAP = 2560;
constexpr size_t   URL_CAP     = 2048;
constexpr size_t   STATUS_SIZE = 4; // A line break and three digits

// The full path, so no other curl.exe is started; -q, so the user's settings for curl play no part
static void run(const wchar_t *options, String url, HANDLE stop, size_t max, ProgramResult *result) {
    wchar_t folder[MAX_PATH], program[MAX_PATH + 16], command[COMMAND_CAP];
    UINT    found = GetSystemDirectoryW(folder, MAX_PATH);
    *result       = (ProgramResult){ .end = PROGRAM_NOT_STARTED };
    if (found > 0 && found < MAX_PATH && swprintf(program, MAX_PATH + 16, L"%ls\\curl.exe", folder) > 0 &&
        swprintf(command, COMMAND_CAP, L"curl.exe -q --silent --globoff --max-time 20 %ls --url \"%.*hs\"", options,
                 (int)url.length, url.data) > 0) {
        program_run(
            &(ProgramRequest){ .program = program, .command = command, .stop = stop, .limit_ms = LIMIT_MS, .max = max },
            result);
    }
}

bool curl_get(const char *url, char *text, size_t cap, size_t *length) {
    ProgramResult result;
    if (cap == 0 || strpbrk(url, "\" \\") != nullptr) {
        return false;
    }
    run(L"--proto =https", s((char *)url), nullptr, cap - 1, &result);
    bool ok = result.end == PROGRAM_ENDED && result.code == 0;
    *length = ok ? result.length : 0;
    if (*length > 0) {
        memcpy(text, result.text, *length);
    }
    free(result.text);
    return ok;
}

static bool starts_with(String text, String start) {
    return text.length > start.length && _strnicmp(text.data, start.data, start.length) == 0;
}

bool curl_accepts(String url) {
    for (size_t i = 0; i < url.length; i++) {
        unsigned char c = (unsigned char)url.data[i];
        if (c <= ' ' || c >= 127 || c == '"' || c == '\\') {
            return false;
        }
    }
    return url.length < URL_CAP && (starts_with(url, S("https://")) || starts_with(url, S("http://")));
}

void curl_fetch(String url, HANDLE stop, size_t max, ProgramResult *result, int *status) {
    *result = (ProgramResult){ .end = PROGRAM_NOT_STARTED };
    *status = 0;
    if (!curl_accepts(url)) {
        return;
    }
    run(L"--proto =http,https --proto-redir =https --location --max-redirs 5 --write-out \"\\n%{http_code}\"", url,
        stop, max + STATUS_SIZE, result);
    if (result->end == PROGRAM_ENDED && result->length >= STATUS_SIZE) {
        result->length -= STATUS_SIZE;
        for (size_t i = 1; i < STATUS_SIZE; i++) {
            *status = *status * 10 + (result->text[result->length + i] - '0');
        }
    }
}
