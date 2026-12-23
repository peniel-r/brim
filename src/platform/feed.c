#include "platform/feed.h"

#include "platform/pipe.h"

#include <stdlib.h>
#include <string.h>
#include <wchar.h>

constexpr size_t LINE_CAP         = 16 * 1024;
constexpr DWORD  RETRY_MS         = 3000;
constexpr DWORD  CONNECT_LIMIT_MS = 100; // feed_close may have to wait this long
constexpr DWORD  WRITE_LIMIT_MS   = 500;
constexpr size_t REQUEST_CAP      = 128;

struct Feed {
    HANDLE  thread, stop;
    HWND    window;
    UINT    message;
    WPARAM  wparam;
    wchar_t pipe_name[128];
    char    request[REQUEST_CAP];
    size_t  request_length;
    SRWLOCK lock; // Guards the next two
    size_t  length;
    char    latest[LINE_CAP];
    char    incoming[LINE_CAP]; // Used by the thread only
};

static void publish(Feed *feed, String line) {
    AcquireSRWLockExclusive(&feed->lock);
    bool changed = !StrEq(line, str_view(feed->latest, feed->length));
    if (changed) {
        memcpy(feed->latest, line.data, line.length);
        feed->length = line.length;
    }
    ReleaseSRWLockExclusive(&feed->lock);
    if (changed && feed->window != nullptr) {
        PostMessageW(feed->window, feed->message, feed->wparam, 0);
    }
}

static DWORD WINAPI follow(void *param) {
    Feed *feed = param;
    do {
        Pipe pipe;
        if (pipe_connect(&pipe, feed->pipe_name, feed->stop, CONNECT_LIMIT_MS)) {
            LineBuffer buffer = { .data = feed->incoming, .cap = LINE_CAP };
            String     line   = {};
            if (pipe_write(&pipe, str_view(feed->request, feed->request_length), WRITE_LIMIT_MS)) {
                while (pipe_read_line(&pipe, &buffer, INFINITE, &line)) {
                    publish(feed, line);
                }
            }
            pipe_close(&pipe);
            publish(feed, S(""));
        }
    } while (WaitForSingleObject(feed->stop, RETRY_MS) == WAIT_TIMEOUT);
    return 0;
}

Feed *feed_open(const FeedOptions *options) {
    Feed *feed = calloc(1, sizeof(Feed));
    if (feed == nullptr) {
        return nullptr;
    }
    feed->window  = options->window;
    feed->message = options->message;
    feed->wparam  = options->wparam;
    if (options->request.length <= REQUEST_CAP &&
        wcslen(options->pipe_name) < sizeof(feed->pipe_name) / sizeof(wchar_t)) {
        memcpy(feed->request, options->request.data, options->request.length);
        feed->request_length = options->request.length;
        wcscpy(feed->pipe_name, options->pipe_name);
        feed->stop = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    }
    if (feed->stop != nullptr) {
        feed->thread = CreateThread(nullptr, 64 * 1024, follow, feed, STACK_SIZE_PARAM_IS_A_RESERVATION, nullptr);
    }
    if (feed->thread == nullptr) {
        feed_close(feed);
        return nullptr;
    }
    return feed;
}

void feed_close(Feed *feed) {
    if (feed == nullptr) {
        return;
    }
    if (feed->thread != nullptr) {
        SetEvent(feed->stop);
        WaitForSingleObject(feed->thread, INFINITE); // Every wait in follow() ends when stopped or is short
        CloseHandle(feed->thread);
    }
    if (feed->stop != nullptr) {
        CloseHandle(feed->stop);
    }
    free(feed);
}

String feed_lock(Feed *feed) {
    AcquireSRWLockShared(&feed->lock);
    return str_view(feed->latest, feed->length);
}

void feed_unlock(Feed *feed) {
    ReleaseSRWLockShared(&feed->lock);
}
