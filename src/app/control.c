#include "app/control.h"

#include "app/pictures.h"

constexpr float ITEM_RADIUS   = 5;
constexpr float TRACK         = 4; // Of a slider and a progress bar
constexpr float FOCUS_WIDTH   = 1.5f;
constexpr float INPUT_PADDING = 8;
constexpr float CARET_WIDTH   = 1;
constexpr float CARET_HEIGHT  = 16;

typedef struct {
    float x, y, width, height;
} Rect;

static uint32_t strong(const Style *style) {
    return style->contrast ? style->highlight : style->accent;
}

static void fill(const ControlCanvas *c, Rect at, float radius, uint32_t color) {
    surface_fill(c->surface, at.x, at.y, at.width, at.height, radius, color);
}

static void frame(const ControlCanvas *c, Rect at, float radius, float width, uint32_t color) {
    surface_outline(c->surface, at.x, at.y, at.width, at.height, radius, width * c->scale, color);
}

static void draw_level(const ControlCanvas *c, const PanelItem *item, Rect at) {
    const Style *style  = c->style;
    bool         slider = item->role == PANEL_SLIDER;
    float        knob = slider ? CONTROL_KNOB * c->scale : 0, track = TRACK * c->scale;
    float        middle = at.y + at.height / 2, edge = (at.width - knob) * item->level; // Left edge of the knob
    fill(c, (Rect){ at.x, middle - track / 2, at.width, track }, track / 2,
         style_faded(style, style->foreground, 0.25f));
    if (style->contrast) { // Both parts would have a color of the same weight
        fill(c, (Rect){ at.x + 1, middle - track / 2 + 1, at.width - 2, track - 2 }, 0, style->background);
    }
    if (edge + knob > 0) {
        fill(c, (Rect){ at.x, middle - track / 2, edge + knob / 2, track }, track / 2, strong(style));
    }
    fill(c, (Rect){ at.x + edge, middle - knob / 2, knob, knob }, knob / 2, strong(style));
}

static void draw_graph(const ControlCanvas *c, const PanelItem *item, Rect at) {
    constexpr float COLUMN_GAP = 1, INSET = 4;
    const Style    *style  = c->style;
    const History  *graph  = item->graph;
    float           scale  = c->scale;
    float           step   = (item->width - 2 * INSET) / (float)HISTORY_CAP;
    float           height = item->height - 2 * INSET;
    fill(c, at, ITEM_RADIUS * scale, style_faded(style, style->foreground, 0.08f));
    for (size_t i = 0; i < graph->count; i++) { // The latest one is at the right
        float share = history_at(graph, i) / item->level;
        float bar   = 1 + (height - 1) * (share < 0 ? 0 : share < 1 ? share : 1);
        float x     = item->x + INSET + (float)(HISTORY_CAP - graph->count + i) * step;
        fill(c, (Rect){ x * scale, (item->y + INSET + height - bar) * scale, (step - COLUMN_GAP) * scale, bar * scale },
             0, strong(style));
    }
}

static void draw_knob(const ControlCanvas *c, bool on, Rect at) {
    constexpr float INSET = 4;
    const Style    *style = c->style;
    float           inset = INSET * c->scale, size = at.height - 2 * inset;
    uint32_t        off = style_faded(style, style->foreground, 0.6f);
    if (on) {
        fill(c, at, at.height / 2, strong(style));
    } else {
        frame(c, at, at.height / 2, 1, off);
    }
    fill(c, (Rect){ on ? at.x + at.width - inset - size : at.x + inset, at.y + inset, size, size }, size / 2,
         on ? style->background | 0xFF000000 : off);
}

static void draw_tick(const ControlCanvas *c, bool on, Rect at, const Text *text) {
    constexpr float RADIUS = 4;
    const Style    *style  = c->style;
    if (on) {
        fill(c, at, RADIUS * c->scale, strong(style));
        if (text != nullptr) {
            pictures_text(c->surface, style, text, at.x + (at.width - text_width(text)) / 2, at.y, at.height,
                          style->background | 0xFF000000);
        }
    } else {
        frame(c, at, RADIUS * c->scale, 1, style_faded(style, style->foreground, 0.6f));
    }
}

// Text of an input. What is selected lies behind it.
static float text_left(const PanelItem *item, float scale, const SessionInput *input) {
    return (item->x + INPUT_PADDING) * scale - input->offset;
}

float control_caret_x(const PanelItem *item, float scale, const Text *text, const SessionInput *input) {
    return text_left(item, scale, input) + text_caret(text, input->edit.now.caret);
}

size_t control_caret_at(const PanelItem *item, float scale, const Text *text, const SessionInput *input, float x) {
    return input->edit.now.length > 0 ? text_nearest(text, x - text_left(item, scale, input)) : 0;
}

void control_show_caret(const PanelItem *item, float scale, const Text *text, SessionInput *input) {
    float room    = (item->width - 2 * INPUT_PADDING) * scale - CARET_WIDTH;
    float width   = text != nullptr && input->edit.now.length > 0 ? text_width(text) : 0;
    float caret   = width > 0 ? text_caret(text, input->edit.now.caret) : 0;
    float most    = width > room ? width - room : 0; // No empty space at the right while text is hidden at the left
    input->offset = caret - input->offset > room ? caret - room : input->offset;
    input->offset = input->offset > most ? most : input->offset;
    input->offset = caret < input->offset ? caret : input->offset;
}

static void draw_input(const ControlCanvas *c, const PanelItem *item, Rect at, const Text *text, ControlState state) {
    const Style        *style = c->style;
    const SessionInput *input = state.input;
    float               scale = c->scale, left = text_left(item, scale, input);
    float               line = CARET_HEIGHT * scale, top = at.y + (at.height - line) / 2;
    bool                empty = input->edit.now.length == 0;
    size_t              from, to;
    edit_selection(&input->edit, &from, &to);
    surface_clip(c->surface, at.x + INPUT_PADDING * scale - 1, at.y, at.width - 2 * INPUT_PADDING * scale + 2,
                 at.height);
    if (state.typing && from != to) {
        float start = text_caret(text, from), end = text_caret(text, to);
        Rect  range = { left + (start < end ? start : end), top, start < end ? end - start : start - end, line };
        if (style->contrast) {
            frame(c, range, 0, 1, style->highlight); // The text on it keeps its color
        } else {
            fill(c, range, 0, color_with_opacity(style->accent, 0.35f));
        }
    }
    if (text != nullptr) {
        surface_text(c->surface, text, empty ? at.x + INPUT_PADDING * scale : left, at.y, at.height,
                     empty ? style_faded(style, style->foreground, 0.5f)
                           : style_own(style, item->foreground, style->foreground));
    }
    if (state.typing && state.caret) {
        fill(c, (Rect){ empty ? left : control_caret_x(item, scale, text, input), top, CARET_WIDTH * scale, line }, 0,
             style->foreground);
    }
    surface_unclip(c->surface);
}

static void draw_text(const ControlCanvas *c, const PanelItem *item, Rect at, const Text *text) {
    const Style *style = c->style;
    uint32_t     color = item->role == PANEL_DIM ? style_faded(style, style->foreground, 0.5f)
                         : item->role == PANEL_ACCENT || item->role == PANEL_ON_ACCENT ? style->background | 0xFF000000
                                                                                       : style->foreground;
    if (text != nullptr) {
        float offset = item->indent > 0 ? item->indent * c->scale : (at.width - text_width(text)) / 2;
        pictures_text(c->surface, style, text, at.x + offset, at.y, at.height,
                      style_own(style, item->foreground, color));
    }
}

static void draw_picture(const ControlCanvas *c, const PanelItem *item, Rect at) {
    const Style *style = c->style;
    uint32_t     color = item->on ? style->background | 0xFF000000 : style->foreground;
    pictures_draw(c->surface, item->image, at.x, at.y, at.width, at.height, item->image_radius * c->scale,
                  style_own(style, item->foreground, color));
}

void control_draw(const ControlCanvas *c, const PanelItem *item, const Text *text, ControlState state) {
    const Style *style = c->style;
    float        scale = c->scale, radius = ITEM_RADIUS * scale;
    Rect         at     = { item->x * scale, item->y * scale, item->width * scale, item->height * scale };
    uint32_t     under  = style->background | 0xFF000000;
    bool         field  = item->role == PANEL_INPUT || item->role == PANEL_CHOICE;
    bool         accent = item->role == PANEL_ACCENT;
    if (accent || field) {
        fill(c, at, radius, accent ? style->accent : style->control);
    }
    if (style_own(style, item->background, 0) != 0) {
        fill(c, at, radius, item->background);
    }
    if (field && style->contrast) {
        frame(c, at, radius, 1, style->foreground);
    }
    if (state.selected && item->role != PANEL_INPUT && (item->role != PANEL_SLIDER || state.by_keyboard)) {
        if (accent && !style->contrast) {
            fill(c, at, radius, color_with_opacity(under, 0.25f));
        } else {
            style_highlight(style, c->surface, at.x, at.y, at.width, at.height, radius, accent ? style->accent : under);
        }
    }
    if (((state.selected && state.by_keyboard) || state.typing) && (!style->contrast || field)) {
        frame(c, at, radius, FOCUS_WIDTH, accent ? style->foreground : style->focus);
    }
    switch (item->role) {
        case PANEL_SLIDER:
        case PANEL_PROGRESS:
            draw_level(c, item, at);
            break;
        case PANEL_GRAPH:
            draw_graph(c, item, at);
            break;
        case PANEL_PICTURE:
            draw_picture(c, item, at);
            break;
        case PANEL_KNOB:
            draw_knob(c, item->on, at);
            break;
        case PANEL_TICK:
            draw_tick(c, item->on, at, text);
            break;
        case PANEL_INPUT:
            if (state.input != nullptr) {
                draw_input(c, item, at, text, state);
            }
            break;
        default:
            draw_text(c, item, at, text);
    }
}

void control_draw_position(const ControlCanvas *c, const PanelScroll *area) {
    constexpr float WIDTH = 3, LEAST = 16;
    if (area->content > area->height) {
        float size = area->height * area->height / area->content;
        size       = size > LEAST ? size : LEAST;
        float top  = area->y + (area->height - size) * area->offset / (area->content - area->height);
        fill(c, (Rect){ (area->x + area->width - WIDTH) * c->scale, top * c->scale, WIDTH * c->scale, size * c->scale },
             WIDTH * c->scale / 2, style_faded(c->style, c->style->foreground, 0.35f));
    }
}
