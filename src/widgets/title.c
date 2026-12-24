#include "widgets/widget.h"

#include <stdio.h>

static void put_title(Output *out, void *window) {
    wchar_t wide[WIDGET_TEXT_CAP];
    char    text[WIDGET_TEXT_CAP];
    // For a window of another program this reads a copy that Windows keeps, so it cannot hang
    int length = GetWindowTextW(window, wide, WIDGET_TEXT_CAP);
    output_text(out, str_from_wide(wide, length > 0 ? (size_t)length : 0, text, sizeof(text)));
}

static void put_app(Output *out, void *window) {
    wchar_t path[1024];
    char    text[WIDGET_TEXT_CAP];
    DWORD   id = 0, length = 1024;
    GetWindowThreadProcessId(window, &id);
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, id);
    if (process == nullptr) {
        return;
    }
    if (QueryFullProcessImageNameW(process, 0, path, &length)) {
        DWORD start = length, end = length;
        while (start > 0 && path[start - 1] != L'\\') {
            start--;
            end = path[start] == L'.' && end == length ? start : end; // Without the extension
        }
        output_text(out, str_from_wide(path + start, end - start, text, sizeof(text)));
    }
    CloseHandle(process);
}

static const Field ITEMS[] = { { "{title}", put_title, nullptr }, { "{app}", put_app, nullptr } };

static bool title_init(Widget *widget, const WidgetHost *host, char *error, size_t cap) {
    widget->state.foreground = foreground_watch(host->window, host->message, (WPARAM)widget);
    if (widget->state.foreground == nullptr) {
        snprintf(error, cap, "title: windows cannot be watched");
        return false;
    }
    return true;
}

static void title_destroy(Widget *widget) {
    foreground_unwatch(widget->state.foreground);
    widget->state.foreground = nullptr;
}

static size_t title_update(Widget *widget, [[maybe_unused]] const WidgetContext *context, char *text, size_t cap) {
    Output out    = { .data = text, .cap = cap };
    HWND   window = foreground_window();
    if (window != nullptr && GetWindowTextLengthW(window) > 0) {
        format_write(&out, widget->format, widget->type->fields, window);
    }
    return out.length;
}

const WidgetType WIDGET_TITLE = { .name        = "title",
                                  .label       = "Window",
                                  .animated    = true,
                                  .interval_ms = 60000, // Changes wake the widget
                                  .format      = "{title}",
                                  .fields      = FIELDS(ITEMS),
                                  .init        = title_init,
                                  .destroy     = title_destroy,
                                  .update      = title_update };
