#include "panels/panel.h"

#include <string.h>

static const PanelType *const TYPES[] = { &PANEL_CALENDAR, &PANEL_POWER, &PANEL_VOLUME };

const PanelType *panel_find(String name) {
    for (size_t i = 0; i < sizeof(TYPES) / sizeof(TYPES[0]); i++) {
        if (StrEq(s(TYPES[i]->name), name)) {
            return TYPES[i];
        }
    }
    return nullptr;
}

bool panel_open(Panel *panel, const PanelType *type, HWND window, UINT message, WPARAM wparam) {
    *panel = (Panel){ .type = type };
    if (type->open != nullptr && !type->open(panel, window, message, wparam)) {
        panel->type = nullptr;
        return false;
    }
    return true;
}

void panel_close(Panel *panel) {
    if (panel->type != nullptr && panel->type->close != nullptr) {
        panel->type->close(panel);
    }
    panel->type = nullptr;
}

void panel_build(Panel *panel, PanelView *view) {
    view->count = 0;
    panel->type->build(panel, view);
}

bool panel_click(Panel *panel, int action, float position) {
    return panel->type->click(panel, action, position);
}

void panel_scroll(Panel *panel, int steps) {
    if (panel->type->scroll != nullptr) {
        panel->type->scroll(panel, steps);
    }
}

void panel_add(PanelView *view, PanelItem item, String text) {
    if (view->count < PANEL_MAX_ITEMS) {
        text = str_clip(text, sizeof(item.text) - 1);
        if (text.length > 0) {
            memcpy(item.text, text.data, text.length);
        }
        item.text[text.length]     = '\0';
        view->items[view->count++] = item;
    }
}
