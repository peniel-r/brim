#include "script/icons.h"

#include "platform/weather.h"

#include "lauxlib.h"

#include <stdio.h>
#include <string.h>

typedef struct {
    char *name;
    char *glyph; // In both of Windows' icon fonts
} NamedIcon;

// A dot separates the type of a widget from its status
static const char *const GROUPS[] = { "battery",       "cpu",    "media",   "memory", "network",
                                      "notifications", "volume", "weather", "wmstack" };

#define WEATHER_ICON(kind, name, icon) { "weather." name, icon },

static const NamedIcon ICONS[] = {
    { "up", "\uE70E" },
    { "down", "\uE70D" },
    { "left", "\uE76B" },
    { "right", "\uE76C" },
    { "check", "\uE73E" },
    { "close", "\uE711" },
    { "undo", "\uE7A7" },
    { "refresh", "\uE72C" },
    { "delete", "\uE74D" },
    { "edit", "\uE70F" },
    { "search", "\uE721" },
    { "error", "\uE783" },
    { "download", "\uE896" },
    { "list", "\uE9D5" },
    { "calendar", "\uE787" },
    { "clock", "\uE823" },
    { "palette", "\uE790" },
    { "globe", "\uE774" },
    { "computer", "\uE7F4" },
    { "folder", "\uE8B7" },
    { "terminal", "\uE756" },
    { "calculator", "\uE8EF" },
    { "tasks", "\uE9D9" },
    { "settings", "\uE713" },
    { "power", "\uE7E8" },
    { "lock", "\uE72E" },
    { "sleep", "\uE708" },
    { "sign_out", "\uF3B1" },
    { "restart", "\uE777" },
    { "speaker", "\uE767" },
    { "play", "\uE768" },
    { "pause", "\uE769" },
    { "stop", "\uE71A" },
    { "previous", "\uE892" },
    { "next", "\uE893" },
    { "battery.empty", "\uE850" },
    { "battery.low", "\uE852" },
    { "battery.half", "\uE855" },
    { "battery.high", "\uE858" },
    { "battery.full", "\uE83F" },
    { "battery.charging", "\uE83E" },
    { "cpu.normal", "\uE9D9" },
    { "cpu.high", "\uE9D9" },
    { "media.playing", "\uE768" },
    { "media.paused", "\uE769" },
    { "memory.normal", "\uE950" },
    { "memory.high", "\uE950" },
    { "network.wifi", "\uE701" },
    { "network.wifi_limited", "\uEB63" },
    { "network.ethernet", "\uE839" },
    { "network.ethernet_limited", "\uEB56" },
    { "network.other", "\uE774" },
    { "network.offline", "\uF384" },
    { "notifications.waiting", "\uEA8F" },
    { "volume.muted", "\uE74F" },
    { "volume.low", "\uE993" },
    { "volume.medium", "\uE994" },
    { "volume.high", "\uE995" },
    WEATHER_KINDS(WEATHER_ICON) // Clang-format would put the next one on this line
    { "wmstack.split", "\uF57C" },
    { "wmstack.columns", "\uE8C0" },
    { "wmstack.main", "\uF246" },
    { "wmstack.grid", "\uE8A9" },
    { "wmstack.uniwindow", "\uE71A" },
    { "wmstack.custom", "\uE74C" },
};
#undef WEATHER_ICON

constexpr size_t ICON_COUNT = sizeof(ICONS) / sizeof(ICONS[0]);
static_assert(ICON_COUNT <= ICONS_MAX);

static bool is_windows(String font) {
    return StrEq(font, S(ICONS_WINDOWS)) || StrEq(font, S(ICONS_FALLBACK));
}

// Those of one group, or without a group if that is empty. The table is on top of the stack.
static void read_glyphs(Table *table, const char *group, IconSet *set) {
    size_t length = strlen(group);
    for (size_t i = 0; i < ICON_COUNT; i++) {
        const char *name = ICONS[i].name, *dot = strchr(name, '.');
        size_t      own = dot != nullptr ? (size_t)(dot - name) : 0;
        if (own == length && strncmp(name, group, length) == 0) {
            table_string(table, dot != nullptr ? dot + 1 : name, &set->glyphs[i]);
        }
    }
}

void icons_read(Table *in, IconSet *set) {
    char   path[64];
    String font = {};
    if (!table_get(in, "icons", LUA_TTABLE)) {
        return;
    }
    snprintf(path, sizeof(path), "%.40sicons.", in->path);
    Table icons = *in;
    icons.path  = path;
    icons.count = 0;
    table_string(&icons, "font", &font);
    if (font.length > 0) {
        *set = (IconSet){ .font = font };
    }
    read_glyphs(&icons, "", set);
    for (size_t i = 0; i < sizeof(GROUPS) / sizeof(GROUPS[0]); i++) {
        if (table_get(&icons, GROUPS[i], LUA_TTABLE)) {
            char  inner[96];
            Table group = icons;
            snprintf(inner, sizeof(inner), "%s%s.", path, GROUPS[i]);
            group.path  = inner;
            group.count = 0;
            read_glyphs(&group, GROUPS[i], set);
            table_end(&group);
            lua_pop(in->L, 1);
        }
    }
    table_end(&icons);
    lua_pop(in->L, 1);
}

void icons_choose(IconSet *set, String bar_font) {
    set->windows = is_windows(set->font) ? set->font : is_windows(bar_font) ? bar_font : S(ICONS_WINDOWS);
}

bool icons_need_font(const IconSet *set) {
    return set->font.length > 0 && !is_windows(set->font);
}

Icon icons_find(const IconSet *set, String icon, String font) {
    for (size_t i = 0; i < ICON_COUNT; i++) {
        if (StrEq(s(ICONS[i].name), icon)) {
            return set->glyphs[i].length > 0 ? (Icon){ set->glyphs[i], set->font }
                                             : (Icon){ s(ICONS[i].glyph), is_windows(font) ? font : set->windows };
        }
    }
    return (Icon){ icon, font };
}

String icons_name(size_t index) {
    return index < ICON_COUNT ? s(ICONS[index].name) : (String){};
}
