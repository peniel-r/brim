#include "widgets/widget.h"

#include <stdio.h>

static void put_title(Output *out, void *state) {
    output_text(out, s(((MediaState *)state)->title));
}

static void put_artist(Output *out, void *state) {
    output_text(out, s(((MediaState *)state)->artist));
}

static void put_state(Output *out, void *state) {
    output_text(out, ((MediaState *)state)->playing ? S("playing") : S("paused"));
}

static const Field ITEMS[] = { { "{title}", put_title, nullptr },
                               { "{artist}", put_artist, nullptr },
                               { "{state}", put_state, nullptr } };

enum { STATUS_PAUSED, STATUS_PLAYING };

static const WidgetStatus STATUSES[] = { [STATUS_PAUSED]  = { "paused", "media.paused", false },
                                         [STATUS_PLAYING] = { "playing", "media.playing", false } };

static bool media_init(Widget *widget, const WidgetHost *host, char *error, size_t cap) {
    widget->state.service = service_open(SERVICE_MEDIA, host->window, host->message, (WPARAM)widget);
    if (widget->state.service == nullptr) {
        snprintf(error, cap, "media: the thread could not be started");
        return false;
    }
    if (media_is_cover(widget->config->image)) {
        media_want_cover();
    }
    return true;
}

static void media_destroy(Widget *widget) {
    service_close(widget->state.service);
    widget->state.service = nullptr;
}

static size_t media_update(Widget *widget, [[maybe_unused]] const WidgetContext *context, char *text, size_t cap) {
    MediaState state;
    Output     out = { .data = text, .cap = cap };
    if (media_get(&state)) {
        format_write(&out, widget->format, widget->type->fields, &state);
        widget->status = state.playing ? STATUS_PLAYING : STATUS_PAUSED;
        if (media_is_cover(widget->config->image)) {
            char name[40];
            int  length = snprintf(name, sizeof(name), MEDIA_COVER "/%u", state.cover);
            widget_show_image(widget, state.cover != 0 ? str_view(name, (size_t)length) : (String){});
        }
    }
    return out.length;
}

// Without a function of the user's own: left plays or pauses, right is next, middle is previous
static bool media_mouse(Widget *widget, [[maybe_unused]] const WidgetContext *context, const MouseInput *input) {
    static const MediaCommand COMMANDS[] = { [MOUSE_LEFT]   = MEDIA_TOGGLE,
                                             [MOUSE_RIGHT]  = MEDIA_NEXT,
                                             [MOUSE_MIDDLE] = MEDIA_PREVIOUS };
    if (input->action == MOUSE_SCROLL || widget->config->on_click > 0) {
        return false;
    }
    media_send(COMMANDS[input->action]);
    return true;
}

const WidgetType WIDGET_MEDIA = { .name        = "media",
                                  .label       = "Media",
                                  .animated    = true,
                                  .interval_ms = 24 * 60 * 60 * 1000, // Changes wake the widget
                                  .format      = "{title}  {artist}",
                                  .statuses    = FIELDS(STATUSES),
                                  .fields      = FIELDS(ITEMS),
                                  .init        = media_init,
                                  .destroy     = media_destroy,
                                  .update      = media_update,
                                  .mouse       = media_mouse };
