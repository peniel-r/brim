#include "base/log.h"
#include "panels/layout.h"
#include "script/table.h"

#include "lauxlib.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

constexpr uint32_t BUDGET_MS       = 50;
constexpr int      MAX_DEPTH       = 16;
constexpr float    ERROR_WIDTH     = 320;
constexpr float    ROW_HEIGHT      = 30; // Of what reacts to the mouse
constexpr float    ROW_PADDING     = 8;
constexpr float    MAX_PADDING     = 50;
constexpr float    ICON_GAP        = 8;
constexpr float    SLIDER_WIDTH    = 80; // At least
constexpr float    PROGRESS_HEIGHT = 14;
constexpr float    OPTION_HEIGHT   = 28;
constexpr float    MARK_WIDTH      = 14; // For the sign beside the chosen option
constexpr int      SHOWN_OPTIONS   = 8;  // More of them scroll
constexpr int      MAX_OPTIONS     = 100;

struct LuaPanel {
    Script            *script;
    const PanelConfig *config;
    Layout            *layout;
    int                actions;     // Reference to a table with SLOT_COUNT values for each action; see slot_key
    int                names, last; // To tables that give the number of an item for its name, now and the last time
    int                next_number, unnamed, anchors;
    int                open; // The choice that shows its options, or 0
    int                inputs;
    bool               scrolls;    // While building: inside of something that scrolls
    char               error[256]; // Shown instead of the panel until it is opened again
};

typedef enum {
    SLOT_CALL,  // The function for a change or a click
    SLOT_DONE,  // The one for Enter
    SLOT_VALUE, // Its argument, or the text of an input
    SLOT_ROLE,
    SLOT_COUNT
} Slot;

// Building. All of this runs inside a protected call with the described item on top of the stack.

// What is in the table itself, as table.c reads it: it lives as long as the table
static void push_raw(lua_State *L, int table, const char *key) {
    table = lua_absindex(L, table);
    lua_pushstring(L, key);
    lua_rawget(L, table);
}

static lua_Integer slot_key(int action, Slot slot) {
    return (lua_Integer)action * SLOT_COUNT + (lua_Integer)slot;
}

// Pops the value
static void set_slot(struct LuaPanel *panel, int action, Slot slot) {
    lua_State *L = panel->script->L;
    lua_rawgeti(L, LUA_REGISTRYINDEX, panel->actions);
    lua_insert(L, -2);
    lua_rawseti(L, -2, slot_key(action, slot));
    lua_pop(L, 1);
}

// Pushes the value
static int get_slot(struct LuaPanel *panel, int action, Slot slot) {
    lua_State *L = panel->script->L;
    lua_rawgeti(L, LUA_REGISTRYINDEX, panel->actions);
    int type = lua_rawgeti(L, -1, slot_key(action, slot));
    lua_remove(L, -2);
    return type;
}

// The text of what is on top of the stack, kept until the next build. Does not pop it.
static String keep_text(struct LuaPanel *panel) {
    lua_State  *L      = panel->script->L;
    size_t      length = 0;
    const char *text   = luaL_tolstring(L, -1, &length);
    lua_rawgeti(L, LUA_REGISTRYINDEX, panel->actions);
    lua_insert(L, -2);
    lua_rawseti(L, -2, -(lua_Integer)++panel->anchors);
    lua_pop(L, 1);
    return str_view(text, length);
}

// A number for the name on top of the stack, which it pops. It is the same one as the last time, so
// the app finds the item again.
static int number_of(struct LuaPanel *panel, const char *path) {
    lua_State *L    = panel->script->L;
    int        name = lua_gettop(L);
    lua_rawgeti(L, LUA_REGISTRYINDEX, panel->names);
    lua_pushvalue(L, name);
    if (lua_rawget(L, -2) != LUA_TNIL) {
        luaL_error(L, "'%sid' is the same as that of another item", path);
    }
    lua_rawgeti(L, LUA_REGISTRYINDEX, panel->last);
    lua_pushvalue(L, name);
    int number = lua_rawget(L, -2) == LUA_TNUMBER ? (int)lua_tointeger(L, -1) : ++panel->next_number;
    lua_settop(L, name + 1);
    lua_pushvalue(L, name);
    lua_pushinteger(L, number);
    lua_rawset(L, -3);
    lua_settop(L, name - 1);
    return number;
}

static int number_item(struct LuaPanel *panel, Table *in, String id) {
    if (id.length > 0) {
        lua_pushlstring(in->L, id.data, id.length);
    } else {
        lua_pushinteger(in->L, ++panel->unnamed); // Its place among those without a name
    }
    return number_of(panel, in->path);
}
static float read_size(Table *in, const char *key, float otherwise) {
    String name = {};
    float  size = otherwise;
    if (table_type(in, key) == LUA_TNUMBER) {
        table_number(in, key, 1, 1000, &size);
        return size;
    }
    table_string(in, key, &name);
    if (name.length > 0) {
        size = StrEq(name, S("grow")) ? LAYOUT_GROW : LAYOUT_FIT;
        if (size == LAYOUT_FIT && !StrEq(name, S("fit"))) {
            luaL_error(in->L, "'%s%s' must be a number, \"grow\" or \"fit\"", in->path, key);
        }
    }
    return size;
}

// The position of the text among `names`, or 0 if the setting is missing
static int read_choice(Table *in, const char *key, const char *const *names, int count) {
    String text = {};
    table_string(in, key, &text);
    for (int i = 0; i < count; i++) {
        if (StrEq(text, s((char *)names[i]))) {
            return i;
        }
    }
    return text.data == nullptr ? 0 : luaL_error(in->L, "'%s%s' cannot be \"%s\"", in->path, key, text.data);
}

// Returns whether the function is there
static bool read_function(struct LuaPanel *panel, Table *in, const char *key, int action, Slot slot) {
    bool found = table_get(in, key, LUA_TFUNCTION);
    if (found) {
        set_slot(panel, action, slot);
    }
    return found;
}

// What an item is, besides the text and the items in it
static PanelRole read_control(Table *in, PanelItem *item, PanelRole otherwise) {
    static const struct {
        const char *key;
        PanelRole   role;
    } CONTROLS[]   = { { "slider", PANEL_SLIDER }, { "progress", PANEL_PROGRESS }, { "toggle", PANEL_SWITCH },
                       { "check", PANEL_CHECK },   { "input", PANEL_INPUT },       { "options", PANEL_CHOICE } };
    PanelRole role = otherwise;
    for (size_t i = 0; i < sizeof(CONTROLS) / sizeof(CONTROLS[0]); i++) {
        if (table_type(in, CONTROLS[i].key) != LUA_TNIL) {
            if (role != otherwise) {
                luaL_error(in->L, "'%s%s' does not go with another control in the same item", in->path,
                           CONTROLS[i].key);
            }
            role = CONTROLS[i].role;
        }
    }
    table_number(in, "slider", 0, 1, &item->level);
    table_number(in, "progress", 0, 1, &item->level);
    table_bool(in, "toggle", &item->on);
    table_bool(in, "check", &item->on);
    table_string(in, "input", &item->value);
    return role;
}

typedef struct {
    struct LuaPanel *panel;
    const char      *path;
    PanelItem        item;
    LayoutBox        box;
    PanelRole        style; // Of the text
    String           text, icon;
} Described;

static void add_text(Layout *layout, String text, LayoutAlign align, float width, PanelRole role, uint32_t color) {
    // In a box of its own, because it may have several lines
    layout_box(layout, &(LayoutBox){ .width = width, .align_x = align }, nullptr);
    layout_text(layout, text, false, role, color);
    layout_box_end(layout);
}

static void add_picture(Layout *layout, PanelRole role, bool on) {
    constexpr float KNOB_WIDTH = 34, SIZE = 18;
    PanelItem       item = { .role = role, .on = on, .icon = role == PANEL_TICK };
    if (role == PANEL_TICK && on) {
        memcpy(item.text, "\uE73E", sizeof("\uE73E"));
    }
    layout_box(layout, &(LayoutBox){ .width = role == PANEL_KNOB ? KNOB_WIDTH : SIZE, .height = SIZE }, &item);
    layout_box_end(layout);
}

// Pushes the value of an option. The table of all of them is on top of the stack.
static String read_option(const Described *d, int index) {
    lua_State *L    = d->panel->script->L;
    String     text = {};
    char       path[64];
    snprintf(path, sizeof(path), "%.40s.options[%d].", d->path, index);
    if (lua_rawgeti(L, -1, index) != LUA_TTABLE) {
        if (lua_type(L, -1) != LUA_TSTRING && lua_type(L, -1) != LUA_TNUMBER) {
            path[strlen(path) - 1] = '\0';
            luaL_error(L, "'%s' must be a text, a number or a table", path);
        }
        text = keep_text(d->panel);
    } else {
        Table in = { .L = L, .path = path };
        table_string(&in, "text", &text);
        if (table_type(&in, "value") == LUA_TNIL) {
            luaL_error(L, "'%svalue' is missing", path);
        }
        table_end(&in);
        push_raw(L, -1, "value");
        text = text.data == nullptr ? keep_text(d->panel) : text;
        lua_remove(L, -2);
    }
    return str_is_utf8(text) ? text : (luaL_error(L, "'%s' has text that is not valid UTF-8", path), text);
}

static void add_option(const Described *d, String text, int action, bool on) {
    PanelItem item = { .role = PANEL_OPTION, .action = action, .owner = d->item.action, .on = on };
    LayoutBox box  = { .row        = true,
                       .width      = LAYOUT_GROW,
                       .min_height = OPTION_HEIGHT,
                       .padding_x  = ROW_PADDING,
                       .gap        = ICON_GAP,
                       .align_y    = ALIGN_CENTER };
    layout_box(d->panel->layout, &box, &item);
    layout_box(d->panel->layout, &(LayoutBox){ .width = MARK_WIDTH }, nullptr);
    layout_text(d->panel->layout, on ? S("\uE73E") : S(""), true, PANEL_TEXT, 0);
    layout_box_end(d->panel->layout);
    add_text(d->panel->layout, text, ALIGN_START, LAYOUT_GROW, PANEL_TEXT, 0);
    layout_box_end(d->panel->layout);
}

// Shows what is chosen, and below it the options while they are open. The item is on top of the stack.
static void add_choice(const Described *d, String placeholder) {
    struct LuaPanel *panel  = d->panel;
    Layout          *layout = panel->layout;
    lua_State       *L      = panel->script->L;
    PanelItem        item   = d->item;
    String           shown  = placeholder;
    int              chosen = 0, base = lua_gettop(L);
    push_raw(L, base, "options");
    lua_Integer count = (lua_Integer)lua_rawlen(L, -1);
    if (count > MAX_OPTIONS) {
        luaL_error(L, "'%s.options' has more than %d of them", d->path, MAX_OPTIONS);
    }
    for (int i = 1; i <= (int)count; i++) {
        String text = read_option(d, i);
        push_raw(L, base, "choice");
        if (chosen == 0 && lua_rawequal(L, -1, -2)) {
            chosen = i;
            shown  = text;
        }
        lua_pop(L, 2);
    }
    item.on       = panel->open == item.action;
    LayoutBox box = d->box, column = { .width = d->box.width };
    box.width = LAYOUT_GROW;
    box.row   = true;
    box.gap   = ICON_GAP;
    layout_box(layout, &column, nullptr);
    layout_box(layout, &box, &item);
    add_text(layout, shown.length > 0 ? shown : S(" "), ALIGN_START, LAYOUT_GROW, chosen == 0 ? PANEL_DIM : PANEL_TEXT,
             item.foreground);
    layout_text(layout, item.on ? S("\uE70E") : S("\uE70D"), true, PANEL_DIM, 0);
    layout_box_end(layout);
    bool scrolls = item.on && count > SHOWN_OPTIONS && !panel->scrolls;
    if (scrolls) {
        lua_pushinteger(L, -(lua_Integer)item.action * (MAX_OPTIONS + 1));
        layout_scroll(layout, number_of(panel, d->path), OPTION_HEIGHT * SHOWN_OPTIONS,
                      &(LayoutBox){ .width = LAYOUT_GROW });
    }
    for (int i = 1; item.on && i <= (int)count; i++) {
        String text = read_option(d, i);
        lua_pushinteger(L, -(lua_Integer)item.action * (MAX_OPTIONS + 1) - i); // No other item has a name like this
        int action = number_of(panel, d->path);
        set_slot(panel, action, SLOT_VALUE);
        get_slot(panel, item.action, SLOT_CALL);
        set_slot(panel, action, SLOT_CALL);
        lua_pushinteger(L, PANEL_OPTION);
        set_slot(panel, action, SLOT_ROLE);
        add_option(d, text, action, i == chosen);
    }
    if (scrolls) {
        layout_scroll_end(layout);
    }
    layout_box_end(layout);
    lua_settop(L, base);
}

static void add_leaf(const Described *d, bool shown) {
    Layout   *layout = d->panel->layout;
    PanelRole role   = d->item.role;
    LayoutBox box    = d->box;
    box.row          = d->icon.length > 0 || role == PANEL_SWITCH || role == PANEL_CHECK;
    box.gap          = box.row ? ICON_GAP : 0;
    layout_box(layout, &box, shown ? &d->item : nullptr);
    if (role == PANEL_CHECK) {
        add_picture(layout, PANEL_TICK, d->item.on);
    }
    layout_text(layout, d->icon, true, d->style, d->item.foreground);
    if (d->text.length > 0) {
        add_text(layout, d->text, box.align_x, LAYOUT_FIT, d->style, d->item.foreground);
    }
    if (role == PANEL_SWITCH) {
        layout_box(layout, &(LayoutBox){ .width = LAYOUT_GROW }, nullptr);
        layout_box_end(layout);
        add_picture(layout, PANEL_KNOB, d->item.on);
    }
    layout_box_end(layout);
}

static void add_item(struct LuaPanel *panel, lua_State *L, const char *path, bool in_row, int depth);

static void add_group(const Described *d, bool shown, int scroll_id, float scroll, lua_Integer parts, int depth) {
    struct LuaPanel *panel = d->panel;
    lua_State       *L     = panel->script->L;
    layout_box(panel->layout, &d->box, shown ? &d->item : nullptr);
    if (scroll > 0) {
        LayoutBox inside = d->box;
        inside.width     = LAYOUT_GROW;
        inside.height    = LAYOUT_FIT;
        inside.padding_x = inside.padding_y = 0;
        layout_scroll(panel->layout, scroll_id, scroll, &inside);
        panel->scrolls = true;
    }
    for (lua_Integer i = 1; i <= parts; i++) {
        char part[64];
        snprintf(part, sizeof(part), "%.40s[%d]", d->path, (int)i);
        lua_rawgeti(L, -1, i);
        add_item(panel, L, part, d->box.row, depth + 1);
        lua_pop(L, 1);
    }
    if (scroll > 0) {
        layout_scroll_end(panel->layout);
        panel->scrolls = false;
    }
    layout_box_end(panel->layout);
}

// Gives the item its number and keeps its functions. `role` is what it is.
static void read_actions(Described *d, Table *in, String id) {
    static const char *const CALLS[] = { [PANEL_SLIDER] = "on_change", [PANEL_SWITCH] = "on_change",
                                         [PANEL_CHECK] = "on_change",  [PANEL_INPUT] = "on_change",
                                         [PANEL_CHOICE] = "on_change", [PANEL_OPTION] = nullptr };
    struct LuaPanel         *panel   = d->panel;
    lua_State               *L       = panel->script->L;
    PanelRole                role    = d->item.role;
    const char              *call    = role <= PANEL_OPTION && CALLS[role] != nullptr ? CALLS[role] : "on_click";
    bool                     always  = role == PANEL_INPUT || role == PANEL_CHOICE;
    if (role == PANEL_PROGRESS || (table_type(in, call) == LUA_TNIL && !always)) {
        return;
    }
    int action     = number_item(panel, in, id);
    d->item.action = action;
    read_function(panel, in, call, action, SLOT_CALL);
    lua_pushinteger(L, role);
    set_slot(panel, action, SLOT_ROLE);
    if (role == PANEL_INPUT) {
        d->item.submits = read_function(panel, in, "on_submit", action, SLOT_DONE);
        push_raw(L, -1, "input"); // Keeps the text alive
        set_slot(panel, action, SLOT_VALUE);
        if (++panel->inputs > (int)PANEL_MAX_INPUTS) {
            luaL_error(L, "there are more than %d inputs", (int)PANEL_MAX_INPUTS);
        }
    } else if (role == PANEL_SWITCH || role == PANEL_CHECK) {
        lua_pushboolean(L, !d->item.on);
        set_slot(panel, action, SLOT_VALUE);
    }
}

static void add_item(struct LuaPanel *panel, lua_State *L, const char *path, bool in_row, int depth) {
    static const char *const ALIGNS[] = { "left", "center", "right" };
    static const char *const STYLES[] = { "normal", "dim", "accent" };
    static const PanelRole   ROLES[]  = { PANEL_TEXT, PANEL_DIM, PANEL_ACCENT };
    if (!lua_istable(L, -1)) {
        luaL_error(L, "'%s' must be a table", path);
    }
    if (depth > MAX_DEPTH) {
        luaL_error(L, "the items are nested too deeply");
    }
    luaL_checkstack(L, 20, nullptr);
    char prefix[64];
    snprintf(prefix, sizeof(prefix), "%.60s.", path);
    Table       in    = { .L = L, .path = prefix, .list = true, .palette = panel->config->colors };
    Described   d     = { .panel = panel, .path = path };
    String      label = {}, id = {}, placeholder = {};
    float       padding = -1, scroll = 0;
    lua_Integer parts = (lua_Integer)lua_rawlen(L, -1);
    table_string(&in, "id", &id);
    table_string(&in, "text", &d.text);
    table_string(&in, "icon", &d.icon);
    table_string(&in, "label", &label);
    table_bool(&in, "row", &d.box.row);
    table_number(&in, "gap", 0, 200, &d.box.gap);
    table_number(&in, "padding", 0, MAX_PADDING, &padding);
    table_number(&in, "scroll", ROW_HEIGHT, 1000, &scroll);
    table_color(&in, "foreground", &d.item.foreground);
    table_color(&in, "background", &d.item.background);
    d.box.align_x  = (LayoutAlign)read_choice(&in, "align", ALIGNS, 3);
    d.style        = ROLES[read_choice(&in, "style", STYLES, 3)];
    PanelRole role = d.item.role = read_control(&in, &d.item, d.style);
    bool      typed              = role == PANEL_INPUT || role == PANEL_CHOICE; // Has a place for its own text
    bool      level              = role == PANEL_SLIDER || role == PANEL_PROGRESS;
    bool      control            = role != d.style;
    bool      leaf               = parts == 0;
    if (typed) {
        table_string(&in, "placeholder", &placeholder);
    }
    if (role == PANEL_CHOICE) {
        table_know(&in, "choice");
        if (table_get(&in, "options", LUA_TTABLE)) {
            lua_pop(L, 1);
        }
    }
    if (!leaf && (control || d.text.length > 0 || d.icon.length > 0)) {
        luaL_error(L, "'%s' has both content and items in it", path);
    }
    if (typed && (d.text.length > 0 || d.icon.length > 0)) {
        luaL_error(L, "'%s' has a text besides that of its control", path);
    }
    if (scroll > 0 && (leaf || panel->scrolls)) {
        luaL_error(L, leaf ? "'%sscroll' needs items in it" : "'%sscroll' is inside of something that scrolls", prefix);
    }
    if (!str_is_utf8(d.text) || !str_is_utf8(d.icon) || !str_is_utf8(label) || !str_is_utf8(placeholder) ||
        !str_is_utf8(d.item.value)) {
        luaL_error(L, "'%s' has text that is not valid UTF-8", path);
    }
    panel_label(&d.item, label);
    read_actions(&d, &in, id);
    int scroll_id = 0;
    if (scroll > 0) {
        lua_pushfstring(L, "scroll %s", id.length > 0 ? id.data : path);
        scroll_id = number_of(panel, prefix);
    }
    bool filled      = d.item.action != 0 || d.item.background != 0 || d.style == PANEL_ACCENT;
    bool wide        = leaf ? !in_row || level || typed : !in_row;
    d.box.width      = read_size(&in, "width", wide ? LAYOUT_GROW : LAYOUT_FIT);
    d.box.height     = read_size(&in, "height", LAYOUT_FIT);
    d.box.min_height = !leaf ? 0 : role == PANEL_PROGRESS ? PROGRESS_HEIGHT : filled || control ? ROW_HEIGHT : 0;
    d.box.min_width  = level || typed ? SLIDER_WIDTH : 0;
    d.box.padding_x  = padding >= 0 ? padding : filled && !level ? ROW_PADDING : 0;
    d.box.padding_y  = padding >= 0 && !leaf ? padding : 0;
    d.box.align_y    = leaf || d.box.row ? ALIGN_CENTER : ALIGN_START;
    bool shown       = filled || level || label.length > 0;
    table_end(&in);

    if (role == PANEL_CHOICE) {
        add_choice(&d, placeholder);
    } else if (leaf) {
        if (role == PANEL_INPUT) {
            placeholder = str_clip(placeholder, sizeof(d.item.text) - 1);
            memcpy(d.item.text, placeholder.data != nullptr ? placeholder.data : "", placeholder.length);
        }
        add_leaf(&d, shown);
    } else {
        add_group(&d, shown, scroll_id, scroll, parts, depth);
    }
}

static int build_view(lua_State *L) {
    struct LuaPanel *panel = lua_touserdata(L, 1);
    PanelView       *view  = lua_touserdata(L, 2);
    lua_newtable(L);
    lua_rawseti(L, LUA_REGISTRYINDEX, panel->actions); // Forgets the functions of the last time
    lua_rawgeti(L, LUA_REGISTRYINDEX, panel->names);
    lua_rawseti(L, LUA_REGISTRYINDEX, panel->last);
    lua_newtable(L);
    lua_rawseti(L, LUA_REGISTRYINDEX, panel->names);
    panel->unnamed = panel->anchors = panel->inputs = 0;
    panel->scrolls                                  = false;
    lua_rawgeti(L, LUA_REGISTRYINDEX, panel->config->build);
    lua_call(L, 0, 1);
    layout_begin(panel->layout, view, panel->config->width);
    add_item(panel, L, "items", false, 0); // The table stays on the stack, and its texts with it
    return layout_end(panel->layout) ? 0 : luaL_error(L, "there is too much in it");
}
static void lua_build(Panel *base, PanelView *view) {
    struct LuaPanel *panel = base->state.lua;
    lua_State       *L     = panel->script->L;
    if (panel->error[0] == '\0') {
        lua_pushcfunction(L, build_view);
        lua_pushlightuserdata(L, panel);
        lua_pushlightuserdata(L, view);
        panel->script->showing = true;
        bool ok                = script_call(panel->script, 2, 0, BUDGET_MS, panel->error, sizeof(panel->error));
        panel->script->showing = false;
        if (ok) {
            return;
        }
        log_add(s(panel->error));
    }
    String error = s(panel->error);
    layout_begin(panel->layout, view, ERROR_WIDTH);
    layout_text(panel->layout, error, false, PANEL_TEXT, 0);
    layout_end(panel->layout);
}

static void lua_close_panel(Panel *base) {
    struct LuaPanel *panel = base->state.lua;
    if (panel != nullptr) {
        luaL_unref(panel->script->L, LUA_REGISTRYINDEX, panel->actions);
        luaL_unref(panel->script->L, LUA_REGISTRYINDEX, panel->names);
        luaL_unref(panel->script->L, LUA_REGISTRYINDEX, panel->last);
        layout_destroy(panel->layout);
        free(panel);
    }
    base->state.lua = nullptr;
}

static bool lua_open_panel(Panel *base, const PanelHost *host) {
    struct LuaPanel *panel  = calloc(1, sizeof(struct LuaPanel));
    Layout          *layout = panel != nullptr ? layout_create(host->measure) : nullptr;
    if (layout == nullptr) {
        free(panel);
        return false;
    }
    *panel                  = (struct LuaPanel){ .script = host->script, .config = base->config, .layout = layout };
    int *const references[] = { &panel->actions, &panel->names, &panel->last };
    for (size_t i = 0; i < 3; i++) {
        lua_newtable(host->script->L);
        *references[i] = luaL_ref(host->script->L, LUA_REGISTRYINDEX);
    }
    base->state.lua = panel;
    return true;
}

// Calls the function in a slot with the value on top of the stack, if there is one. Returns whether the panel stays.
static bool call(struct LuaPanel *panel, int action, Slot slot, int arguments) {
    lua_State *L    = panel->script->L;
    bool       stay = true;
    if (get_slot(panel, action, slot) != LUA_TFUNCTION) {
        lua_pop(L, 1 + arguments);
        return true;
    }
    lua_insert(L, -1 - arguments);
    if (script_call(panel->script, arguments, 1, BUDGET_MS, panel->error, sizeof(panel->error))) {
        stay = !lua_isboolean(L, -1) || lua_toboolean(L, -1);
        lua_pop(L, 1);
    } else {
        log_add(s(panel->error));
    }
    return stay;
}

// PANEL_TEXT for an action that is not there
static PanelRole role_of(struct LuaPanel *panel, int action) {
    lua_State *L    = panel->script->L;
    PanelRole  role = PANEL_TEXT;
    int        top  = lua_gettop(L);
    if (action > 0 && panel->error[0] == '\0' && get_slot(panel, action, SLOT_ROLE) == LUA_TNUMBER) {
        role = (PanelRole)lua_tointeger(L, -1);
    }
    lua_settop(L, top);
    return role;
}

static bool lua_click(Panel *base, int action, float position) {
    struct LuaPanel *panel = base->state.lua;
    lua_State       *L     = panel->script->L;
    if (action < 1 || panel->error[0] != '\0') {
        return true;
    }
    switch (role_of(panel, action)) {
        case PANEL_INPUT:
            return true; // Only typing changes it
        case PANEL_CHOICE:
            panel->open = panel->open == action ? 0 : action;
            return true;
        case PANEL_OPTION:
            panel->open = 0;
            [[fallthrough]];
        case PANEL_SWITCH:
        case PANEL_CHECK:
            get_slot(panel, action, SLOT_VALUE);
            return call(panel, action, SLOT_CALL, 1);
        case PANEL_SLIDER:
            lua_pushnumber(L, position);
            return call(panel, action, SLOT_CALL, 1);
        default:
            return call(panel, action, SLOT_CALL, 0);
    }
}

static int push_text(lua_State *L) {
    const String *text = lua_touserdata(L, 1);
    lua_pushlstring(L, text->data, text->length);
    return 1;
}

static bool lua_edit(Panel *base, int action, String text, bool done) {
    struct LuaPanel *panel = base->state.lua;
    lua_State       *L     = panel->script->L;
    if (role_of(panel, action) != PANEL_INPUT) {
        return true;
    }
    lua_pushcfunction(L, push_text); // Can run out of memory
    lua_pushlightuserdata(L, &text);
    if (!script_call(panel->script, 1, 1, BUDGET_MS, panel->error, sizeof(panel->error))) {
        return true;
    }
    return call(panel, action, done ? SLOT_DONE : SLOT_CALL, 1);
}

const PanelType PANEL_LUA = { .name  = "",
                              .open  = lua_open_panel,
                              .close = lua_close_panel,
                              .build = lua_build,
                              .click = lua_click,
                              .edit  = lua_edit };
