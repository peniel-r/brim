#include "app/popup.h"

#include "app/control.h"
#include "app/field.h"
#include "app/mouse.h"
#include "app/pictures.h"
#include "platform/accessible.h"
#include "platform/motion.h"

#include <string.h>
#include <windowsx.h>

constexpr size_t SCRATCH_CHUNK  = 4 * 1024;
constexpr float  ANY_WIDTH      = 100000;
constexpr float  BASE_FONT_SIZE = 13; // The one that panels are laid out for
constexpr int    MONITOR_MARGIN = 8;
constexpr float  OPEN_SECONDS   = 0.16f;
constexpr float  CLOSE_SECONDS  = 0.12f;
constexpr float  OPEN_DISTANCE  = 8; // It comes this far from the bar while it opens

constexpr UINT WM_BRIM_ACCESS = WM_APP + 1; // From a screen reader; see accessible.h
constexpr int  FIRST_TEXT_ID  = 1 << 30;    // For its items without an action

enum { TIMER_REFRESH = 1, TIMER_CLOSED, TIMER_CARET };
typedef enum { BUTTON_LEFT, BUTTON_RIGHT, BUTTON_MIDDLE } Button;
constexpr float SCROLL_STEP = 40;

static const wchar_t POPUP_CLASS[] = L"BrimPopup";

static struct {
    HWND         window; // nullptr while closed
    PopupOptions options;
    float        scale; // From the panel's units to device-independent pixels
    Panel        panel;
    PanelView    view;
    Surface     *surface;
    Accessible  *accessible;
    Arena       *scratch;
    Text        *texts[PANEL_MAX_ITEMS];
    int          pressed;        // The item on which a button went down, or 0. Only for panels with menus
    Button       button;         // That one
    int          selected, drag; // Actions of items, which stay the same when a panel is built again; or 0
    bool         by_keyboard;    // How it was selected
    int          typing;         // The input that gets the characters, or 0. The pointer does not change it
    bool         caret;          // Not in the dark half of its blinking
    PanelSession session;
    LPARAM       pointer; // Its last position, or -1
    bool         detached;
    HWND         closing; // The previous one while it fades, or nullptr
    Surface     *closing_surface;
} g_popup;

static void free_texts(void) {
    for (size_t i = 0; i < PANEL_MAX_ITEMS; i++) {
        text_destroy(g_popup.texts[i]);
        g_popup.texts[i] = nullptr;
    }
}

static Text *lay_out(String text, bool icon, float room) {
    if (!icon) {
        return text_create(g_popup.options.renderer, L"", L"", str_to_wide(g_popup.scratch, text).data, room);
    }
    Icon  found = icons_find(g_popup.options.icons, text, (String){});
    Text *laid  = text_create(g_popup.options.renderer, str_to_wide(g_popup.scratch, found.text).data,
                              str_to_wide(g_popup.scratch, found.font).data, L"", room);
    pictures_make_room(laid, &found, g_popup.options.font_size);
    return laid;
}

static void build(void) {
    const PanelItem *selected = panel_item(&g_popup.view, g_popup.selected);
    bool             found    = selected != nullptr;
    PanelPlace       place    = found ? panel_place(&g_popup.view, selected) : (PanelPlace){};
    free_texts();
    panel_build(&g_popup.panel, &g_popup.view);
    session_restore(&g_popup.session, &g_popup.view);
    for (size_t i = 0; i < g_popup.view.count; i++) {
        const PanelItem *item = &g_popup.view.items[i];
        String           text = s((char *)item->text);
        char             typed[3 * EDIT_CAP];
        float            room = (item->width - item->indent) * g_popup.scale;
        if (item->role == PANEL_INPUT) {
            const SessionInput *input = session_input(&g_popup.session, item->action);
            if (input != nullptr && input->edit.now.length > 0) {
                text = edit_text(&input->edit, typed, sizeof(typed));
                room = ANY_WIDTH; // It is scrolled instead of shortened
            }
        }
        g_popup.texts[i] = lay_out(text, item->icon, room);
    }
    arena_clear(&g_popup.scratch);
    if (panel_item(&g_popup.view, g_popup.selected) == nullptr) {
        const PanelItem *next = found && g_popup.by_keyboard ? panel_nearest(&g_popup.view, place) : nullptr;
        g_popup.selected      = next != nullptr ? next->action : 0;
        if (next != nullptr && next->role == PANEL_INPUT) {
            g_popup.typing = next->action;
        }
        session_reveal(&g_popup.session, &g_popup.view, g_popup.selected);
    }
    if (panel_item(&g_popup.view, g_popup.typing) == nullptr) {
        g_popup.typing = 0; // draw() tells the window
    }
}

static float measure(String text, bool icon) {
    Text *laid  = lay_out(text, icon, ANY_WIDTH);
    float width = laid != nullptr ? text_width(laid) / g_popup.scale : 0;
    text_destroy(laid);
    return width;
}

static const Text *text_of(const PanelItem *item) {
    return g_popup.texts[item - g_popup.view.items];
}

static void draw_item(const ControlCanvas *canvas, const PanelItem *item) {
    ControlState state = { .selected    = item->action != 0 && item->action == g_popup.selected,
                           .by_keyboard = g_popup.by_keyboard,
                           .input = item->role == PANEL_INPUT ? session_input(&g_popup.session, item->action) : nullptr,
                           .typing = item->action != 0 && item->action == g_popup.typing,
                           .caret  = g_popup.caret };
    if (item->clip > 0) {
        const PanelScroll *area = &g_popup.view.scrolls[item->clip - 1];
        surface_clip(g_popup.surface, area->x * g_popup.scale, area->y * g_popup.scale, area->width * g_popup.scale,
                     area->height * g_popup.scale);
    }
    control_draw(canvas, item, text_of(item), state);
    if (item->clip > 0) {
        surface_unclip(g_popup.surface);
    }
}

// Shows the caret and says where it is, or ends that when nothing is being typed into
static void place_caret(void) {
    static bool      on;
    const PanelItem *item  = panel_item(&g_popup.view, g_popup.typing);
    SessionInput    *input = session_input(&g_popup.session, g_popup.typing);
    if (item == nullptr || input == nullptr) {
        if (on) {
            KillTimer(g_popup.window, TIMER_CARET);
            field_focus(g_popup.window, false);
        }
        on = false;
        return;
    }
    if (!on) {
        UINT blink = GetCaretBlinkTime();
        field_focus(g_popup.window, true);
        if (blink != 0 && blink != INFINITE) {
            SetTimer(g_popup.window, TIMER_CARET, blink, nullptr);
        }
    }
    on = true;
    control_show_caret(item, g_popup.scale, text_of(item), input);
    float px = (float)g_popup.options.dpi / 96, half = 8 * g_popup.scale;
    float x = control_caret_x(item, g_popup.scale, text_of(item), input);
    float y = (item->y + item->height / 2) * g_popup.scale;
    field_place(g_popup.window,
                (RECT){ (LONG)(x * px), (LONG)((y - half) * px), (LONG)(x * px) + 1, (LONG)((y + half) * px) });
}

static void draw(void) {
    const Style *style = &g_popup.options.style;
    float        width = g_popup.view.width * g_popup.scale, height = g_popup.view.height * g_popup.scale;
    place_caret();
    surface_begin(g_popup.surface, 0);
    surface_fill(g_popup.surface, 0, 0, width, height, style->backdrop != BACKDROP_NONE ? 0 : style->radius,
                 style->background);
    surface_outline(g_popup.surface, 0, 0, width, height, style->radius, style->border_width, style->border);
    ControlCanvas canvas = { g_popup.surface, style, g_popup.scale };
    for (size_t i = 0; i < g_popup.view.count; i++) {
        if (panel_visible(&g_popup.view, &g_popup.view.items[i])) {
            draw_item(&canvas, &g_popup.view.items[i]);
        }
    }
    for (size_t i = 0; i < g_popup.view.scroll_count; i++) {
        control_draw_position(&canvas, &g_popup.view.scrolls[i]);
    }
    if (!surface_end(g_popup.surface)) {
        PostMessageW(g_popup.window, WM_CLOSE, 0, 0);
    }
    accessible_update(g_popup.accessible);
}

// Gives the window the size of the panel and a surface that fits it
static bool place(void) {
    const PopupOptions *options = &g_popup.options;
    float               px      = g_popup.scale * (float)options->dpi / 96;
    int                 width   = (int)(g_popup.view.width * px + 0.5f);
    int                 height  = (int)(g_popup.view.height * px + 0.5f);
    int                 x       = options->center_x - width / 2;
    int                 right   = (int)options->monitor.right - MONITOR_MARGIN - width;
    int                 left    = (int)options->monitor.left + MONITOR_MARGIN;
    x                           = x > right ? right : x;
    x                           = x < left ? left : x;
    surface_destroy(g_popup.surface);
    SetWindowPos(g_popup.window, nullptr, x, options->above ? options->edge - height : options->edge, width, height,
                 SWP_NOZORDER | SWP_NOACTIVATE);
    g_popup.surface =
        surface_create(options->renderer, g_popup.window, (uint32_t)width, (uint32_t)height, (float)options->dpi);
    return g_popup.surface != nullptr;
}

void popup_refresh(void) {
    if (g_popup.window != nullptr) {
        float width = g_popup.view.width, height = g_popup.view.height;
        build();
        if ((width != g_popup.view.width || height != g_popup.view.height) && !place()) {
            popup_close();
            return;
        }
        draw();
    }
}

void popup_redraw(void) {
    if (g_popup.window != nullptr && !g_popup.detached) {
        draw();
    }
}

// In the panel's units
static float to_panel(int pixels) {
    return (float)pixels * 96 / (float)g_popup.options.dpi / g_popup.scale;
}

// The number of the scrolled area there, counted from 1, or 0
static size_t area_at(LPARAM position) {
    float x = to_panel(GET_X_LPARAM(position)), y = to_panel(GET_Y_LPARAM(position));
    for (size_t i = 0; i < g_popup.view.scroll_count; i++) {
        const PanelScroll *area = &g_popup.view.scrolls[i];
        if (x >= area->x && x < area->x + area->width && y >= area->y && y < area->y + area->height) {
            return i + 1;
        }
    }
    return 0;
}

static const PanelItem *item_at(LPARAM position) {
    float  x = to_panel(GET_X_LPARAM(position)), y = to_panel(GET_Y_LPARAM(position));
    size_t area = area_at(position);
    for (size_t i = 0; i < g_popup.view.count; i++) {
        const PanelItem *item = &g_popup.view.items[i];
        if (item->action != 0 && x >= item->x && x < item->x + item->width && y >= item->y &&
            y < item->y + item->height && (item->clip == 0 || item->clip == area)) {
            return item;
        }
    }
    return nullptr;
}

static void select_item(int action, bool by_keyboard) {
    if (action != g_popup.selected || by_keyboard != g_popup.by_keyboard) {
        g_popup.selected    = action;
        g_popup.by_keyboard = by_keyboard;
        draw();
    }
}

// Gives the characters to an input, or to none with 0
static void type_into(int action) {
    const PanelItem *item = panel_item(&g_popup.view, action);
    g_popup.typing        = item != nullptr && item->role == PANEL_INPUT ? action : 0;
    g_popup.caret         = true;
}

// Selects it for the keyboard. A text is selected as a whole, so typing replaces it.
static void go_to(int action) {
    bool moved = action != g_popup.typing;
    type_into(action);
    SessionInput *input = session_input(&g_popup.session, g_popup.typing);
    if (input != nullptr && moved) {
        edit_select_all(&input->edit);
    }
    session_reveal(&g_popup.session, &g_popup.view, action);
    g_popup.selected    = action;
    g_popup.by_keyboard = true;
    draw();
}

static RECT to_pixels(float x, float y, float width, float height) {
    float px = g_popup.scale * (float)g_popup.options.dpi / 96;
    return (RECT){ (LONG)(x * px), (LONG)(y * px), (LONG)((x + width) * px), (LONG)((y + height) * px) };
}

// Tells the panel where the user is
static void aim(const PanelItem *item) {
    DWORD at                  = GetMessagePos();
    g_popup.panel.by_keyboard = g_popup.by_keyboard;
    g_popup.panel.at          = (POINT){ GET_X_LPARAM(at), GET_Y_LPARAM(at) };
    if (g_popup.by_keyboard) {
        RECT place       = to_pixels(item->x, item->y, item->width, item->height);
        g_popup.panel.at = (POINT){ (place.left + place.right) / 2, (place.top + place.bottom) / 2 };
        ClientToScreen(g_popup.window, &g_popup.panel.at);
    }
}

static bool has_menu(void) {
    return g_popup.panel.type->menu != nullptr;
}

static void open_menu(int action, bool middle) {
    const PanelItem *item = panel_item(&g_popup.view, action);
    if (item != nullptr) {
        aim(item);
        if (panel_menu(&g_popup.panel, action, middle)) {
            popup_refresh();
        } else {
            popup_close();
        }
    }
}

static void use_item(int action, float position) {
    const PanelItem *item = panel_item(&g_popup.view, action);
    if (item == nullptr) {
        return;
    }
    PanelRole role = item->role;
    if (role == PANEL_INPUT) {
        go_to(action);
        return;
    }
    if (role == PANEL_OPTION) {
        g_popup.selected = item->owner; // The options disappear
    }
    g_popup.typing = 0;
    position       = position < 0 ? 0 : position > 1 ? 1 : position;
    aim(item);
    if (!panel_click(&g_popup.panel, action, position)) {
        popup_close();
        return;
    }
    popup_refresh();
    if (role == PANEL_CHOICE && g_popup.window != nullptr) { // Goes to what is chosen now
        int first = 0, chosen = 0;
        for (size_t i = g_popup.view.count; i-- > 0;) {
            item   = &g_popup.view.items[i];
            first  = item->owner == action ? item->action : first;
            chosen = item->owner == action && item->on ? item->action : chosen;
        }
        chosen = chosen != 0 ? chosen : first;
        session_reveal(&g_popup.session, &g_popup.view, chosen);
        if (g_popup.by_keyboard && chosen != 0) {
            g_popup.selected = chosen;
        }
        draw();
    }
}

// After the user has edited the text
static void show_edit(FieldResult result) {
    char          text[3 * EDIT_CAP];
    SessionInput *input = session_input(&g_popup.session, g_popup.typing);
    g_popup.caret       = true;
    if (result == FIELD_USED) {
        draw();
    } else if (result == FIELD_CHANGED && input != nullptr) {
        if (panel_edit(&g_popup.panel, input->action, edit_text(&input->edit, text, sizeof(text)), false)) {
            popup_refresh();
        } else {
            popup_close();
        }
    }
}

static void submit(const PanelItem *item, SessionInput *input) {
    char text[3 * EDIT_CAP];
    if (item->submits) {
        input->submitted = true;
        if (panel_edit(&g_popup.panel, item->action, edit_text(&input->edit, text, sizeof(text)), true)) {
            popup_refresh();
        } else {
            popup_close();
        }
    }
}

static float text_x(LPARAM position) {
    return (float)GET_X_LPARAM(position) * 96 / (float)g_popup.options.dpi;
}

// Puts the caret into an input
static void point(const PanelItem *item, LPARAM position, bool select) {
    SessionInput *input = session_input(&g_popup.session, item->action);
    if (input != nullptr) {
        type_into(item->action);
        edit_point(&input->edit, control_caret_at(item, g_popup.scale, text_of(item), input, text_x(position)), select);
        draw();
    }
}

static void click(const PanelItem *item, LPARAM position) {
    use_item(item->action,
             (to_panel(GET_X_LPARAM(position)) - item->x - CONTROL_KNOB / 2) / (item->width - CONTROL_KNOB));
}

static void press(HWND window, LPARAM position, bool twice) {
    const PanelItem *item = item_at(position);
    g_popup.pressed       = 0; // The last button may have come up outside
    if (item == nullptr) {
        if (g_popup.typing != 0) {
            g_popup.typing = 0;
            draw();
        }
        return;
    }
    g_popup.by_keyboard = false;
    if (item->role == PANEL_SLIDER || item->role == PANEL_INPUT) {
        g_popup.drag = item->action;
        SetCapture(window);
    }
    if (has_menu()) { // What the program shows would take the release for a choice
        g_popup.pressed = item->action;
        g_popup.button  = BUTTON_LEFT;
        return;
    }
    if (item->role != PANEL_INPUT) {
        click(item, position);
        return;
    }
    point(item, position, GetKeyState(VK_SHIFT) < 0 && g_popup.typing == item->action);
    SessionInput *input = session_input(&g_popup.session, item->action);
    if (twice && input != nullptr) {
        g_popup.drag = 0;
        edit_select_word(&input->edit, input->edit.now.caret);
        draw();
    }
}

// Not the left button. Other panels know only that one, and it has acted when it went down.
static void press_other(LPARAM position, Button button) {
    const PanelItem *item = has_menu() ? item_at(position) : nullptr;
    if (item != nullptr) {
        g_popup.by_keyboard = false;
        g_popup.button      = button;
    }
    g_popup.pressed = item != nullptr ? item->action : 0;
}

static void release(LPARAM position, Button button) {
    const PanelItem *item = g_popup.pressed != 0 && button == g_popup.button ? item_at(position) : nullptr;
    bool             same = item != nullptr && item->action == g_popup.pressed;
    g_popup.pressed       = 0;
    if (same && button != BUTTON_LEFT) {
        open_menu(item->action, button == BUTTON_MIDDLE);
    } else if (same) {
        click(item, position);
    }
}
// Returns whether the pointer is holding something
static bool drag(LPARAM position) {
    const PanelItem *item = panel_item(&g_popup.view, g_popup.drag);
    if (item != nullptr && item->role == PANEL_SLIDER) {
        click(item, position);
    } else if (item != nullptr && item->role == PANEL_INPUT) {
        point(item, position, true);
    } else {
        return false;
    }
    return true;
}

// `area` is the one that scrolls, counted from 1. 0: the panel decides
static void scroll(size_t area, float distance, int steps) {
    if (area > 0) {
        if (session_scroll(&g_popup.session, &g_popup.view, area - 1, distance)) {
            draw();
        }
    } else if (steps != 0) {
        panel_scroll(&g_popup.panel, steps);
        popup_refresh();
    }
}

static void turn_wheel(WPARAM wparam, LPARAM lparam) {
    POINT at = { GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam) }; // On the screen, unlike the other messages
    ScreenToClient(g_popup.window, &at);
    int steps = mouse_wheel_steps(wparam);
    scroll(area_at(MAKELPARAM(at.x, at.y)), -SCROLL_STEP * (float)steps, steps);
}

static void turn_page(const PanelItem *item, int direction) {
    size_t area = item != nullptr && item->clip > 0 ? item->clip : g_popup.view.scroll_count > 0 ? 1 : 0;
    scroll(area, area > 0 ? (float)-direction * g_popup.view.scrolls[area - 1].height : 0, direction);
}

static void press_key(WPARAM key) {
    constexpr float  STEP   = 0.05f;
    int              from   = g_popup.typing != 0 ? g_popup.typing : g_popup.selected;
    const PanelItem *item   = panel_item(&g_popup.view, from);
    SessionInput    *input  = session_input(&g_popup.session, g_popup.typing);
    bool             slider = item != nullptr && item->role == PANEL_SLIDER;
    PanelMove        move   = PANEL_NEXT;
    if (input != nullptr) {
        FieldResult result = field_key(g_popup.window, &input->edit, key);
        if (result != FIELD_IGNORED) {
            show_edit(result);
            return;
        }
    }
    switch (key) {
        case VK_ESCAPE:
            if (item != nullptr && item->role == PANEL_OPTION) {
                use_item(item->owner, 0); // Hides the options
            } else {
                popup_close();
            }
            return;
        case VK_PRIOR:
        case VK_NEXT:
            turn_page(item, key == VK_PRIOR ? 1 : -1);
            return;
        case VK_RETURN:
        case VK_SPACE:
            if (input != nullptr) {
                submit(item, input);
            } else if (item != nullptr && !slider) {
                g_popup.by_keyboard = true;
                use_item(from, 0);
            }
            return;
        case VK_APPS:
            if (input == nullptr && has_menu()) {
                g_popup.by_keyboard = true;
                open_menu(from, false);
            }
            return;
        case VK_LEFT:
        case VK_RIGHT:
            if (slider) {
                use_item(from, item->level + (key == VK_LEFT ? -STEP : STEP));
                return;
            }
            move = key == VK_LEFT ? PANEL_LEFT : PANEL_RIGHT;
            break;
        case VK_UP:
            move = PANEL_UP;
            break;
        case VK_DOWN:
            move = PANEL_DOWN;
            break;
        case VK_TAB:
            move = GetKeyState(VK_SHIFT) < 0 ? PANEL_PREVIOUS : PANEL_NEXT;
            break;
        default:
            return;
    }
    go_to(panel_move(&g_popup.view, from, move));
}

static void press_character(wchar_t unit) {
    SessionInput *input = session_input(&g_popup.session, g_popup.typing);
    if (input != nullptr) {
        show_edit(field_character(&input->edit, unit));
    }
}

static bool show_text_cursor(void) {
    POINT at;
    if (!GetCursorPos(&at) || !ScreenToClient(g_popup.window, &at)) {
        return false;
    }
    const PanelItem *item = item_at(MAKELPARAM(at.x, at.y));
    if (item == nullptr || item->role != PANEL_INPUT) {
        return false;
    }
    SetCursor(LoadCursorW(nullptr, IDC_IBEAM));
    return true;
}
// For screen readers

static PartKind kind_of(const PanelItem *item) {
    switch (item->role) {
        case PANEL_SLIDER:
            return PART_SLIDER;
        case PANEL_PROGRESS:
            return PART_PROGRESS;
        case PANEL_SWITCH:
            return PART_SWITCH;
        case PANEL_CHECK:
            return PART_CHECK;
        case PANEL_CHOICE:
            return PART_CHOICE;
        case PANEL_OPTION:
            return PART_OPTION;
        case PANEL_INPUT:
            return PART_EDIT;
        default:
            return item->action != 0 ? PART_BUTTON : PART_TEXT;
    }
}

static void list_items(HWND, AccessibleParts *parts) {
    const PanelSource *source = &g_popup.options.source;
    String             name =
        str_clip(source->config != nullptr ? source->config->name : s(source->type->name), sizeof(parts->name) - 1);
    memcpy(parts->name, name.data, name.length);
    for (size_t i = 0; i < g_popup.view.count; i++) {
        const PanelItem *item = &g_popup.view.items[i];
        char             text[sizeof(((AccessiblePart *)nullptr)->name)];
        if (!panel_describe(&g_popup.view, i, text, sizeof(text))) {
            continue;
        }
        AccessiblePart part = { .id   = item->action != 0 ? item->action : FIRST_TEXT_ID + (int)i,
                                .kind = kind_of(item),
                                .focused =
                                    item->action != 0 &&
                                    (g_popup.typing != 0 ? item->action == g_popup.typing
                                                         : item->action == g_popup.selected && g_popup.by_keyboard),
                                .on    = item->on,
                                .level = item->level,
                                .rect  = to_pixels(item->x, item->y, item->width, item->height) };
        if (item->clip > 0) {
            const PanelScroll *area = &g_popup.view.scrolls[item->clip - 1];
            part.area               = to_pixels(area->x, area->y, area->width, area->height);
        }
        char                typed[3 * EDIT_CAP];
        const SessionInput *input = item->role == PANEL_INPUT ? session_input(&g_popup.session, item->action) : nullptr;
        if (input != nullptr) {
            part.value = edit_text(&input->edit, typed, sizeof(typed));
        }
        accessible_add(parts, part, s(text));
    }
    accessible_sort(parts);
}

static void obey_screen_reader(int id, LPARAM what) {
    const PanelItem *item = panel_item(&g_popup.view, id);
    if (item == nullptr) {
        return;
    }
    go_to(id);
    SessionInput *input = session_input(&g_popup.session, id);
    if (what == ACCESSIBLE_WRITE && input != nullptr) {
        edit_set(&input->edit, accessible_written(g_popup.accessible));
        show_edit(FIELD_CHANGED);
    } else if (what == ACCESSIBLE_USE || what >= 0) {
        use_item(id, what >= 0 ? (float)what / 1000 : 0);
    }
}

static void finish_closing(void) {
    HWND window     = g_popup.closing;
    g_popup.closing = nullptr;
    surface_destroy(g_popup.closing_surface);
    g_popup.closing_surface = nullptr;
    if (window != nullptr) {
        DestroyWindow(window);
    }
}
static LRESULT CALLBACK popup_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    if (message == WM_TIMER && wparam == TIMER_CLOSED) {
        finish_closing();
        return 0;
    }
    if (window != g_popup.window || (g_popup.detached && message != WM_ACTIVATE)) {
        return DefWindowProcW(window, message, wparam, lparam); // Being created or destroyed
    }
    switch (message) {
        case WM_GETOBJECT:
            return accessible_answer(&g_popup.accessible, list_items, WM_BRIM_ACCESS, window, wparam, lparam);
        case WM_BRIM_ACCESS:
            obey_screen_reader((int)wparam, lparam);
            return 0;
        case WM_LBUTTONDOWN:
        case WM_LBUTTONDBLCLK:
            press(window, lparam, message == WM_LBUTTONDBLCLK);
            return 0;
        case WM_MOUSEMOVE: {
            if (drag(lparam)) {
                return 0;
            }
            // Windows also sends this when the pointer rests and the window has changed
            if (lparam != g_popup.pointer) {
                g_popup.pointer       = lparam;
                const PanelItem *item = item_at(lparam);
                mouse_track_leave(window);
                select_item(item != nullptr ? item->action : 0, false);
            }
            return 0;
        }
        case WM_LBUTTONUP:
            ReleaseCapture();
            release(lparam, BUTTON_LEFT);
            return 0;
        case WM_RBUTTONDOWN:
        case WM_RBUTTONDBLCLK:
            press_other(lparam, BUTTON_RIGHT);
            return 0;
        case WM_RBUTTONUP:
            release(lparam, BUTTON_RIGHT);
            return 0;
        case WM_MBUTTONDOWN:
        case WM_MBUTTONDBLCLK:
            press_other(lparam, BUTTON_MIDDLE);
            return 0;
        case WM_MBUTTONUP:
            release(lparam, BUTTON_MIDDLE);
            return 0;
        case WM_CONTEXTMENU:
            if (lparam == -1) { // Shift+F10
                press_key(VK_APPS);
            }
            return 0;
        case WM_KEYUP:
            if (wparam == VK_APPS) { // Windows would make a WM_CONTEXTMENU of it
                return 0;
            }
            break;
        case WM_CAPTURECHANGED:
            g_popup.drag = 0;
            return 0;
        case WM_MOUSELEAVE:
            g_popup.pointer = -1;
            if (!g_popup.by_keyboard) {
                select_item(0, false);
            }
            return 0;
        case WM_MOUSEWHEEL:
            turn_wheel(wparam, lparam);
            return 0;
        case WM_KEYDOWN:
            press_key(wparam);
            return 0;
        case WM_CHAR:
            press_character((wchar_t)wparam);
            return 0;
        case WM_SETCURSOR:
            if (LOWORD(lparam) == HTCLIENT && show_text_cursor()) {
                return TRUE;
            }
            break;
        case WM_TIMER:
            if (wparam == TIMER_CARET) {
                g_popup.caret = !g_popup.caret;
                draw();
                return 0;
            }
            panel_tick(&g_popup.panel);
            popup_refresh();
            return 0;
        case WM_NCACTIVATE:
            return DefWindowProcW(window, message, TRUE, lparam); // See backdrop.h
        case WM_ACTIVATE:
            if (LOWORD(wparam) == WA_INACTIVE) {
                PostMessageW(window, WM_CLOSE, 0, 0); // Not in the middle of the change
            }
            return 0;
        case WM_DPICHANGED:
        case WM_CLOSE:
            popup_close();
            return 0;
    }
    return DefWindowProcW(window, message, wparam, lparam);
}

static bool create_window(void) {
    HINSTANCE instance = GetModuleHandleW(nullptr);
    WNDCLASSW class    = { .style         = CS_DBLCLKS,
                           .lpfnWndProc   = popup_proc,
                           .hInstance     = instance,
                           .lpszClassName = POPUP_CLASS,
                           .hCursor       = LoadCursorW(nullptr, IDC_ARROW) };
    RegisterClassW(&class); // Fails harmlessly from the second time on
    // On its own monitor from the start: moving to one with another scaling sends WM_DPICHANGED, which closes it
    const RECT *monitor = &g_popup.options.monitor;
    g_popup.window = CreateWindowExW(WS_EX_NOREDIRECTIONBITMAP | WS_EX_TOOLWINDOW | WS_EX_TOPMOST, POPUP_CLASS, L"brim",
                                     WS_POPUP, monitor->left, monitor->top, 1, 1, nullptr, nullptr, instance, nullptr);
    return g_popup.window != nullptr;
}

// Opens and builds the panel, which has no window yet or has to be drawn into it
static bool start_panel(const PopupOptions *options) {
    g_popup.options = *options;
    g_popup.scale   = options->font_size / BASE_FONT_SIZE;
    PanelHost host  = { .window  = options->host,
                        .message = options->message,
                        .wparam  = popup_id(),
                        .script  = options->script,
                        .measure = measure,
                        .history = options->history,
                        .weather = options->weather,
                        .strip   = options->strip };
    if (!panel_open(&g_popup.panel, &options->source, &host)) {
        return false;
    }
    build();
    return true;
}

bool popup_open(const PopupOptions *options) {
    popup_close();
    g_popup.selected    = 0;
    g_popup.drag        = 0;
    g_popup.pressed     = 0;
    g_popup.pointer     = -1;
    g_popup.by_keyboard = options->by_keyboard;
    g_popup.typing      = 0;
    g_popup.session     = (PanelSession){};
    g_popup.scratch     = arena_create(SCRATCH_CHUNK);
    if (!start_panel(options)) {
        popup_close();
        return false;
    }
    if (options->by_keyboard) {
        g_popup.selected = panel_move(&g_popup.view, 0, PANEL_NEXT);
        type_into(g_popup.selected);
    }
    if (!create_window() || !place()) {
        popup_close();
        return false;
    }
    field_focus(g_popup.window, false);
    Backdrop backdrop = style_backdrop(&options->style);
    if (backdrop.kind != BACKDROP_NONE) {
        backdrop_set(g_popup.window, &backdrop);
    }
    draw();
    if (g_popup.window == nullptr) {
        return false;
    }
    if (motion_enabled()) {
        float distance = OPEN_DISTANCE * (float)options->dpi / 96;
        surface_fade(g_popup.surface, 0, 1, OPEN_SECONDS);
        if (backdrop.kind == BACKDROP_NONE) { // It would stay in its place
            surface_slide(g_popup.surface, options->above ? distance : -distance, 0);
            surface_slide(g_popup.surface, 0, OPEN_SECONDS);
        }
    }
    ShowWindow(g_popup.window, SW_SHOW);
    SetForegroundWindow(g_popup.window); // Losing this is how it notices clicks elsewhere
    if (g_popup.panel.interval_ms > 0) {
        SetTimer(g_popup.window, TIMER_REFRESH, g_popup.panel.interval_ms, nullptr);
    }
    return true;
}

void popup_close(void) {
    HWND     window  = g_popup.window;
    Surface *surface = g_popup.surface;
    g_popup.typing   = 0;
    g_popup.detached = false;
    if (window != nullptr) {
        place_caret();
    }
    g_popup.window  = nullptr; // Its last messages are none of our business
    g_popup.surface = nullptr;
    accessible_close(&g_popup.accessible);
    free_texts();
    panel_close(&g_popup.panel);
    if (g_popup.scratch != nullptr) {
        ArenaFree(g_popup.scratch);
        g_popup.scratch = nullptr;
    }
    if (window == nullptr) {
        return;
    }
    finish_closing(); // The one before
    g_popup.closing         = window;
    g_popup.closing_surface = surface;
    if (g_popup.options.style.backdrop != BACKDROP_NONE) {
        backdrop_set(window, &(Backdrop){});
    }
    KillTimer(window, TIMER_REFRESH);
    if (surface != nullptr && motion_enabled() &&
        SetTimer(window, TIMER_CLOSED, (UINT)(CLOSE_SECONDS * 1000), nullptr) != 0) {
        surface_fade(surface, 1, 0, CLOSE_SECONDS);
    } else {
        finish_closing();
    }
}

void popup_destroy(void) {
    if (g_popup.detached) {
        surface_destroy(g_popup.surface); // popup_attach makes another one
        g_popup.surface = nullptr;
    } else {
        popup_close();
    }
    finish_closing();
}

void popup_detach(void) {
    if (g_popup.window != nullptr) {
        free_texts();
        panel_close(&g_popup.panel);
        KillTimer(g_popup.window, TIMER_REFRESH);
        g_popup.detached = true;
    }
}

void popup_attach(const PopupOptions *options) {
    Backdrop before = style_backdrop(&g_popup.options.style), after = style_backdrop(&options->style);
    if (!g_popup.detached) {
        return;
    }
    g_popup.detached = false;
    if (!start_panel(options)) {
        popup_close();
        return;
    }
    if (before.kind != after.kind || before.dark != after.dark || before.radius != after.radius) {
        backdrop_set(g_popup.window, &(Backdrop){});
        if (after.kind != BACKDROP_NONE) {
            backdrop_set(g_popup.window, &after);
        }
    }
    if (!place()) {
        popup_close();
        return;
    }
    draw();
    if (g_popup.window != nullptr && g_popup.panel.interval_ms > 0) {
        SetTimer(g_popup.window, TIMER_REFRESH, g_popup.panel.interval_ms, nullptr);
    }
}

const PopupOptions *popup_options(void) {
    return g_popup.window != nullptr ? &g_popup.options : nullptr;
}

bool popup_dragging(void) {
    return g_popup.window != nullptr && g_popup.drag != 0;
}

const void *popup_owner(void) {
    return g_popup.window != nullptr ? g_popup.options.owner : nullptr;
}

WPARAM popup_id(void) {
    return (WPARAM)&g_popup;
}
