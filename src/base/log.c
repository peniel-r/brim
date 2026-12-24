#include "base/log.h"

#include <stdio.h>
#include <string.h>
#include <windows.h>

constexpr size_t MAX_LINES = 64;
constexpr size_t LINE_CAP  = 512;

static struct {
    char   text[LINE_CAP];
    size_t length;
} g_lines[MAX_LINES];
static size_t g_added; // Ever
static void (*g_listener)(String line);

void log_add(String text) {
    typeof(g_lines[0]) *line = &g_lines[g_added++ % MAX_LINES];
    SYSTEMTIME          now;
    GetLocalTime(&now);
    int time = snprintf(line->text, LINE_CAP, "%02d:%02d:%02d ", now.wHour, now.wMinute, now.wSecond);
    text     = str_clip(text, LINE_CAP - (size_t)time);
    if (text.length > 0) {
        memcpy(line->text + time, text.data, text.length);
    }
    line->length = (size_t)time + text.length;
    if (g_listener != nullptr) {
        g_listener(str_view(line->text, line->length));
    }
}

size_t log_count(void) {
    return g_added < MAX_LINES ? g_added : MAX_LINES;
}

String log_line(size_t index) {
    typeof(g_lines[0]) *line = &g_lines[(g_added - log_count() + index) % MAX_LINES];
    return str_view(line->text, line->length);
}

void log_listen(void (*listener)(String line)) {
    g_listener = listener;
}
