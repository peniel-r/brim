#include "panels/panel.h"

#include <string.h>

static const PanelType *const TYPES[] = { &PANEL_BATTERY, &PANEL_CALENDAR, &PANEL_CPU,    &PANEL_MEMORY, &PANEL_NETWORK,
                                          &PANEL_POWER,   &PANEL_SYSTRAY,  &PANEL_VOLUME, &PANEL_WEATHER };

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
    view->count        = 0;
    view->scroll_count = 0;
    panel->type->build(panel, view);
}

bool panel_click(Panel *panel, int action, float position) {
    return panel->type->click(panel, action, position);
}

bool panel_menu(Panel *panel, int action, bool middle) {
    return panel->type->menu == nullptr || panel->type->menu(panel, action, middle);
}

bool panel_edit(Panel *panel, int action, String text, bool done) {
    return panel->type->edit == nullptr || panel->type->edit(panel, action, text, done);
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

PanelPlace panel_place(const PanelView *view, const PanelItem *item) {
    float hidden = item->clip > 0 ? view->scrolls[item->clip - 1].offset : 0;
    return (PanelPlace){ item->x + item->width / 2, item->y + item->height / 2 + hidden };
}

const PanelItem *panel_nearest(const PanelView *view, PanelPlace place) {
    const PanelItem *best  = nullptr;
    float            least = 0;
    for (size_t i = 0; i < view->count; i++) {
        PanelPlace there = panel_place(view, &view->items[i]);
        float      dx = there.x - place.x, dy = there.y - place.y;
        float      away = dx * dx + 16 * dy * dy; // Rather in the same row
        if (view->items[i].action != 0 && (best == nullptr || away < least)) {
            best  = &view->items[i];
            least = away;
        }
    }
    return best;
}
bool panel_visible(const PanelView *view, const PanelItem *item) {
    const PanelScroll *area = item->clip > 0 ? &view->scrolls[item->clip - 1] : nullptr;
    return area == nullptr || (item->y + item->height > area->y && item->y < area->y + area->height);
}

bool panel_scroll_to(PanelView *view, size_t scroll, float offset) {
    PanelScroll *area = &view->scrolls[scroll];
    float        most = area->content > area->height ? area->content - area->height : 0;
    offset            = offset > most ? most : offset;
    offset            = offset > 0 ? offset : 0;
    float distance    = area->offset - offset;
    for (size_t i = 0; i < view->count; i++) {
        view->items[i].y += view->items[i].clip == scroll + 1 ? distance : 0;
    }
    area->offset = offset;
    return distance != 0;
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
    bool             kept  = false; // The best one so far is in the same scrolled area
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
        bool  keep = away >= 0 && from->clip > 0 && item->clip == from->clip && move >= PANEL_UP;
        if (away < 0 || (item->clip != from->clip && !panel_visible(view, item)) || (kept && !keep)) {
            continue; // Up and down first go through what is scrolled away
        }
        if (best == action || away < least || (keep && !kept)) {
            best  = item->action;
            least = away;
            kept  = keep;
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
    for (const PanelItem *item = view->items; inner->action == 0 && item < inner; item++) {
        const PanelScroll *area =
            inner->clip != item->clip && inner->clip > 0 ? &view->scrolls[inner->clip - 1] : nullptr;
        float x = area != nullptr ? area->x + area->width / 2 : inner->x + inner->width / 2;
        float y = area != nullptr ? area->y + area->height / 2 : inner->y + inner->height / 2;
        if (inner->clip == 0 && item->clip > 0) {
            continue; // May be scrolled to the same place
        }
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
    if ((text[0] == '\0' && !item->icon) || item->role == PANEL_CHOICE) { // A choice also says what is chosen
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
