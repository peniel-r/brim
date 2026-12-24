#include "widgets/widget.h"

#include <stdio.h>

constexpr int MAX_LAYOUTS = 32;

// Every window has a layout of its own
static HKL current_layout(void) {
    return GetKeyboardLayout(GetWindowThreadProcessId(GetForegroundWindow(), nullptr));
}

static void put_locale(Output *out, HKL layout, LCTYPE what) {
    wchar_t wide[128];
    char    text[256];
    int     length = GetLocaleInfoW(MAKELCID(LOWORD((uintptr_t)layout), SORT_DEFAULT), what, wide, 128);
    if (length > 1) { // With the terminating null
        if (what == LOCALE_SISO639LANGNAME) {
            CharUpperBuffW(wide, (DWORD)length - 1);
        }
        output_text(out, str_from_wide(wide, (size_t)length - 1, text, sizeof(text)));
    }
}

static void put_code(Output *out, void *layout) {
    put_locale(out, layout, LOCALE_SISO639LANGNAME);
}

static void put_name(Output *out, void *layout) {
    put_locale(out, layout, LOCALE_SLOCALIZEDDISPLAYNAME);
}

static const Field ITEMS[] = { { "{code}", put_code, nullptr }, { "{name}", put_name, nullptr } };

static bool keyboard_init(Widget *widget, const WidgetHost *host, char *error, size_t cap) {
    widget->state.foreground = foreground_watch(host->window, host->message, (WPARAM)widget);
    if (widget->state.foreground == nullptr) {
        snprintf(error, cap, "keyboard: windows cannot be watched");
        return false;
    }
    return true;
}

static void keyboard_destroy(Widget *widget) {
    foreground_unwatch(widget->state.foreground);
    widget->state.foreground = nullptr;
}

static size_t keyboard_update(Widget *widget, [[maybe_unused]] const WidgetContext *context, char *text, size_t cap) {
    Output out    = { .data = text, .cap = cap };
    HKL    layout = current_layout();
    if (layout != nullptr) {
        format_write(&out, widget->format, widget->type->fields, layout);
    }
    return out.length;
}

// Without a function of the user's own, a click switches to the next layout
static bool keyboard_mouse(Widget *widget, [[maybe_unused]] const WidgetContext *context, const MouseInput *input) {
    HKL layouts[MAX_LAYOUTS];
    int count = GetKeyboardLayoutList(MAX_LAYOUTS, layouts);
    if (input->action != MOUSE_LEFT || widget->config->on_click > 0 || count < 2) {
        return false;
    }
    int next = 0;
    HKL now  = current_layout();
    for (int i = 0; i < count; i++) {
        next = layouts[i] == now ? (i + 1) % count : next;
    }
    PostMessageW(GetForegroundWindow(), WM_INPUTLANGCHANGEREQUEST, 0, (LPARAM)layouts[next]);
    return true;
}

// Windows tells other programs nothing when the layout changes within a window, so this has to look
const WidgetType WIDGET_KEYBOARD = { .name        = "keyboard",
                                     .label       = "Keyboard layout",
                                     .animated    = true,
                                     .interval_ms = 1000,
                                     .format      = "{code}",
                                     .fields      = FIELDS(ITEMS),
                                     .init        = keyboard_init,
                                     .destroy     = keyboard_destroy,
                                     .update      = keyboard_update,
                                     .mouse       = keyboard_mouse };
