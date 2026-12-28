#include "script/theme.h"

#include "platform/file.h"
#include "script/toml.h"

#include "lauxlib.h"

#include <stdio.h>
#include <string.h>

constexpr size_t   MAX_THEME_BYTES = 256 * 1024;
constexpr int      MAX_ANCESTORS   = 8;
constexpr uint32_t THEME_BUDGET_MS = 500;

static const char DEFAULT[] = {
#embed "../../themes/default.toml"
};
static const char LIGHT[] = {
#embed "../../themes/light.toml"
};
static const char SYSTEM[] = {
#embed "../../themes/system.toml"
};
static const char NORD[] = {
#embed "../../themes/nord.toml"
};
static const char CATPPUCCIN_LATTE[] = {
#embed "../../themes/catppuccin-latte.toml"
};
static const char CATPPUCCIN_FRAPPE[] = {
#embed "../../themes/catppuccin-frappe.toml"
};
static const char CATPPUCCIN_MACCHIATO[] = {
#embed "../../themes/catppuccin-macchiato.toml"
};
static const char CATPPUCCIN_MOCHA[] = {
#embed "../../themes/catppuccin-mocha.toml"
};
static const char FLUENT[] = {
#embed "../../themes/fluent.toml"
};
static const char NOTO_EMOJI[] = {
#embed "../../themes/noto-emoji.toml"
};
static const char NOTO_COLOR_EMOJI[] = {
#embed "../../themes/noto-color-emoji.toml"
};
static const char NERD_FONT[] = {
#embed "../../themes/nerd-font.toml"
};
static const char OXYGEN[] = {
#embed "../../themes/oxygen.toml"
};

static const struct {
    char       *name;
    const char *source;
    size_t      length;
} BUILT_IN[] = {
    { "default", DEFAULT, sizeof(DEFAULT) },
    { "light", LIGHT, sizeof(LIGHT) },
    { "system", SYSTEM, sizeof(SYSTEM) },
    { "nord", NORD, sizeof(NORD) },
    { "catppuccin-latte", CATPPUCCIN_LATTE, sizeof(CATPPUCCIN_LATTE) },
    { "catppuccin-frappe", CATPPUCCIN_FRAPPE, sizeof(CATPPUCCIN_FRAPPE) },
    { "catppuccin-macchiato", CATPPUCCIN_MACCHIATO, sizeof(CATPPUCCIN_MACCHIATO) },
    { "catppuccin-mocha", CATPPUCCIN_MOCHA, sizeof(CATPPUCCIN_MOCHA) },
    { "fluent", FLUENT, sizeof(FLUENT) },
    { "noto-emoji", NOTO_EMOJI, sizeof(NOTO_EMOJI) },
    { "noto-color-emoji", NOTO_COLOR_EMOJI, sizeof(NOTO_COLOR_EMOJI) },
    { "nerd-font", NERD_FONT, sizeof(NERD_FONT) },
    { "oxygen", OXYGEN, sizeof(OXYGEN) },
};
constexpr size_t BUILT_IN_COUNT = sizeof(BUILT_IN) / sizeof(BUILT_IN[0]);

static String built_in(String name) {
    for (size_t i = 0; i < BUILT_IN_COUNT; i++) {
        if (StrEq(s(BUILT_IN[i].name), name)) {
            return str_view(BUILT_IN[i].source, BUILT_IN[i].length);
        }
    }
    return (String){};
}

// Where a theme of the user would be
static bool own_path(Arena *arena, const wchar_t *folder, String name, const wchar_t *extension, wchar_t path[1024]) {
    return folder != nullptr && file_is_name(name) &&
           swprintf(path, 1024, L"%ls\\%ls.%ls", folder, str_to_wide(arena, name).data, extension) > 0;
}

static bool read_source(Arena *arena, const wchar_t *folder, String name, String *source, char *error, size_t cap) {
    wchar_t path[1024];
    *source = (String){};
    if (own_path(arena, folder, name, L"toml", path) && !file_read(arena, path, MAX_THEME_BYTES, source)) {
        snprintf(error, cap, "the theme '" STR_FMT "' cannot be read", STR_ARG(name));
        return false;
    }
    if (source->length == 0 && own_path(arena, folder, name, L"lua", path) && file_stamp(path) != 0) {
        snprintf(error, cap,
                 "themes are TOML files now: rewrite " STR_FMT ".lua as " STR_FMT ".toml, as docs/themes.md shows",
                 STR_ARG(name), STR_ARG(name));
        return false;
    }
    if (source->length == 0) {
        *source = built_in(name);
    }
    if (source->length == 0) {
        snprintf(error, cap, "there is no theme '" STR_FMT "'", STR_ARG(name));
        return false;
    }
    return true;
}

static bool has_field(lua_State *L, int table, const char *key) {
    lua_pushstring(L, key);
    bool has = lua_rawget(L, table) != LUA_TNIL;
    lua_pop(L, 1);
    return has;
}

// Whether a table replaces the old one as a whole, instead of adding to it. A margin means all four sides, whichever of
// them it names, and icons with a font or folder of their own do not fit those for another one.
static bool is_whole(lua_State *L, int key, int value) {
    const char *name = lua_type(L, key) == LUA_TSTRING ? lua_tostring(L, key) : "";
    if (strcmp(name, "icons") != 0 || !lua_istable(L, value)) {
        return strcmp(name, "margin") == 0;
    }
    return has_field(L, value, "font") || has_field(L, value, "files");
}

// Puts everything in the table at `from` into the one at `to`, and does the same with the tables in them
static void merge(lua_State *L, int to, int from) {
    luaL_checkstack(L, 5, nullptr);
    lua_pushnil(L);
    while (lua_next(L, from) != 0) {
        int value = lua_gettop(L), key = value - 1, old = value + 1;
        lua_pushvalue(L, key);
        lua_rawget(L, to);
        if (lua_istable(L, value) && lua_istable(L, old) && !is_whole(L, key, value)) {
            merge(L, old, value);
        } else {
            lua_pushvalue(L, key);
            lua_pushvalue(L, value);
            lua_rawset(L, to);
        }
        lua_settop(L, key);
    }
}

static int merge_themes(lua_State *L) { // Takes the one that inherits and the other one, which it returns
    merge(L, 2, 1);
    return 1;
}

static void take_field(lua_State *L, const char *key, int type) {
    int found = lua_getfield(L, 1, key);
    if (found != LUA_TNIL && found != type) {
        luaL_error(L, "'theme.%s' must be a %s, not a %s", key, lua_typename(L, type), lua_typename(L, found));
    }
    lua_pushnil(L);
    lua_setfield(L, 1, key);
}

// Takes a theme and whether Windows is dark. Returns the theme with that variant, and the name it inherits or nil.
static int choose_variant(lua_State *L) {
    enum { THEME = 1, DARK, VARIANTS };
    bool dark = lua_toboolean(L, DARK);
    take_field(L, "light", LUA_TTABLE);
    take_field(L, "dark", LUA_TTABLE);
    if (lua_istable(L, VARIANTS + dark)) {
        merge(L, THEME, VARIANTS + dark);
    }
    lua_pushvalue(L, THEME);
    take_field(L, "inherits", LUA_TSTRING);
    return 2;
}

static bool push_theme(Script *script, Arena *arena, const wchar_t *folder, String name, bool dark, int ancestors,
                       char *error, size_t cap) {
    lua_State *L = script->L;
    String     source;
    char       reason[256] = {};
    if (!read_source(arena, folder, name, &source, error, cap)) {
        return false;
    }
    if (!toml_push(script, source, reason, sizeof(reason))) {
        snprintf(error, cap, "the theme '" STR_FMT "': %s", STR_ARG(name), reason);
        return false;
    }
    lua_pushcfunction(L, choose_variant);
    lua_insert(L, -2);
    lua_pushboolean(L, dark);
    if (!script_call(script, 2, 2, THEME_BUDGET_MS, error, cap)) {
        return false;
    }
    size_t      length = 0;
    const char *text   = lua_tolstring(L, -1, &length);
    String      parent = text != nullptr ? StrNewSize(arena, (char *)text, length) : (String){};
    lua_pop(L, 1);
    if (text == nullptr) {
        return true;
    }
    if (ancestors == MAX_ANCESTORS) {
        snprintf(error, cap, "the theme '" STR_FMT "' inherits from too many others, or from itself", STR_ARG(name));
        return false;
    }
    // One that replaces a built-in theme may inherit from that
    if (!push_theme(script, arena, StrEq(parent, name) ? nullptr : folder, parent, dark, ancestors + 1, error, cap)) {
        return false;
    }
    lua_pushcfunction(L, merge_themes);
    lua_insert(L, -3);
    return script_call(script, 2, 1, THEME_BUDGET_MS, error, cap);
}

bool theme_push(Script *script, Arena *arena, const wchar_t *folder, String name, bool dark, char *error, size_t cap) {
    int  top = lua_gettop(script->L);
    bool ok  = push_theme(script, arena, folder, name, dark, 0, error, cap);
    lua_settop(script->L, ok ? top + 1 : top);
    return ok;
}

bool theme_has_icons(Arena *arena, const wchar_t *folder, String name) {
    static const char WORD[] = "icons";
    constexpr size_t  LENGTH = sizeof(WORD) - 1;
    char              error[256];
    String            source;
    if (!read_source(arena, folder, name, &source, error, sizeof(error))) {
        return false;
    }
    for (size_t i = 0; i < source.length; i++) { // At the start of each line
        while (i < source.length && strchr(" \t[", source.data[i]) != nullptr && source.data[i] != '\0') {
            i++;
        }
        if (source.length - i > LENGTH && memcmp(source.data + i, WORD, LENGTH) == 0 &&
            strchr(" \t=.]", source.data[i + LENGTH]) != nullptr) {
            return true;
        }
        while (i < source.length && source.data[i] != '\n') {
            i++;
        }
    }
    return false;
}

size_t theme_list(Arena *arena, const wchar_t *folder, String names[static THEMES_MAX]) {
    size_t count = 0;
    for (; count < BUILT_IN_COUNT; count++) {
        names[count] = s(BUILT_IN[count].name);
    }
    wchar_t pattern[1024];
    if (folder != nullptr && swprintf(pattern, 1024, L"%ls\\*.toml", folder) > 0) {
        String own[THEMES_MAX];
        size_t found = file_list(arena, pattern, own, THEMES_MAX - count);
        for (size_t i = 0; i < found; i++) {
            if (built_in(own[i]).length == 0 && file_is_name(own[i])) {
                names[count++] = own[i];
            }
        }
    }
    return count;
}
