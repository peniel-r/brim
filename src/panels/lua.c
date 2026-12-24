#include "base/log.h"
#include "panels/layout.h"
#include "script/table.h"

#include "lauxlib.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

constexpr uint32_t BUDGET_MS    = 50;
constexpr int      MAX_DEPTH    = 16;
constexpr float    ERROR_WIDTH  = 320;
constexpr float    ROW_HEIGHT   = 30; // Of what reacts to the mouse
constexpr float    ROW_PADDING  = 8;
constexpr float    MAX_PADDING  = 50;
constexpr float    ICON_GAP     = 8;
constexpr float    SLIDER_WIDTH = 80; // At least

struct LuaPanel {
    Script            *script;
    const PanelConfig *config;
    Layout            *layout;
    int                actions; // Reference to a table: the function for each action, and true at -action for sliders
    int                action_count;
    char               error[256]; // Shown instead of the panel until it is opened again
};

// Building. All of this runs inside a protected call with the described item on top of the stack.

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

// Returns the number of the action, or 0 if the setting is missing
static int read_action(struct LuaPanel *panel, Table *in, const char *key, bool slider) {
    lua_State *L = in->L;
    if (!table_get(in, key, LUA_TFUNCTION)) {
        return 0;
    }
    int action = ++panel->action_count;
    lua_rawgeti(L, LUA_REGISTRYINDEX, panel->actions);
    lua_insert(L, -2);
    lua_rawseti(L, -2, action);
    lua_pushboolean(L, slider);
    lua_rawseti(L, -2, -action);
    lua_pop(L, 1);
    return action;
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
    luaL_checkstack(L, 10, nullptr);
    char prefix[64];
    snprintf(prefix, sizeof(prefix), "%.60s.", path);
    Table       in   = { .L = L, .path = prefix, .list = true, .palette = panel->config->colors };
    String      text = {}, icon = {}, label = {};
    PanelItem   item    = { .level = -1 };
    float       padding = -1;
    LayoutBox   box     = {};
    lua_Integer parts   = (lua_Integer)lua_rawlen(L, -1);
    table_string(&in, "text", &text);
    table_string(&in, "icon", &icon);
    table_string(&in, "label", &label);
    table_number(&in, "slider", 0, 1, &item.level);
    table_bool(&in, "row", &box.row);
    table_number(&in, "gap", 0, 200, &box.gap);
    table_number(&in, "padding", 0, MAX_PADDING, &padding);
    table_color(&in, "foreground", &item.foreground);
    table_color(&in, "background", &item.background);
    box.align_x      = (LayoutAlign)read_choice(&in, "align", ALIGNS, 3);
    PanelRole role   = ROLES[read_choice(&in, "style", STYLES, 3)];
    bool      slider = item.level >= 0;
    bool      leaf   = parts == 0;
    if (!leaf && (slider || text.length > 0 || icon.length > 0)) {
        luaL_error(L, "'%s' has both content and items in it", path);
    }
    if (!str_is_utf8(text) || !str_is_utf8(icon) || !str_is_utf8(label)) {
        luaL_error(L, "'%s' has text that is not valid UTF-8", path);
    }
    panel_label(&item, label);
    item.action = read_action(panel, &in, slider ? "on_change" : "on_click", slider);
    item.role   = slider ? PANEL_SLIDER : role;
    bool filled = item.action != 0 || item.background != 0 || role == PANEL_ACCENT;
    box.width   = read_size(&in, "width", (leaf && !in_row) || (!leaf && !in_row) || slider ? LAYOUT_GROW : LAYOUT_FIT);
    box.height  = read_size(&in, "height", LAYOUT_FIT);
    box.min_height = leaf && (filled || slider) ? ROW_HEIGHT : 0;
    box.min_width  = slider ? SLIDER_WIDTH : 0;
    box.padding_x  = padding >= 0 ? padding : filled && !slider ? ROW_PADDING : 0;
    box.padding_y  = padding >= 0 && !leaf ? padding : 0;
    box.align_y    = leaf || box.row ? ALIGN_CENTER : ALIGN_START;
    if (leaf) {
        box.row = icon.length > 0;
        box.gap = icon.length > 0 ? ICON_GAP : 0;
    }
    table_end(&in);

    layout_box(panel->layout, &box, filled || slider || label.length > 0 ? &item : nullptr);
    layout_text(panel->layout, icon, true, role, item.foreground);
    if (text.length > 0) { // In a box of its own, because it may have several lines
        layout_box(panel->layout, &(LayoutBox){ .align_x = box.align_x }, nullptr);
        layout_text(panel->layout, text, false, role, item.foreground);
        layout_box_end(panel->layout);
    }
    for (lua_Integer i = 1; i <= parts; i++) {
        char part[64];
        snprintf(part, sizeof(part), "%.40s[%d]", path, (int)i);
        lua_rawgeti(L, -1, i);
        add_item(panel, L, part, box.row, depth + 1);
        lua_pop(L, 1);
    }
    layout_box_end(panel->layout);
}

static int build_view(lua_State *L) {
    struct LuaPanel *panel = lua_touserdata(L, 1);
    PanelView       *view  = lua_touserdata(L, 2);
    lua_newtable(L);
    lua_rawseti(L, LUA_REGISTRYINDEX, panel->actions); // Forgets the functions of the last time
    panel->action_count = 0;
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
    *panel = (struct LuaPanel){ .script = host->script, .config = base->config, .layout = layout };
    lua_pushboolean(host->script->L, false);
    panel->actions  = luaL_ref(host->script->L, LUA_REGISTRYINDEX);
    base->state.lua = panel;
    return true;
}

static bool lua_click(Panel *base, int action, float position) {
    struct LuaPanel *panel = base->state.lua;
    lua_State       *L     = panel->script->L;
    if (action < 1 || action > panel->action_count || panel->error[0] != '\0') {
        return true;
    }
    lua_rawgeti(L, LUA_REGISTRYINDEX, panel->actions);
    lua_rawgeti(L, -1, action);
    lua_rawgeti(L, -2, -action);
    bool slider = lua_toboolean(L, -1);
    lua_pop(L, 1);
    if (slider) {
        lua_pushnumber(L, position);
    }
    bool stay = true;
    if (script_call(panel->script, slider ? 1 : 0, 1, BUDGET_MS, panel->error, sizeof(panel->error))) {
        stay = !lua_isboolean(L, -1) || lua_toboolean(L, -1);
        lua_pop(L, 1);
    } else {
        log_add(s(panel->error));
    }
    lua_pop(L, 1);
    return stay;
}

const PanelType PANEL_LUA = {
    .name = "", .open = lua_open_panel, .close = lua_close_panel, .build = lua_build, .click = lua_click
};
