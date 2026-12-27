#include "platform/tray_table.h"
#include "test.h"

#include <shellapi.h>
#include <stdlib.h>
#include <string.h>

// Never opens the tray itself: that would change the one of the computer that runs the tests

constexpr size_t SENT_SIZE = 1484; // What Windows sends today, of which we know the first 964 bytes

static const GUID SOME_GUID = { 1, 2, 3, { 4, 5, 6, 7, 8, 9, 10, 11 } };

static TrayTable g_table;

typedef union {
    TrayWire wire;
    char     bytes[1484];
} Sent;

static Sent message(uint32_t kind, uint32_t window, uint32_t uid, uint32_t flags) {
    Sent sent           = {};
    sent.wire.signature = 0x34753423;
    sent.wire.message   = kind;
    sent.wire.size      = 956;
    sent.wire.window    = window;
    sent.wire.uid       = uid;
    sent.wire.flags     = flags;
    return sent;
}

static TrayNews take(const Sent *sent) {
    return tray_table_take(&g_table, sent, SENT_SIZE, false);
}

static bool is_named(size_t index, String name) {
    return StrEq(s(g_table.icons[index].name), name);
}

static void test_changes(void) {
    g_table   = (TrayTable){};
    Sent sent = message(NIM_ADD, 10, 1, NIF_ICON | NIF_TIP | NIF_MESSAGE);
    wcscpy(sent.wire.tip, L"One \u20ac");
    sent.wire.callback = WM_APP;
    sent.wire.icon     = 77;
    TrayNews news      = take(&sent);
    CHECK(news.changed && news.index == 0 && !news.only_picture && news.icon == (HICON)(uintptr_t)77 &&
          news.message == NIM_ADD);
    TrayIcon first = g_table.icons[0];
    CHECK(g_table.count == 1 && first.id > 0 && first.picture > 0 && first.callback == WM_APP && !first.hidden);
    CHECK(first.window == (HWND)(uintptr_t)10 && first.uid == 1 && is_named(0, S("One \u20ac")));

    sent = message(NIM_MODIFY, 10, 1, NIF_TIP); // Only the tip: the picture and the address stay
    wcscpy(sent.wire.tip, L"Two");
    news = take(&sent);
    CHECK(news.changed && news.icon == nullptr && !news.only_picture && is_named(0, S("Two")));
    CHECK(g_table.icons[0].id == first.id && g_table.icons[0].picture == first.picture);
    CHECK(g_table.icons[0].callback == WM_APP && !take(&sent).changed); // The same again is no news

    sent           = message(NIM_MODIFY, 10, 1, NIF_ICON);
    sent.wire.icon = 78;
    news           = take(&sent);
    CHECK(news.changed && news.icon == (HICON)(uintptr_t)78 && news.only_picture &&
          g_table.icons[0].picture != first.picture);
    sent = message(NIM_MODIFY, 10, 1, NIF_ICON); // A program may take its picture away
    CHECK(take(&sent).changed && g_table.icons[0].picture == 0);
    sent.wire.icon = 78; // An icon may blink like this. That it had none before makes the same picture news
    news           = take(&sent);
    CHECK(news.changed && news.before == 0 && g_table.icons[0].picture != 0);
    unsigned shown = g_table.icons[0].picture;
    CHECK(take(&sent).before == shown);

    sent            = message(NIM_MODIFY, 10, 1, NIF_STATE);
    sent.wire.state = NIS_HIDDEN; // Without the mask it does not count
    CHECK(!take(&sent).changed && !g_table.icons[0].hidden);
    sent.wire.state_mask = NIS_HIDDEN;
    CHECK(take(&sent).changed && g_table.icons[0].hidden);
    sent.wire.state = 0;
    CHECK(take(&sent).changed && !g_table.icons[0].hidden);

    sent              = message(NIM_SETVERSION, 10, 1, 0);
    sent.wire.version = 4;
    take(&sent);
    CHECK(g_table.icons[0].version == 4);

    sent = message(NIM_DELETE, 10, 2, 0);
    CHECK(!take(&sent).changed && g_table.count == 1);
    sent = message(NIM_DELETE, 10, 1, 0);
    CHECK(take(&sent).changed && g_table.count == 0 && !take(&sent).changed);
    sent = message(NIM_ADD, 10, 1, NIF_MESSAGE);
    CHECK(take(&sent).changed && g_table.icons[0].id != first.id); // Numbers are not used again
    uint32_t last  = g_table.icons[0].id;
    g_table        = (TrayTable){}; // Nor after the tray was closed: pictures are kept under these numbers
    sent           = message(NIM_ADD, 10, 1, NIF_ICON);
    sent.wire.icon = 77;
    CHECK(take(&sent).changed && g_table.icons[0].id > last && g_table.icons[0].picture > shown);
}

static void test_identity(void) {
    g_table        = (TrayTable){};
    Sent sent      = message(NIM_ADD, 10, 1, NIF_GUID);
    sent.wire.guid = SOME_GUID;
    CHECK(take(&sent).changed && g_table.count == 1);
    sent           = message(NIM_MODIFY, 20, 9, NIF_GUID | NIF_TIP); // The same icon, from a new window
    sent.wire.guid = SOME_GUID;
    wcscpy(sent.wire.tip, L"moved");
    CHECK(take(&sent).changed && g_table.count == 1 && g_table.icons[0].window == (HWND)(uintptr_t)20);
    CHECK(g_table.icons[0].uid == 9 && is_named(0, S("moved")));
    sent = message(NIM_ADD, 20, 9, 0); // Without a GUID it is another one
    CHECK(take(&sent).changed && g_table.count == 2);
    // A program may not announce itself again, so a change alone makes the icon known
    sent = message(NIM_MODIFY, 30, 1, NIF_MESSAGE);
    CHECK(take(&sent).changed && g_table.count == 3);
    // But not one that only sets the version or the focus
    sent = message(NIM_SETVERSION, 40, 1, 0);
    CHECK(!take(&sent).changed && g_table.count == 3);
    sent = message(NIM_SETFOCUS, 40, 1, 0);
    CHECK(!take(&sent).changed && g_table.count == 3);

    static const GUID VOLUME = { 0x7820AE73, 0x23E3, 0x4229, { 0x82, 0xC1, 0xE4, 0x1C, 0xB6, 0x7D, 0x5B, 0x9C } };
    CHECK(tray_is_system(&VOLUME) && !tray_is_system(&SOME_GUID) && !tray_is_system(&(GUID){}));
}

// What Windows did not take either
static void test_refused(void) {
    g_table   = (TrayTable){};
    Sent sent = message(NIM_MODIFY, 10, 1, NIF_TIP); // After its NIM_DELETE, or without a NIM_ADD
    wcscpy(sent.wire.tip, L"One");
    CHECK(!tray_table_take(&g_table, &sent, SENT_SIZE, true).changed && g_table.count == 0);
    sent.wire.message = NIM_ADD;
    CHECK(!tray_table_take(&g_table, &sent, SENT_SIZE, true).changed && g_table.count == 0);
    CHECK(take(&sent).changed && g_table.count == 1);
    wcscpy(sent.wire.tip, L"Two"); // One that is there already still changes, and goes
    CHECK(tray_table_take(&g_table, &sent, SENT_SIZE, true).changed && is_named(0, S("Two")));
    sent.wire.message = NIM_DELETE;
    CHECK(tray_table_take(&g_table, &sent, SENT_SIZE, true).changed && g_table.count == 0);
}

static void test_limits(void) {
    g_table = (TrayTable){};
    for (uint32_t i = 0; i < TRAY_MAX_ICONS + 1; i++) {
        Sent sent = message(NIM_ADD, 10, i, 0);
        CHECK(take(&sent).changed == (i < TRAY_MAX_ICONS));
    }
    CHECK(g_table.count == TRAY_MAX_ICONS && g_table.icons[0].uid == 0);
    CHECK(g_table.icons[TRAY_MAX_ICONS - 1].uid == TRAY_MAX_ICONS - 1);

    g_table   = (TrayTable){};
    Sent sent = message(NIM_ADD, 10, 1, NIF_TIP);
    CHECK(!tray_table_take(&g_table, &sent, 963, false).changed &&
          !tray_table_take(&g_table, nullptr, 0, false).changed);
    sent.wire.signature++;
    CHECK(!take(&sent).changed && g_table.count == 0);
    sent = message(NIM_ADD, 0, 1, NIF_TIP); // No window
    CHECK(!take(&sent).changed && g_table.count == 0);

    sent = message(NIM_ADD, 10, 1, NIF_TIP);
    for (size_t i = 0; i < 128; i++) {
        sent.wire.tip[i] = L'\u20ac'; // Three bytes each, and no zero at the end
    }
    CHECK(tray_table_take(&g_table, &sent, 964, false).changed);
    size_t length = strnlen(g_table.icons[0].name, TRAY_NAME_CAP);
    CHECK(length == 255 && str_is_utf8(str_view(g_table.icons[0].name, length)));
    sent             = message(NIM_MODIFY, 10, 1, NIF_TIP);
    sent.wire.tip[0] = L'a';
    sent.wire.tip[1] = 0xD83D; // Half a character
    CHECK(take(&sent).changed);
    length = strnlen(g_table.icons[0].name, TRAY_NAME_CAP);
    CHECK(length > 0 && length < TRAY_NAME_CAP && str_is_utf8(str_view(g_table.icons[0].name, length)));
}

static void test_damaged(void) {
    uint32_t random = 99;
    g_table         = (TrayTable){};
    for (int round = 0; round < 20000; round++) {
        Sent sent = message((uint32_t)round % 5, 10 + (uint32_t)round % 7, (uint32_t)round % 13, 0xFF);
        for (int i = 0; i < 6; i++) {
            random                                          = random * 1664525 + 1013904223;
            sent.bytes[8 + (random >> 8) % (SENT_SIZE - 8)] = (char)(random >> 24);
        }
        // In a block of its own size, so AddressSanitizer sees a read beyond it. Half of them are whole
        size_t size = (random >> 4) % 2 == 0 ? SENT_SIZE : (random >> 5) % SENT_SIZE;
        char  *copy = malloc(size > 0 ? size : 1);
        CHECK(copy != nullptr);
        memcpy(copy, &sent, size);
        TrayNews news = tray_table_take(&g_table, copy, size, (random >> 16) % 4 == 0);
        free(copy);
        CHECK(g_table.count <= TRAY_MAX_ICONS && (news.index == SIZE_MAX || news.index < g_table.count));
        for (size_t i = 0; i < g_table.count; i++) {
            CHECK(memchr(g_table.icons[i].name, 0, TRAY_NAME_CAP) != nullptr && g_table.icons[i].id > 0);
        }
    }
}

static bool is_alive(HWND window) {
    return window != (HWND)(uintptr_t)20;
}

static void test_prune(void) {
    static const uint32_t WINDOWS[] = { 20, 10, 20, 30, 20 };
    g_table                         = (TrayTable){};
    for (uint32_t i = 0; i < 5; i++) {
        Sent sent = message(NIM_ADD, WINDOWS[i], i, 0);
        take(&sent);
    }
    CHECK(tray_table_prune(&g_table, is_alive) && g_table.count == 2);
    CHECK(g_table.icons[0].uid == 1 && g_table.icons[1].uid == 3 && !tray_table_prune(&g_table, is_alive));
}

static void expect(uint32_t version, TrayAction action, bool twice, size_t count, const UINT *expected) {
    TrayIcon    icon = { .uid = 5, .callback = WM_APP, .version = version };
    TrayMessage out[TRAY_MAX_MESSAGES];
    CHECK(tray_messages(&icon, action, twice, (POINT){ 100, 200 }, out) == count);
    for (size_t i = 0; i < count; i++) {
        CHECK(out[i].wparam == (version == 4 ? MAKEWPARAM(100, 200) : 5));
        CHECK(out[i].lparam == (version == 4 ? MAKELPARAM(expected[i], 5) : (LPARAM)expected[i]));
    }
}

static void test_clicks(void) {
    for (uint32_t version = 0; version <= 4; version++) {
        size_t more = version >= 3 ? 1 : 0;
        expect(version, TRAY_LEFT, false, 2 + more, (UINT[]){ WM_LBUTTONDOWN, WM_LBUTTONUP, NIN_SELECT });
        expect(version, TRAY_LEFT, true, 2, (UINT[]){ WM_LBUTTONDBLCLK, WM_LBUTTONUP });
        expect(version, TRAY_RIGHT, false, 2 + more, (UINT[]){ WM_RBUTTONDOWN, WM_RBUTTONUP, WM_CONTEXTMENU });
        expect(version, TRAY_MENU, false, 2 + more, (UINT[]){ WM_RBUTTONDOWN, WM_RBUTTONUP, WM_CONTEXTMENU });
        expect(version, TRAY_MIDDLE, false, 2, (UINT[]){ WM_MBUTTONDOWN, WM_MBUTTONUP });
        if (version >= 3) {
            expect(version, TRAY_USE, false, 1, (UINT[]){ NIN_KEYSELECT });
        } else {
            expect(version, TRAY_USE, false, 2, (UINT[]){ WM_LBUTTONDOWN, WM_LBUTTONUP });
        }
    }
    TrayMessage out[TRAY_MAX_MESSAGES];
    TrayIcon    icon = { .uid = 5, .version = 4 }; // Never said where clicks go
    CHECK(tray_messages(&icon, TRAY_LEFT, false, (POINT){}, out) == 0);
    icon.callback = WM_APP;
    CHECK(tray_messages(&icon, TRAY_LEFT, false, (POINT){ -300, 7 }, out) == 3); // On a monitor to the left
    CHECK((short)LOWORD(out[0].wparam) == -300 && HIWORD(out[0].wparam) == 7);
}

static bool parses(String name, uint32_t id, unsigned picture) {
    uint32_t found_id = 0;
    unsigned found    = 0;
    return tray_picture_parse(name, &found_id, &found) && found_id == id && found == picture;
}

static void test_picture_names(void) {
    char     name[TRAY_PICTURE_CAP];
    uint32_t id;
    unsigned picture;
    size_t   length = tray_picture_name(7, 12, name);
    CHECK(StrEq(str_view(name, length), S("tray:7:12")) && parses(str_view(name, length), 7, 12));
    length = tray_picture_name(UINT32_MAX, UINT_MAX, name);
    CHECK(parses(str_view(name, length), UINT32_MAX, UINT_MAX));
    String WRONG[] = { S("tray:"),    S("tray:7"),     S("tray:7:"),           S("tray::7"),
                       S("tray:x:1"), S("tray:7:12x"), S("tray:-7:1"),         S("tray:0:1"),
                       S("tray:1:0"), S("a.png"),      S("tray:4294967296:1"), S("tray:99999999999999999999999:1"),
                       (String){} };
    for (size_t i = 0; i < sizeof(WRONG) / sizeof(WRONG[0]); i++) {
        CHECK(!tray_picture_parse(WRONG[i], &id, &picture));
    }
}

void test_tray(void) {
    test_picture_names();
    test_changes();
    test_identity();
    test_refused();
    test_limits();
    test_damaged();
    test_prune();
    test_clicks();
}
