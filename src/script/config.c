#include "script/config.h"

#include "script/settings.h"
#include "script/theme.h"
#include "script/toml.h"

#include "lauxlib.h"

#include <stdio.h>
#include <string.h>

constexpr uint32_t LOAD_BUDGET_MS       = 500;
constexpr size_t   MAX_WIDGETS_PER_SIDE = 32;
constexpr size_t   MAX_PANELS           = 32;
constexpr size_t   MAX_TYPES            = 64; // Of widgets that scripts made
constexpr size_t   MAX_SETTINGS         = 20; // Of one of those
constexpr size_t   MAX_COLORS           = 64;
constexpr size_t   MAX_STATUSES         = 40;  // In the icons or looks of one widget
constexpr float    MAX_MARGIN           = 100; // Above and below the bar, and for all sides at once
constexpr float    MAX_SIDE_MARGIN      = 500; // Enough for a short bar in the middle of a wide screen
constexpr float    MAX_PADDING          = 100;
constexpr float    MAX_WIDGET_PADDING   = 50;
constexpr float    MAX_BORDER           = 10;

// The example is also the default, so the two cannot drift apart
static const char DEFAULT_CONFIG[] = {
#embed "../../examples/brim.lua"
};

typedef struct {
    Config    *config;
    Arena     *arena;
    lua_State *L;              // Has the layers while they are read
    String     icon_themes[2]; // Whose icons brim.lua and settings.toml want, if `icons` is a text there
    IconSet    theme_icons;
} Target;

static Table table_at(lua_State *L, Target *target, const char *path) {
    return (Table){ .L           = L,
                    .path        = path,
                    .arena       = target->arena,
                    .palette     = &target->config->colors,
                    .warning     = target->config->warning,
                    .warning_cap = sizeof(target->config->warning) };
}
// A number for all sides, or a table with some of them
static void read_margin(Table *in, Target *target, Margin *margin) {
    int type = table_type(in, "margin");
    if (type == LUA_TNUMBER) {
        float all = 0;
        table_number(in, "margin", 0, MAX_MARGIN, &all);
        *margin = (Margin){ all, all, all, all };
        return;
    }
    if (type != LUA_TNIL && type != LUA_TTABLE) {
        luaL_error(in->L, "'margin' must be a number, or a table with left, top, right and bottom");
    }
    if (table_get(in, "margin", LUA_TTABLE)) {
        Table sides = table_at(in->L, target, "margin.");
        *margin     = (Margin){};
        table_number(&sides, "left", 0, MAX_SIDE_MARGIN, &margin->left);
        table_number(&sides, "top", 0, MAX_MARGIN, &margin->top);
        table_number(&sides, "right", 0, MAX_SIDE_MARGIN, &margin->right);
        table_number(&sides, "bottom", 0, MAX_MARGIN, &margin->bottom);
        table_end(&sides);
        lua_pop(in->L, 1);
    }
}

static void read_monitor(Table *in, int *out) {
    lua_State *L    = in->L;
    int        type = table_type(in, "monitor");
    if (type == LUA_TNUMBER) {
        float value = 0;
        table_number(in, "monitor", 1, 99, &value);
        *out = (int)value;
        return;
    }
    String name = {};
    table_string(in, "monitor", &name);
    if (StrEq(name, S("primary"))) {
        *out = MONITOR_PRIMARY;
    } else if (StrEq(name, S("secondary"))) {
        *out = MONITOR_SECONDARY;
    } else if (type != LUA_TNIL) {
        luaL_error(L, "'%smonitor' must be \"primary\", \"secondary\" or a number", in->path);
    }
}

static void read_display(Table *in, Display *out) {
    String name = {};
    table_string(in, "display", &name);
    if (StrEq(name, S("text"))) {
        *out = DISPLAY_TEXT;
    } else if (StrEq(name, S("telltale"))) {
        *out = DISPLAY_TELLTALE;
    } else if (StrEq(name, S("extended"))) {
        *out = DISPLAY_EXTENDED;
    } else if (name.data != nullptr) {
        luaL_error(in->L, "'%sdisplay' must be \"text\", \"telltale\" or \"extended\"", in->path);
    }
}

static void check_status_count(Table *in, size_t count, const char *key) {
    if (count == MAX_STATUSES) {
        luaL_error(in->L, "'%s%s' has more than %d names", in->path, key, (int)MAX_STATUSES);
    }
}

static void set_icon(Table *in, WidgetConfig *widget, String status, String icon, bool for_all) {
    size_t i = 0;
    while (i < widget->icon_count && !StrEq(widget->icons[i].status, status)) {
        i++;
    }
    if (i == widget->icon_count) {
        check_status_count(in, i, "icons");
        widget->icons = widget->icons != nullptr ? widget->icons : arena_new(in->arena, StatusIcon, MAX_STATUSES);
        widget->icons[widget->icon_count++] =
            (StatusIcon){ .status = StrNewSize(in->arena, status.data, status.length), .for_all = for_all };
    }
    widget->icons[i].icon    = StrNewSize(in->arena, icon.data, icon.length);
    widget->icons[i].for_all = widget->icons[i].for_all && for_all;
}

// icons = { offline = "\u{F384}" }. Only the widget knows which names there are.
static void read_icons(Table *in, WidgetConfig *widget, bool for_all) {
    lua_State *L = in->L;
    if (!table_get(in, "icons", LUA_TTABLE)) {
        return;
    }
    for (lua_pushnil(L); lua_next(L, -2) != 0; lua_pop(L, 1)) {
        if (lua_type(L, -2) != LUA_TSTRING || lua_type(L, -1) != LUA_TSTRING) {
            luaL_error(L, "'%sicons' must contain texts with the names of statuses", in->path);
        }
        size_t      name_length = 0, length = 0;
        const char *name = lua_tolstring(L, -2, &name_length), *icon = lua_tolstring(L, -1, &length);
        set_icon(in, widget, str_view(name, name_length), str_view(icon, length), for_all);
    }
    lua_pop(L, 1);
}

static StatusLook *add_look(Table *in, WidgetConfig *widget, String status, bool for_all) {
    for (size_t i = 0; i < widget->look_count; i++) {
        if (StrEq(widget->looks[i].status, status)) {
            widget->looks[i].for_all = widget->looks[i].for_all && for_all;
            return &widget->looks[i];
        }
    }
    check_status_count(in, widget->look_count, "");
    widget->looks    = widget->looks != nullptr ? widget->looks : arena_new(in->arena, StatusLook, MAX_STATUSES);
    StatusLook *look = &widget->looks[widget->look_count++];
    *look            = (StatusLook){ .status = StrNewSize(in->arena, status.data, status.length), .for_all = for_all };
    return look;
}

// styles = { cpu = { high = { background = "red/30" } } }: every other table in a style is the look of a status
static void read_looks(Table *in, WidgetConfig *widget, bool for_all) {
    lua_State *L = in->L;
    for (lua_pushnil(L); lua_next(L, -2) != 0; lua_pop(L, 1)) {
        if (lua_type(L, -2) != LUA_TSTRING || !lua_istable(L, -1) || strcmp(lua_tostring(L, -2), "icons") == 0) {
            continue;
        }
        size_t      length = 0;
        const char *name   = lua_tolstring(L, -2, &length);
        char        path[96];
        snprintf(path, sizeof(path), "%s%.30s.", in->path, name);
        Table       table = { .L           = L,
                              .path        = path,
                              .arena       = in->arena,
                              .palette     = in->palette,
                              .warning     = in->warning,
                              .warning_cap = in->warning_cap };
        StatusLook *look  = add_look(in, widget, str_view(name, length), for_all);
        table_know(in, name);
        table_color(&table, "foreground", &look->foreground);
        table_color(&table, "background", &look->background);
        table_color(&table, "border", &look->border);
        table_end(&table);
    }
}
// Where the layers are on the stack of read_layers, after the target. A later one wins.
enum {
    LAYER_LOOK = 2,
    LAYER_DEFAULTS,
    LAYER_THEME,
    LAYER_OWN,
    LAYER_SETTINGS,
    // The themes in `icon_themes`, in the same order as the two layers
    LAYER_OWN_ICONS,
    LAYER_SETTINGS_ICONS
};

// What a style and a widget may set. `for_all` is the style of all widgets.
static void read_style(Table *in, WidgetConfig *widget, bool for_all) {
    read_display(in, &widget->display);
    read_icons(in, widget, for_all);
    table_string(in, "icon", &widget->icon);
    table_color(in, "foreground", &widget->foreground);
    table_color(in, "alert", &widget->alert);
    table_string(in, "icon_font", &widget->icon_font);
    table_color(in, "background", &widget->background);
    table_color(in, "border", &widget->border);
    table_number(in, "border_width", 0.5, MAX_BORDER, &widget->border_width);
    table_number(in, "padding", 0, MAX_WIDGET_PADDING, &widget->padding);
    table_number(in, "radius", 0, 100, &widget->radius);
    table_number(in, "max_width", 20, 10000, &widget->max_width);
    table_number(in, "image_size", 8, 200, &widget->image_size);
    table_number(in, "image_radius", 0, 100, &widget->image_radius);
}

// styles = { all = {}, cpu = {} }, from every layer. check_styles has made sure that they are valid.
static void apply_styles(Target *target, WidgetConfig *widget) {
    lua_State   *L       = target->L;
    const String names[] = { S("all"), widget->type };
    for (size_t i = 0; i < 2; i++) {
        for (int layer = LAYER_LOOK; layer <= LAYER_OWN; layer++) {
            int top = lua_gettop(L);
            if (lua_getfield(L, layer, "styles") == LUA_TTABLE) {
                lua_pushlstring(L, names[i].data, names[i].length);
                if (lua_gettable(L, -2) == LUA_TTABLE) {
                    Table style = table_at(L, target, "styles.");
                    read_style(&style, widget, i == 0);
                    read_looks(&style, widget, i == 0);
                    // Its mistakes and unknown settings are known already
                }
            }
            lua_settop(L, top);
        }
    }
}

static void check_styles(Table *in, Target *target) {
    lua_State *L = in->L;
    if (!table_get(in, "styles", LUA_TTABLE)) {
        return;
    }
    for (lua_pushnil(L); lua_next(L, -2) != 0; lua_pop(L, 1)) {
        if (lua_type(L, -2) != LUA_TSTRING || !lua_istable(L, -1)) {
            luaL_error(L, "'%sstyles' must contain tables with the names of widget types, or 'all'", in->path);
        }
        WidgetConfig unused   = {};
        char         path[64] = {};
        snprintf(path, sizeof(path), "%sstyles.%.30s.", in->path, lua_tostring(L, -2));
        Table style = table_at(L, target, path);
        read_style(&style, &unused, false);
        read_looks(&style, &unused, false);
        table_end(&style);
    }
    lua_pop(L, 1);
}

static void read_panel_look(Table *in, Target *target, PanelLook *look) {
    if (table_get(in, "panel", LUA_TTABLE)) {
        Table table = table_at(in->L, target, "panel.");
        table_background(&table, "background", &look->background);
        table_color(&table, "foreground", &look->foreground);
        table_color(&table, "hover", &look->hover);
        table_color(&table, "accent", &look->accent);
        table_color(&table, "control", &look->control);
        table_color(&table, "focus", &look->focus);
        table_color(&table, "border", &look->border);
        table_number(&table, "border_width", 0.5, MAX_BORDER, &look->border_width);
        table_number(&table, "radius", 0, 40, &look->radius);
        table_end(&table);
        lua_pop(in->L, 1);
    }
}

static void read_place(Table *in, WidgetConfig *widget) {
    String units = {};
    bool   north = table_type(in, "latitude") != LUA_TNIL, east = table_type(in, "longitude") != LUA_TNIL;
    table_string(in, "provider", &widget->provider);
    table_string(in, "location", &widget->location);
    table_number(in, "latitude", -90, 90, &widget->latitude);
    table_number(in, "longitude", -180, 180, &widget->longitude);
    if (north != east) {
        luaL_error(in->L, "'%slatitude' and 'longitude' need each other", in->path);
    }
    widget->has_position = north;
    table_string(in, "units", &units);
    widget->imperial = StrEq(units, S("imperial"));
    if (units.data != nullptr && !widget->imperial && !StrEq(units, S("metric"))) {
        luaL_error(in->L, "'%sunits' must be \"metric\" or \"imperial\"", in->path);
    }
}

static void read_show(Table *in, TrayShow *out) {
    String name = {};
    table_string(in, "show", &name);
    if (StrEq(name, S("all"))) {
        *out = SHOW_ALL;
    } else if (StrEq(name, S("none"))) {
        *out = SHOW_NONE;
    } else if (name.data != nullptr && !StrEq(name, S("pinned"))) {
        luaL_error(in->L, "'%sshow' must be \"pinned\", \"all\" or \"none\"", in->path);
    }
}

// Whether something is drawn around the text, at least sometimes
static bool has_edges(const WidgetConfig *widget) {
    bool edges = widget->background != 0 || widget->border != 0;
    for (size_t i = 0; i < widget->look_count; i++) {
        edges = edges || widget->looks[i].background != 0 || widget->looks[i].border != 0;
    }
    return edges;
}

// Widget types of scripts

// statuses = { { name = "running", icon = "\u{E768}" }, { name = "over", icon = "\u{E7BA}", alert = true } }
static StatusList read_statuses(Table *in, Target *target) {
    lua_State *L = in->L;
    if (!table_get(in, "statuses", LUA_TTABLE)) {
        return (StatusList){};
    }
    size_t count = lua_rawlen(L, -1);
    check_status_count(in, count < MAX_STATUSES ? 0 : MAX_STATUSES, "statuses");
    WidgetStatus *items = arena_new(target->arena, WidgetStatus, count);
    for (size_t i = 0; i < count; i++) {
        String name = {}, icon = {};
        char   path[96];
        snprintf(path, sizeof(path), "%sstatuses[%zu].", in->path, i + 1);
        if (lua_rawgeti(L, -1, (lua_Integer)i + 1) != LUA_TTABLE) {
            luaL_error(L, "'%sstatuses' must contain tables with a name and an icon", in->path);
        }
        Table table = table_at(L, target, path);
        table_string(&table, "name", &name);
        table_string(&table, "icon", &icon);
        table_bool(&table, "alert", &items[i].alert);
        if (name.length == 0 || icon.length == 0) {
            luaL_error(L, "'%sname' and 'icon' are needed", path);
        }
        items[i].name = name.data;
        items[i].icon = icon.data;
        table_end(&table);
        lua_pop(L, 1);
    }
    lua_pop(L, 1);
    return (StatusList){ items, count };
}

static void read_type(Target *target, const char *name, OwnType *type) {
    lua_State *L       = target->L;
    float      seconds = 1;
    char       path[64];
    snprintf(path, sizeof(path), "%.40s.", name);
    Table in       = table_at(L, target, path);
    type->name     = StrNewSize(target->arena, (char *)name, strlen(name));
    type->statuses = read_statuses(&in, target);
    table_string(&in, "label", &type->label);
    table_string(&in, "panel", &type->panel);
    table_number(&in, "interval", 0.1, 86400, &seconds);
    type->interval_ms = (uint32_t)(seconds * 1000);
    table_bool(&in, "animated", &type->animated);
    table_function(&in, "update", &type->update);
    table_function(&in, "on_click", &type->on_click);
    table_function(&in, "on_scroll", &type->on_scroll);
    if (type->update == LUA_NOREF) {
        luaL_error(L, "'%supdate' is missing: a widget type needs that function", path);
    }
    type->settings = LUA_NOREF;
    if (table_get(&in, "settings", LUA_TTABLE)) {
        type->settings = luaL_ref(L, LUA_REGISTRYINDEX);
    }
    table_end(&in);
}

// Those of brim.widget
static void read_types(Target *target) {
    lua_State   *L    = target->L;
    OwnTypeList *list = &target->config->types;
    if (lua_getfield(L, LUA_REGISTRYINDEX, SCRIPT_WIDGETS) == LUA_TTABLE) {
        list->items = arena_new(target->arena, OwnType, MAX_TYPES);
        for (lua_pushnil(L); lua_next(L, -2) != 0; lua_pop(L, 1)) {
            if (list->count == MAX_TYPES) {
                luaL_error(L, "there are more than %d widget types", (int)MAX_TYPES);
            }
            read_type(target, lua_tostring(L, -2), &list->items[list->count++]);
        }
    }
    lua_pop(L, 1);
}

static const OwnType *find_type(const OwnTypeList *list, String name) {
    for (size_t i = 0; i < list->count; i++) {
        if (StrEq(list->items[i].name, name)) {
            return &list->items[i];
        }
    }
    return nullptr;
}

// Makes the table for `update`: what the type has as `settings`, with the values of this widget, and what is known
// about every widget
static void read_settings(Table *in, WidgetConfig *widget) {
    lua_State  *L     = in->L;
    int         own   = lua_gettop(L);
    size_t      count = 0;
    const char *shown = widget->display == DISPLAY_TELLTALE   ? "telltale"
                        : widget->display == DISPLAY_EXTENDED ? "extended"
                                                              : "text";
    lua_newtable(L);
    if (widget->own->settings > 0) {
        lua_rawgeti(L, LUA_REGISTRYINDEX, widget->own->settings);
        for (lua_pushnil(L); lua_next(L, -2) != 0; lua_pop(L, 1)) {
            if (lua_type(L, -2) != LUA_TSTRING || ++count > MAX_SETTINGS) {
                luaL_error(L, "%s: 'settings' must have up to %d names with their defaults", widget->type.data,
                           (int)MAX_SETTINGS);
            }
            const char *key = lua_tostring(L, -2);
            table_know(in, key);
            if (lua_getfield(L, own, key) == LUA_TNIL) {
                lua_pop(L, 1);
                lua_pushvalue(L, -1);
            } else if (lua_type(L, -1) != lua_type(L, -2)) {
                luaL_error(L, "'%s%s' must be a %s", in->path, key, luaL_typename(L, -2));
            }
            lua_setfield(L, own + 1, key);
        }
        lua_pop(L, 1);
    }
    lua_pushlstring(L, widget->name.data != nullptr ? widget->name.data : "", widget->name.length);
    lua_setfield(L, -2, "name");
    lua_pushstring(L, shown);
    lua_setfield(L, -2, "display");
    widget->settings = luaL_ref(L, LUA_REGISTRYINDEX);
}

static void read_widget(lua_State *L, Target *target, const char *path, WidgetConfig *widget) {
    luaL_checktype(L, -1, LUA_TTABLE);
    Table in      = table_at(L, target, path);
    float seconds = 0;
    table_string(&in, "type", &widget->type);
    if (widget->type.length == 0) {
        luaL_error(L, "every widget needs a 'type'");
    }
    widget->own = find_type(&target->config->types, widget->type);
    table_string(&in, "name", &widget->name);
    for (size_t i = 0; i < widget->name.length; i++) {
        if ((unsigned char)widget->name.data[i] <= ' ') {
            luaL_error(L, "'%sname' must not contain spaces", path);
        }
    }
    table_string(&in, "format", &widget->format);
    table_number(&in, "interval", 0.1, 86400, &seconds);
    widget->interval_ms = (uint32_t)(seconds * 1000);
    table_function(&in, "update", &widget->update);
    table_function(&in, "on_click", &widget->on_click);
    table_function(&in, "on_scroll", &widget->on_scroll);
    if (widget->own != nullptr) {
        widget->update    = widget->update > 0 ? widget->update : widget->own->update;
        widget->on_click  = widget->on_click > 0 ? widget->on_click : widget->own->on_click;
        widget->on_scroll = widget->on_scroll > 0 ? widget->on_scroll : widget->own->on_scroll;
    }
    read_monitor(&in, &widget->monitor);
    table_string(&in, "panel", &widget->panel);
    table_bool(&in, "clickable", &widget->clickable);
    if (widget->own == nullptr && StrEq(widget->type, S("weather"))) {
        read_place(&in, widget);
    }
    if (widget->own == nullptr && StrEq(widget->type, S("systray"))) {
        read_show(&in, &widget->show);
    }
    table_string(&in, "label", &widget->label);
    table_string(&in, "image", &widget->image); // Not in a style: a theme must not make Brim read files
    widget->padding      = -1;
    widget->radius       = 5;
    widget->max_width    = 400;
    widget->border_width = 1;
    widget->alert        = palette_color(&target->config->colors, S("red"), 0);
    apply_styles(target, widget);
    widget->display_styled = table_type(&in, "display") == LUA_TNIL;
    read_style(&in, widget, false);
    if (widget->padding < 0) {
        widget->padding = has_edges(widget) ? 8 : 0;
    }
    if (widget->own != nullptr) {
        read_settings(&in, widget);
    }
    table_end(&in);
}

static void read_widgets(Table *in, Target *target, const char *key, WidgetList *list) {
    lua_State *L = in->L;
    if (!table_get(in, key, LUA_TTABLE)) {
        return;
    }
    size_t count = lua_rawlen(L, -1);
    if (count > MAX_WIDGETS_PER_SIDE) {
        luaL_error(L, "'%s' has more than %d widgets", key, (int)MAX_WIDGETS_PER_SIDE);
    }
    WidgetConfig *items = arena_new(target->arena, WidgetConfig, count);
    for (size_t i = 0; i < count; i++) {
        char path[32];
        snprintf(path, sizeof(path), "%s[%zu].", key, i + 1);
        lua_rawgeti(L, -1, (lua_Integer)i + 1);
        read_widget(L, target, path, &items[i]);
        lua_pop(L, 1);
    }
    *list = (WidgetList){ items, count };
    lua_pop(L, 1);
}

static PanelConfig *add_panel(Target *target, String name) {
    PanelList *list = &target->config->panels;
    for (size_t i = 0; i < list->count; i++) {
        if (StrEq(list->items[i].name, name)) {
            return &list->items[i];
        }
    }
    if (list->count == MAX_PANELS) {
        luaL_error(target->L, "there are more than %d 'panels'", (int)MAX_PANELS);
    }
    list->items        = list->items != nullptr ? list->items : arena_new(target->arena, PanelConfig, MAX_PANELS);
    PanelConfig *panel = &list->items[list->count++];
    panel->name        = StrNewSize(target->arena, name.data, name.length);
    return panel;
}

// { name = { build = function } }, from the table on top of the stack. The last one with a name counts.
static void read_panels(Target *target) {
    lua_State *L = target->L;
    for (lua_pushnil(L); lua_next(L, -2) != 0; lua_pop(L, 1)) {
        if (lua_type(L, -2) != LUA_TSTRING || !lua_istable(L, -1)) {
            luaL_error(L, "'panels' must contain tables with names");
        }
        size_t       length;
        const char  *name     = lua_tolstring(L, -2, &length);
        float        seconds  = 0;
        char         path[64] = {};
        PanelConfig *panel    = add_panel(target, str_view(name, length));
        *panel                = (PanelConfig){ .name = panel->name, .colors = &target->config->colors };
        snprintf(path, sizeof(path), "panels.%.40s.", name);
        Table table = table_at(L, target, path);
        table_function(&table, "build", &panel->build);
        if (panel->build == LUA_NOREF) {
            luaL_error(L, "'%sbuild' is missing: a panel needs that function", path);
        }
        table_number(&table, "width", 40, 1000, &panel->width);
        table_number(&table, "interval", 0.1, 86400, &seconds);
        panel->interval_ms = (uint32_t)(seconds * 1000);
        table_end(&table);
    }
}

static void read_backdrop(Table *in, BackdropKind *out) {
    static const struct {
        char        *name;
        BackdropKind kind;
    } KINDS[]    = { { "none", BACKDROP_NONE },
                     { "acrylic", BACKDROP_ACRYLIC },
                     { "mica", BACKDROP_MICA },
                     { "mica_alt", BACKDROP_MICA_ALT },
                     { "glass", BACKDROP_GLASS } };
    String name  = {};
    bool   found = false;
    table_string(in, "backdrop", &name);
    for (size_t i = 0; i < sizeof(KINDS) / sizeof(KINDS[0]); i++) {
        if (StrEq(name, s(KINDS[i].name))) {
            *out  = KINDS[i].kind;
            found = true;
        }
    }
    if (name.data != nullptr && !found) {
        luaL_error(in->L, "'%sbackdrop' must be \"none\", \"acrylic\", \"mica\", \"mica_alt\" or \"glass\"", in->path);
    }
}

static void read_taskbar(Table *in, TaskbarMode *out) {
    static const struct {
        char       *name;
        TaskbarMode mode;
    } MODES[]    = { { "show", TASKBAR_SHOW }, { "auto_hide", TASKBAR_AUTO_HIDE }, { "hidden", TASKBAR_HIDDEN } };
    String name  = {};
    bool   found = false;
    table_string(in, "taskbar", &name);
    for (size_t i = 0; i < sizeof(MODES) / sizeof(MODES[0]); i++) {
        if (StrEq(name, s(MODES[i].name))) {
            *out  = MODES[i].mode;
            found = true;
        }
    }
    if (name.data != nullptr && !found) {
        luaL_error(in->L, "'%staskbar' must be \"show\", \"auto_hide\" or \"hidden\"", in->path);
    }
}

static void read_position(Table *in, bool *bottom) {
    String position = {};
    table_string(in, "position", &position);
    if (position.data != nullptr) {
        *bottom = StrEq(position, S("bottom"));
        if (!*bottom && !StrEq(position, S("top"))) {
            luaL_error(in->L, "'%sposition' must be \"top\" or \"bottom\"", in->path);
        }
    }
}

// Only a configuration can take the icons of another theme. A theme can inherit from it.
static void read_own_icons(Table *in, Target *target, int layer) {
    lua_State *L     = in->L;
    IconSet   *icons = &target->config->icons;
    if (layer < LAYER_OWN || table_type(in, "icons") != LUA_TSTRING) {
        icons_read(in, icons);
    } else if (StrEq(target->icon_themes[layer - LAYER_OWN], S(ICONS_OF_THEME))) {
        *icons = target->theme_icons;
    } else {
        *icons = (IconSet){};
        lua_pushvalue(L, layer - LAYER_OWN + LAYER_OWN_ICONS);
        Table from = table_at(L, target, "theme.");
        icons_read(&from, icons);
        lua_pop(L, 1);
    }
    if (layer == LAYER_THEME) {
        target->theme_icons = *icons;
    }
}

static bool has_text(lua_State *L, int layer, const char *table, const char *key) {
    bool found = false;
    if (lua_getfield(L, layer, table) == LUA_TTABLE) {
        found = lua_getfield(L, -1, key) == LUA_TSTRING;
        lua_pop(L, 1);
    }
    lua_pop(L, 1);
    return found;
}

// What a theme may set
static void read_look(Table *in, Target *target, int layer) {
    lua_State *L      = in->L;
    Config    *config = target->config;
    table_type(in, "colors"); // read_layers has read them
    table_number(in, "height", 16, 200, &config->height);
    read_margin(in, target, &config->margin);
    table_number(in, "padding", 0, MAX_PADDING, &config->padding);
    table_number(in, "spacing", 0, 200, &config->spacing);
    table_number(in, "radius", 0, 100, &config->radius);
    read_position(in, &config->bottom);
    read_backdrop(in, &config->backdrop);
    table_background(in, "background", &config->background);
    table_color(in, "foreground", &config->foreground);
    table_color(in, "hover", &config->hover);
    table_color(in, "border", &config->border);
    table_number(in, "border_width", 0.5, MAX_BORDER, &config->border_width);
    read_panel_look(in, target, &config->panel);
    table_type(in, "styles"); // read_layers has checked them, and each widget reads its own
    if (table_get(in, "font", LUA_TTABLE)) {
        Table font = table_at(L, target, "font.");
        table_string(&font, "family", &config->font_family);
        table_number(&font, "size", 6, 100, &config->font_size);
        table_string(&font, "icons", &config->icon_font);
        table_end(&font);
        lua_pop(L, 1);
    }
    read_own_icons(in, target, layer);
    // Icons that the user gives as codes are most likely from the font they chose for the others. A theme does not know
    // about those codes.
    if (layer == LAYER_OWN && has_text(L, layer, "icons", "font") && !has_text(L, layer, "font", "icons")) {
        config->icon_font = config->icons.font;
    }
}

// What only a configuration may set
static void read_rest(Table *in, Target *target) {
    Config *config = target->config;
    table_type(in, "theme"); // config_load has read it
    table_bool(in, "auto_hide", &config->auto_hide);
    table_bool(in, "reserve_space", &config->reserve_space);
    table_bool(in, "gpu", &config->gpu);
    read_taskbar(in, &config->taskbar);
    read_widgets(in, target, "left", &config->widgets[SIDE_LEFT]);
    read_widgets(in, target, "center", &config->widgets[SIDE_CENTER]);
    read_widgets(in, target, "right", &config->widgets[SIDE_RIGHT]);
    if (table_get(in, "panels", LUA_TTABLE)) {
        read_panels(target);
        lua_pop(in->L, 1);
    }
}

static bool layer_has(lua_State *L, int layer, const char *key) {
    bool found = lua_getfield(L, layer, key) != LUA_TNIL;
    lua_pop(L, 1);
    return found;
}

// Tells the user why a theme does not show
static void find_overridden(lua_State *L, Config *config) {
    static const char *const KEYS[] = { "position", "height",       "margin",     "padding",  "spacing",
                                        "radius",   "background",   "foreground", "hover",    "font",
                                        "border",   "border_width", "panel",      "backdrop", "icons" };
    size_t                   used   = 0;
    for (size_t i = 0; i < sizeof(KEYS) / sizeof(KEYS[0]) && used < sizeof(config->overridden); i++) {
        bool themed = layer_has(L, LAYER_THEME, KEYS[i]) ||
                      // The foreground of every theme is its color `text`
                      (config->theme.length > 0 && strcmp(KEYS[i], "foreground") == 0);
        if (themed && (layer_has(L, LAYER_OWN, KEYS[i]) || layer_has(L, LAYER_SETTINGS, KEYS[i]))) {
            used += (size_t)snprintf(config->overridden + used, sizeof(config->overridden) - used, "%s%s",
                                     used > 0 ? ", " : "", KEYS[i]);
        }
    }
}
static int read_layers(lua_State *L) {
    Target *target = lua_touserdata(L, 1);
    target->L      = L;
    luaL_checkstack(L, 20, nullptr);
    for (int i = LAYER_LOOK; i <= LAYER_OWN; i++) { // The colors of all first, so every layer can use and change them
        if (!lua_istable(L, i)) {
            return luaL_error(L, "the configuration must return a table");
        }
        lua_pushvalue(L, i);
        Table in = { .L = L, .path = i == LAYER_THEME ? "theme." : "", .arena = target->arena };
        table_palette(&in, "colors", target->arena, MAX_COLORS, &target->config->colors);
        lua_pop(L, 1);
    }
    for (int i = LAYER_LOOK; i <= LAYER_OWN; i++) { // Before the first widget uses them
        lua_pushvalue(L, i);
        Table in = table_at(L, target, i == LAYER_THEME ? "theme." : "");
        check_styles(&in, target);
        lua_pop(L, 1);
    }
    read_types(target);
    if (lua_getfield(L, LUA_REGISTRYINDEX, SCRIPT_PANELS) == LUA_TTABLE) {
        read_panels(target);
    }
    lua_pop(L, 1);
    for (int i = LAYER_LOOK; i <= LAYER_OWN; i++) {
        lua_pushvalue(L, i);
        Table in = table_at(L, target, i == LAYER_THEME ? "theme." : "");
        read_look(&in, target, i);
        if (i == LAYER_DEFAULTS || i == LAYER_OWN) {
            read_rest(&in, target);
        }
        table_end(&in);
        lua_pop(L, 1);
    }
    settings_note(L, LAYER_LOOK, LAYER_OWN);
    lua_pushvalue(L, LAYER_SETTINGS);
    Table in = table_at(L, target, "settings.toml: ");
    read_look(&in, target, LAYER_SETTINGS);
    read_rest(&in, target);
    lua_pop(L, 1);
    icons_choose(&target->config->icons, target->config->icon_font);
    find_overridden(L, target->config);
    return 0;
}

// Leaves the result of the source text on the stack
static bool evaluate(Script *script, String source, const char *name, char *error, size_t cap) {
    return script_load(script, source, name, error, cap) && script_call(script, 0, 1, LOAD_BUDGET_MS, error, cap);
}

// Takes the target, the defaults, the user's configuration and the content of settings.toml. Returns the layer for
// that, and finds the name of the theme.
static int add_settings(lua_State *L) {
    Target *target                   = lua_touserdata(L, 1);
    target->config->settings_dropped = settings_layer(L, 2, 3, 4);
    for (int i = 3; i <= 5; i += 2) {
        if (lua_istable(L, i)) {
            lua_pushvalue(L, i);
            Table in = { .L = L, .path = "", .arena = target->arena };
            table_string(&in, "theme", &target->config->theme);
            if (table_type(&in, "icons") == LUA_TSTRING) {
                table_string(&in, "icons", &target->icon_themes[i == 5]);
            }
            lua_pop(L, 1);
        }
    }
    return 1;
}

// Leaves the layer on the stack, on which are the defaults and the user's configuration
static bool push_settings(Target *target, Script *script, String saved, char *error, size_t cap) {
    lua_State *L   = script->L;
    int        own = lua_gettop(L);
    lua_pushcfunction(L, add_settings);
    lua_pushlightuserdata(L, target);
    lua_pushvalue(L, own - 1);
    lua_pushvalue(L, own);
    if (saved.length == 0) {
        lua_pushnil(L);
    } else if (!toml_push(script, saved, error, cap)) {
        return false;
    }
    return script_call(script, 4, 1, LOAD_BUDGET_MS, error, cap);
}

static bool find_theme(Target *target, Script *script, const ConfigInput *input, char *error, size_t cap) {
    Config *config = target->config;
    if (input->theme.length > 0) {
        config->theme = StrNewSize(target->arena, input->theme.data, input->theme.length);
    }
    return config->theme.length == 0
               ? evaluate(script, S("return {}"), "=no theme", error, cap)
               : theme_push(script, target->arena, input->themes, config->theme, input->look.dark, error, cap);
}

static bool push_icon_theme(Target *target, Script *script, const ConfigInput *input, String name, char *error,
                            size_t cap) {
    char reason[256] = {};
    if (name.data == nullptr || StrEq(name, S(ICONS_OF_THEME))) {
        return evaluate(script, S("return {}"), "=no icons", error, cap);
    }
    if (!theme_push(script, target->arena, input->themes, name, input->look.dark, reason, sizeof(reason))) {
        snprintf(error, cap, "'icons': %s", reason);
        return false;
    }
    return true;
}

bool config_load(Config *config, Script *script, Arena *arena, const ConfigInput *input, char *error, size_t cap) {
    *config           = (Config){ .colors.windows = { S("windows_accent"), input->look.accent | 0xFF000000 } };
    Target     target = { .config = config, .arena = arena };
    lua_State *L      = script->L;
    int        top    = lua_gettop(L);
    lua_pushcfunction(L, read_layers);
    lua_pushlightuserdata(L, &target);
    bool ok = theme_push(script, arena, nullptr, S("default"), input->look.dark, error, cap) &&
              evaluate(script, str_view(DEFAULT_CONFIG, sizeof(DEFAULT_CONFIG)), "=defaults", error, cap) &&
              evaluate(script, input->source.length > 0 ? input->source : S("return {}"), "=brim.lua", error, cap) &&
              push_settings(&target, script, input->settings, error, cap) &&
              find_theme(&target, script, input, error, cap);
    if (ok) {
        lua_insert(L, -3); // The theme goes below the user's configuration
        ok = push_icon_theme(&target, script, input, target.icon_themes[0], error, cap) &&
             push_icon_theme(&target, script, input, target.icon_themes[1], error, cap) &&
             script_call(script, LAYER_SETTINGS_ICONS, 0, LOAD_BUDGET_MS, error, cap);
    }
    // An empty file may be one that an editor is just saving
    config->settings_dropped = config->settings_dropped && input->source.length > 0;
    lua_settop(L, top);
    return ok;
}
