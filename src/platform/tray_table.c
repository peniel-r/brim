#include "platform/tray_table.h"

#include <shellapi.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

constexpr uint32_t SIGNATURE = 0x34753423;

// They outlive every table, because pictures are kept under these numbers. For one thread at a time, like a table.
static uint32_t g_last_id;
static unsigned g_last_picture;

static bool same_guid(const GUID *a, const GUID *b) {
    return memcmp(a, b, sizeof(GUID)) == 0;
}

// Programs name an icon by its GUID if it has one, otherwise by a window and a number
static size_t find(const TrayTable *table, const TrayWire *wire) {
    GUID   guid = (wire->flags & NIF_GUID) != 0 ? wire->guid : (GUID){};
    bool   own  = !same_guid(&guid, &(GUID){});
    size_t i    = 0;
    for (; i < table->count; i++) {
        const TrayIcon *icon = &table->icons[i];
        if (same_guid(&icon->guid, &guid) &&
            (own || (icon->window == (HWND)(uintptr_t)wire->window && icon->uid == wire->uid))) {
            break;
        }
    }
    return i;
}

static void set_name(TrayIcon *icon, const wchar_t *tip, size_t cap) {
    String name             = str_from_wide(tip, wcsnlen(tip, cap), icon->name, TRAY_NAME_CAP - 1);
    icon->name[name.length] = '\0';
}

TrayNews tray_table_take(TrayTable *table, const void *data, size_t size, bool refused) {
    TrayWire wire;
    TrayNews news = { .index = SIZE_MAX };
    if (data == nullptr || size < sizeof(wire)) {
        return news;
    }
    memcpy(&wire, data, sizeof(wire));
    if (wire.signature != SIGNATURE || wire.window == 0) {
        return news;
    }
    news.message = wire.message;
    size_t index = find(table, &wire);
    bool   known = index < table->count;
    if (wire.message == NIM_DELETE) {
        if (known) {
            table->count--;
            memmove(&table->icons[index], &table->icons[index + 1], (table->count - index) * sizeof(TrayIcon));
        }
        news.changed = known;
        return news;
    }
    if (wire.message == NIM_SETVERSION && known) {
        table->icons[index].version = wire.version;
        news.index                  = index;
        return news;
    }
    if ((wire.message != NIM_ADD && wire.message != NIM_MODIFY) ||
        (!known && (refused || table->count == TRAY_MAX_ICONS))) {
        return news;
    }
    TrayIcon *icon = &table->icons[index];
    if (!known) {
        *icon = (TrayIcon){ .id = ++g_last_id, .guid = (wire.flags & NIF_GUID) != 0 ? wire.guid : (GUID){} };
        table->count++;
    }
    TrayIcon before = *icon;
    news.before     = before.picture;
    icon->window    = (HWND)(uintptr_t)wire.window;
    icon->uid       = wire.uid;
    if ((wire.flags & NIF_MESSAGE) != 0) {
        icon->callback = wire.callback;
    }
    if ((wire.flags & NIF_TIP) != 0) {
        set_name(icon, wire.tip, sizeof(wire.tip) / sizeof(wire.tip[0]));
    }
    if ((wire.flags & NIF_STATE) != 0 && (wire.state_mask & NIS_HIDDEN) != 0) {
        icon->hidden = (wire.state & NIS_HIDDEN) != 0;
    }
    if ((wire.flags & NIF_ICON) != 0) {
        news.icon     = (HICON)(uintptr_t)wire.icon;
        icon->picture = wire.icon != 0 ? ++g_last_picture : 0;
    }
    bool other        = !known || before.hidden != icon->hidden || strcmp(before.name, icon->name) != 0;
    news.index        = index;
    news.changed      = other || before.picture != icon->picture;
    news.only_picture = news.changed && !other;
    return news;
}

bool tray_table_prune(TrayTable *table, bool (*alive)(HWND window)) {
    size_t kept = 0, count = table->count;
    for (size_t i = 0; i < count; i++) {
        if (alive(table->icons[i].window)) {
            if (kept != i) {
                table->icons[kept] = table->icons[i];
            }
            kept++;
        }
    }
    table->count = kept;
    return kept != count;
}

bool tray_is_system(const GUID *guid) {
    // 7820AE73-23E3-4229-82C1-E41CB67D5B9C is the volume; the network and the battery have the next two numbers
    static const GUID VOLUME = { 0x7820AE73, 0x23E3, 0x4229, { 0x82, 0xC1, 0xE4, 0x1C, 0xB6, 0x7D, 0x5B, 0x9C } };
    GUID              rest   = *guid;
    rest.Data1               = VOLUME.Data1;
    return guid->Data1 >= VOLUME.Data1 && guid->Data1 <= VOLUME.Data1 + 2 && same_guid(&rest, &VOLUME);
}

size_t tray_messages(const TrayIcon *icon, TrayAction action, bool twice, POINT at,
                     TrayMessage out[TRAY_MAX_MESSAGES]) {
    UINT   events[TRAY_MAX_MESSAGES];
    size_t count  = 0;
    bool   modern = icon->version >= NOTIFYICON_VERSION; // Also wants to know what a click means
    if (icon->callback == 0) {
        return 0;
    }
    switch (action) {
        case TRAY_USE:
            if (modern) {
                events[count++] = NIN_KEYSELECT;
                break;
            }
            [[fallthrough]];
        case TRAY_LEFT:
            events[count++] = twice ? WM_LBUTTONDBLCLK : WM_LBUTTONDOWN;
            events[count++] = WM_LBUTTONUP;
            if (modern && !twice) {
                events[count++] = NIN_SELECT;
            }
            break;
        case TRAY_RIGHT:
        case TRAY_MENU:
            events[count++] = WM_RBUTTONDOWN;
            events[count++] = WM_RBUTTONUP;
            if (modern) {
                events[count++] = WM_CONTEXTMENU;
            }
            break;
        case TRAY_MIDDLE:
            events[count++] = WM_MBUTTONDOWN;
            events[count++] = WM_MBUTTONUP;
            break;
    }
    for (size_t i = 0; i < count; i++) {
        out[i] = icon->version >= NOTIFYICON_VERSION_4
                     ? (TrayMessage){ MAKEWPARAM(at.x, at.y), MAKELPARAM(events[i], icon->uid) }
                     : (TrayMessage){ icon->uid, (LPARAM)events[i] };
    }
    return count;
}

size_t tray_picture_name(uint32_t id, unsigned picture, char name[TRAY_PICTURE_CAP]) {
    int length = snprintf(name, TRAY_PICTURE_CAP, "tray:%u:%u", id, picture);
    return length > 0 ? (size_t)length : 0;
}

// Digits up to `end` or the end of the text. 0 if there is anything else, or too much
static uint32_t read_number(String name, size_t *at, char end) {
    uint64_t number = 0;
    for (; *at < name.length && name.data[*at] != end; ++*at) {
        char digit = name.data[*at];
        if (digit < '0' || digit > '9' || (number = number * 10 + (uint64_t)(digit - '0')) > UINT32_MAX) {
            return 0;
        }
    }
    return (uint32_t)number;
}

bool tray_picture_parse(String name, uint32_t *id, unsigned *picture) {
    static const char START[] = "tray:";
    size_t            at      = sizeof(START) - 1;
    if (name.length <= at || memcmp(name.data, START, at) != 0) {
        return false;
    }
    *id = read_number(name, &at, ':');
    at++;
    *picture = at < name.length ? read_number(name, &at, '\0') : 0;
    return *id != 0 && *picture != 0;
}
