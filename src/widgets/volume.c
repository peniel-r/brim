#include "widgets/widget.h"

#include <stdio.h>

constexpr float SCROLL_STEP = 0.02f;

enum { STATUS_MUTED, STATUS_LOW, STATUS_MEDIUM, STATUS_HIGH };

static const WidgetStatus STATUSES[] = { [STATUS_MUTED]  = { "muted", "volume.muted", false },
                                         [STATUS_LOW]    = { "low", "volume.low", false },
                                         [STATUS_MEDIUM] = { "medium", "volume.medium", false },
                                         [STATUS_HIGH]   = { "high", "volume.high", false } };

static int percent(const AudioState *state) {
    return (int)(state->level * 100 + 0.5f);
}

static void put_percent(Output *out, void *state) {
    output_format(out, "%d", percent(state));
}

static void put_level(Output *out, void *state) {
    if (((AudioState *)state)->muted) {
        output_text(out, S("muted"));
    } else {
        output_format(out, "%d%%", percent(state));
    }
}

static void put_widest_level(Output *out, [[maybe_unused]] void *state) {
    output_text(out, S("muted")); // Wider than "100%"
}

static const Field ITEMS[] = { { "{level}", put_level, put_widest_level },
                               { "{percent}", put_percent, put_widest_percent } };

static bool volume_init(Widget *widget, const WidgetHost *host, char *error, size_t cap) {
    widget->state.service = service_open(SERVICE_AUDIO, host->window, host->message, (WPARAM)widget);
    if (widget->state.service == nullptr) {
        snprintf(error, cap, "volume: Windows' audio service is not available");
        return false;
    }
    return true;
}

static void volume_destroy(Widget *widget) {
    service_close(widget->state.service);
    widget->state.service = nullptr;
}

static size_t volume_update(Widget *widget, [[maybe_unused]] const WidgetContext *context, char *text, size_t cap) {
    AudioState state;
    Output     out = { .data = text, .cap = cap };
    if (audio_get(service_audio(), &state)) {
        format_write(&out, widget->format, widget->type->fields, &state);
        widget_reserve(widget, &state);
        widget->status = state.muted            ? STATUS_MUTED
                         : percent(&state) < 34 ? STATUS_LOW
                         : percent(&state) < 67 ? STATUS_MEDIUM
                                                : STATUS_HIGH;
    }
    return out.length;
}

// Without functions of the user's own, a click mutes and the wheel changes the volume
static bool volume_mouse(Widget *widget, [[maybe_unused]] const WidgetContext *context, const MouseInput *input) {
    AudioState state;
    bool       scroll = input->action == MOUSE_SCROLL;
    if ((scroll ? widget->config->on_scroll : widget->config->on_click) > 0 ||
        (!scroll && input->action != MOUSE_LEFT) || !audio_get(service_audio(), &state)) {
        return false;
    }
    if (scroll) {
        state.level += SCROLL_STEP * (float)input->steps;
    } else {
        state.muted = !state.muted;
    }
    audio_set(service_audio(), state);
    return true;
}

// Changes wake the widget, so the interval hardly matters
const WidgetType WIDGET_VOLUME = { .name        = "volume",
                                   .label       = "Volume",
                                   .interval_ms = 24 * 60 * 60 * 1000,
                                   .format      = "VOL {level}",
                                   .extended    = "{level}",
                                   .panel       = "volume",
                                   .statuses    = FIELDS(STATUSES),
                                   .fields      = FIELDS(ITEMS),
                                   .init        = volume_init,
                                   .destroy     = volume_destroy,
                                   .update      = volume_update,
                                   .mouse       = volume_mouse };
