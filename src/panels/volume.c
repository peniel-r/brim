#include "panels/panel.h"

#include <stdio.h>

constexpr float SCROLL_STEP = 0.02f;

enum { ACTION_MUTE = 1, ACTION_LEVEL };

static bool open_volume(Panel *panel, HWND window, UINT message, WPARAM wparam) {
    panel->state.audio = audio_open(window, message, wparam);
    return panel->state.audio != nullptr;
}

static void close_volume(Panel *panel) {
    audio_close(panel->state.audio);
}

static void build(Panel *panel, PanelView *view) {
    constexpr float HEIGHT = 34;
    AudioState      state;
    char            text[8];
    view->width  = 270;
    view->height = HEIGHT + 2 * PANEL_PADDING;
    if (!audio_get(panel->state.audio, &state)) {
        panel_add(view, (PanelItem){ .y = PANEL_PADDING, .width = view->width, .height = HEIGHT, .role = PANEL_DIM },
                  S("No audio output"));
        return;
    }
    int written = snprintf(text, sizeof(text), "%d%%", (int)(state.level * 100 + 0.5f));
    panel_add(view,
              (PanelItem){ .x      = PANEL_PADDING,
                           .y      = PANEL_PADDING,
                           .width  = HEIGHT,
                           .height = HEIGHT,
                           .action = ACTION_MUTE,
                           .icon   = true },
              state.muted ? S("\uE74F") : S("\uE767"));
    panel_add(view,
              (PanelItem){ .x      = 54,
                           .y      = PANEL_PADDING,
                           .width  = 156,
                           .height = HEIGHT,
                           .role   = PANEL_SLIDER,
                           .action = ACTION_LEVEL,
                           .level  = state.level },
              S(""));
    panel_add(
        view,
        (PanelItem){
            .x = 214, .y = PANEL_PADDING, .width = 46, .height = HEIGHT, .role = state.muted ? PANEL_DIM : PANEL_TEXT },
        str_view(text, (size_t)written));
}

static bool click(Panel *panel, int action, float position) {
    AudioState state;
    if (audio_get(panel->state.audio, &state)) {
        if (action == ACTION_MUTE) {
            state.muted = !state.muted;
        } else {
            state = (AudioState){ .level = position };
        }
        audio_set(panel->state.audio, state);
    }
    return true;
}

static void scroll(Panel *panel, int steps) {
    AudioState state;
    if (audio_get(panel->state.audio, &state)) {
        state.level += SCROLL_STEP * (float)steps;
        audio_set(panel->state.audio, state);
    }
}

const PanelType PANEL_VOLUME = {
    .name = "volume", .open = open_volume, .close = close_volume, .build = build, .click = click, .scroll = scroll
};
