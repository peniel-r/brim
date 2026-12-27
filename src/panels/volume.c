#include "panels/panel.h"

#include <stdio.h>

constexpr float SCROLL_STEP = 0.02f;

enum { ACTION_MUTE = 1, ACTION_LEVEL };

static bool open_volume(Panel *panel, const PanelHost *host) {
    panel->state.service = service_open(SERVICE_AUDIO, host->window, host->message, host->wparam);
    return panel->state.service != nullptr;
}

static void close_volume(Panel *panel) {
    service_close(panel->state.service);
}

static void build(Panel *, PanelView *view) {
    constexpr float HEIGHT = 34;
    AudioState      state;
    char            text[8];
    view->width  = 270;
    view->height = HEIGHT + 2 * PANEL_PADDING;
    if (!audio_get(service_audio(), &state)) {
        panel_add(view, (PanelItem){ .y = PANEL_PADDING, .width = view->width, .height = HEIGHT, .role = PANEL_DIM },
                  S("No audio output"));
        return;
    }
    PanelItem mute = {
        .x = PANEL_PADDING, .y = PANEL_PADDING, .width = HEIGHT, .height = HEIGHT, .action = ACTION_MUTE, .icon = true
    };
    panel_label(&mute, state.muted ? S("Unmute") : S("Mute"));
    int written = snprintf(text, sizeof(text), "%d%%", (int)(state.level * 100 + 0.5f));
    panel_add(view, mute, state.muted ? S("volume.muted") : S("speaker"));
    panel_add(view,
              (PanelItem){ .x      = 54,
                           .y      = PANEL_PADDING,
                           .width  = 156,
                           .height = HEIGHT,
                           .role   = PANEL_SLIDER,
                           .action = ACTION_LEVEL,
                           .level  = state.level,
                           .label  = "Volume" },
              S(""));
    panel_add(
        view,
        (PanelItem){
            .x = 214, .y = PANEL_PADDING, .width = 46, .height = HEIGHT, .role = state.muted ? PANEL_DIM : PANEL_TEXT },
        str_view(text, (size_t)written));
}

static bool click(Panel *, int action, float position) {
    AudioState state;
    if (audio_get(service_audio(), &state)) {
        if (action == ACTION_MUTE) {
            state.muted = !state.muted;
        } else {
            state = (AudioState){ .level = position };
        }
        audio_set(service_audio(), state);
    }
    return true;
}

static void scroll(Panel *, int steps) {
    AudioState state;
    if (audio_get(service_audio(), &state)) {
        state.level += SCROLL_STEP * (float)steps;
        audio_set(service_audio(), state);
    }
}

const PanelType PANEL_VOLUME = {
    .name = "volume", .open = open_volume, .close = close_volume, .build = build, .click = click, .scroll = scroll
};
