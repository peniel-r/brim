#include "panels/panel.h"

#include <string.h>

static const PanelType *const TYPES[] = { &PANEL_BATTERY, &PANEL_CALENDAR, &PANEL_CPU,    &PANEL_MEMORY,
                                          &PANEL_NETWORK, &PANEL_POWER,    &PANEL_VOLUME, &PANEL_WEATHER };

bool panel_find(const PanelList *own, String name, PanelSource *source) {
    for (size_t i = 0; i < own->count; i++) {
        if (StrEq(own->items[i].name, name)) {
            *source = (PanelSource){ &PANEL_LUA, &own->items[i] };
            return true;
        }
    }
    for (size_t i = 0; i < sizeof(TYPES) / sizeof(TYPES[0]); i++) {
        if (StrEq(s(TYPES[i]->name), name)) {
            *source = (PanelSource){ .type = TYPES[i] };
            return true;
        }
    }
    return false;
}

bool panel_open(Panel *panel, const PanelSource *source, const PanelHost *host) {
    *panel             = (Panel){ .type = source->type, .config = source->config };
    panel->interval_ms = source->config != nullptr ? source->config->interval_ms : 0;
    if (panel->type->open != nullptr && !panel->type->open(panel, host)) {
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

void panel_tick(Panel *panel) {
    if (panel->type->tick != nullptr) {
        panel->type->tick(panel);
    }
}

const PanelItem *panel_item(const PanelView *view, int action) {
    for (size_t i = 0; i < view->count && action != 0; i++) {
        if (view->items[i].action == action) {
            return &view->items[i];
        }
    }
    return nullptr;
}

// How far `to` is in the direction of the arrow, or -1 if it is elsewhere. What lies beside the way
// counts double, so the arrows stay in their row or column.
static float distance(const PanelItem *from, const PanelItem *to, PanelMove move) {
    float x      = to->x + to->width / 2 - from->x - from->width / 2;
    float y      = to->y + to->height / 2 - from->y - from->height / 2;
    float ahead  = move == PANEL_LEFT ? -x : move == PANEL_RIGHT ? x : move == PANEL_UP ? -y : y;
    float beside = move == PANEL_LEFT || move == PANEL_RIGHT ? y : x;
    return ahead > 1 ? ahead + 2 * (beside < 0 ? -beside : beside) : -1;
}

int panel_move(const PanelView *view, int action, PanelMove move) {
    const PanelItem *from  = panel_item(view, action);
    int              first = 0, last = 0, previous = 0, next = 0, best = action;
    float            least = 0;
    for (size_t i = 0; i < view->count; i++) {
        const PanelItem *item = &view->items[i];
        if (item->action == 0) {
            continue;
        }
        first = first == 0 ? item->action : first;
        if (from != nullptr && item < from) {
            previous = item->action;
        } else if (from != nullptr && item > from && next == 0) {
            next = item->action;
        }
        last       = item->action;
        float away = from != nullptr && move >= PANEL_LEFT ? distance(from, item, move) : -1;
        if (away >= 0 && (best == action || away < least)) {
            best  = item->action;
            least = away;
        }
    }
    if (from == nullptr) {
        return move == PANEL_PREVIOUS || move == PANEL_UP ? last : first;
    }
    return move == PANEL_NEXT       ? (next != 0 ? next : first)
           : move == PANEL_PREVIOUS ? (previous != 0 ? previous : last)
                                    : best;
}

// Puts text after the text that is there, and a space between them
static void append(char *text, size_t cap, String more) {
    size_t length = strlen(text);
    if (more.length > 0 && length + 2 < cap) {
        if (length > 0) {
            text[length++] = ' ';
        }
        more = str_clip(more, cap - 1 - length);
        memcpy(text + length, more.data, more.length);
        text[length + more.length] = '\0';
    }
}

// The item that `inner` lies on and belongs to, or nullptr
static const PanelItem *item_below(const PanelView *view, const PanelItem *inner) {
    float x = inner->x + inner->width / 2, y = inner->y + inner->height / 2;
    for (const PanelItem *item = view->items; inner->action == 0 && item < inner; item++) {
        if ((item->action != 0 || item->label[0] != '\0') && x >= item->x && x < item->x + item->width &&
            y >= item->y && y < item->y + item->height) {
            return item;
        }
    }
    return nullptr;
}

bool panel_describe(const PanelView *view, size_t index, char *text, size_t cap) {
    const PanelItem *item = &view->items[index];
    text[0]               = '\0';
    append(text, cap, s((char *)item->label));
    if (item_below(view, item) != nullptr) {
        return false;
    }
    if (text[0] == '\0' && !item->icon) {
        append(text, cap, s((char *)item->text));
        for (size_t i = 0; i < view->count; i++) {
            const PanelItem *other = &view->items[i];
            if (!other->icon && item_below(view, other) == item) {
                append(text, cap, s((char *)(other->label[0] != '\0' ? other->label : other->text)));
            }
        }
    }
    return item->action != 0 || text[strspn(text, " ")] != '\0';
}

void panel_label(PanelItem *item, String label) {
    label = str_clip(label, sizeof(item->label) - 1);
    if (label.length > 0) {
        memcpy(item->label, label.data, label.length);
    }
    item->label[label.length] = '\0';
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
