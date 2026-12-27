#include "platform/tray.h"
#include "widgets/widget.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static bool same_icon(const TrayIcon *a, const TrayIcon *b) {
    return a->id == b->id && a->picture == b->picture && strcmp(a->name, b->name) == 0;
}

bool systray_choose(const TrayIcon *icons, size_t count, TrayShow show, TrayStrip *strip) {
    size_t kept    = 0;
    bool   more    = false;
    bool   changed = false;
    for (size_t i = 0; i < count; i++) {
        if ((show == SHOW_ALL || (show == SHOW_PINNED && icons[i].pinned)) && kept < TRAY_MAX_STRIP) {
            changed              = changed || kept >= strip->count || !same_icon(&strip->icons[kept], &icons[i]);
            strip->icons[kept++] = icons[i];
        } else {
            more = true;
        }
    }
    changed      = changed || kept != strip->count || more != strip->more;
    strip->count = kept;
    strip->more  = more;
    return changed;
}

size_t systray_names(const TrayStrip *strip, char *text, size_t cap) {
    Output out = { .data = text, .cap = cap };
    for (size_t i = 0; i < strip->count; i++) {
        output_text(&out, i > 0 ? S(", ") : S(""));
        output_text(&out, s((char *)strip->icons[i].name));
    }
    if (out.length == 0 && (strip->count > 0 || strip->more)) {
        output_text(&out, S("Tray icons"));
    }
    return out.length;
}

static bool systray_init(Widget *widget, const WidgetHost *host, char *error, size_t cap) {
    widget->strip = calloc(1, sizeof(TrayStrip));
    widget->state.service =
        widget->strip != nullptr ? service_open(SERVICE_TRAY, host->window, host->message, (WPARAM)widget) : nullptr;
    if (widget->state.service == nullptr) {
        snprintf(error, cap, "systray: the thread could not be started");
        return false;
    }
    return true;
}

static void systray_destroy(Widget *widget) {
    service_close(widget->state.service);
    free(widget->strip);
    widget->state.service = nullptr;
    widget->strip         = nullptr;
}

static size_t systray_update(Widget *widget, const WidgetContext *, char *text, size_t cap) {
    static TrayIcon icons[TRAY_MAX_ICONS]; // Too much for the stack
    size_t          count = tray_list(icons, TRAY_MAX_ICONS);
    if (systray_choose(icons, count, widget->config->show, widget->strip)) {
        widget->strip_changed = true;
    }
    return systray_names(widget->strip, text, cap);
}

static bool systray_mouse(Widget *widget, const WidgetContext *, const MouseInput *input) {
    if (input->action == MOUSE_SCROLL || input->part >= widget->strip->count) {
        return false; // The arrow opens the panel
    }
    TrayAction action = input->action == MOUSE_LEFT    ? (input->by_keyboard ? TRAY_USE : TRAY_LEFT)
                        : input->action == MOUSE_RIGHT ? (input->by_keyboard ? TRAY_MENU : TRAY_RIGHT)
                                                       : TRAY_MIDDLE;
    tray_click(widget->strip->icons[input->part].id, action, input->at);
    return true;
}

const WidgetType WIDGET_SYSTRAY = { .name        = "systray",
                                    .label       = "Tray",
                                    .interval_ms = 60000, // Changes wake it. This only finds programs that crashed
                                    .panel       = "systray",
                                    .opens       = true,
                                    .init        = systray_init,
                                    .destroy     = systray_destroy,
                                    .update      = systray_update,
                                    .mouse       = systray_mouse };
