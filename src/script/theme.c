#include "script/theme.h"

#include "platform/file.h"

#include <stdio.h>

constexpr size_t MAX_THEME_BYTES = 256 * 1024;

static const char DEFAULT[] = {
#embed "../../themes/default.lua"
};
static const char LIGHT[] = {
#embed "../../themes/light.lua"
};
static const char SYSTEM[] = {
#embed "../../themes/system.lua"
};
static const char NORD[] = {
#embed "../../themes/nord.lua"
};
static const char CATPPUCCIN_LATTE[] = {
#embed "../../themes/catppuccin-latte.lua"
};
static const char CATPPUCCIN_FRAPPE[] = {
#embed "../../themes/catppuccin-frappe.lua"
};
static const char CATPPUCCIN_MACCHIATO[] = {
#embed "../../themes/catppuccin-macchiato.lua"
};
static const char CATPPUCCIN_MOCHA[] = {
#embed "../../themes/catppuccin-mocha.lua"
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
};
constexpr size_t BUILT_IN_COUNT = sizeof(BUILT_IN) / sizeof(BUILT_IN[0]);

String theme_built_in(String name) {
    for (size_t i = 0; i < BUILT_IN_COUNT; i++) {
        if (StrEq(s(BUILT_IN[i].name), name)) {
            return str_view(BUILT_IN[i].source, BUILT_IN[i].length);
        }
    }
    return (String){};
}

// A name must not lead out of the folder
static bool is_file_name(String name) {
    for (size_t i = 0; i < name.length; i++) {
        unsigned char c = (unsigned char)name.data[i];
        if (c < ' ' || c == '/' || c == '\\' || c == ':' || c == '.' || c == '*' || c == '?' || c == '"') {
            return false;
        }
    }
    return name.length > 0 && name.length < 100;
}

bool theme_read(Arena *arena, const wchar_t *folder, String name, String *source, char *error, size_t cap) {
    *source = (String){};
    if (folder != nullptr && is_file_name(name)) {
        wchar_t path[1024];
        int     n = swprintf(path, 1024, L"%ls\\%ls.lua", folder, str_to_wide(arena, name).data);
        if (n > 0 && !file_read(arena, path, MAX_THEME_BYTES, source)) {
            snprintf(error, cap, "the theme '" STR_FMT "' cannot be read", STR_ARG(name));
            return false;
        }
    }
    if (source->length == 0) {
        *source = theme_built_in(name);
    }
    if (source->length == 0) {
        snprintf(error, cap, "there is no theme '" STR_FMT "'", STR_ARG(name));
        return false;
    }
    return true;
}

size_t theme_list(Arena *arena, const wchar_t *folder, String names[static THEMES_MAX]) {
    size_t count = 0;
    for (; count < BUILT_IN_COUNT; count++) {
        names[count] = s(BUILT_IN[count].name);
    }
    wchar_t pattern[1024];
    if (folder != nullptr && swprintf(pattern, 1024, L"%ls\\*.lua", folder) > 0) {
        String own[THEMES_MAX];
        size_t found = file_list(arena, pattern, own, THEMES_MAX - count);
        for (size_t i = 0; i < found; i++) {
            if (theme_built_in(own[i]).length == 0 && is_file_name(own[i])) {
                names[count++] = own[i];
            }
        }
    }
    return count;
}
