#include "base/edit.h"
#include "panels/session.h"
#include "test.h"

#include <string.h>
#include <wchar.h>

static Edit g_edit;

static bool has(const char *text) {
    char out[3 * EDIT_CAP];
    return StrEq(edit_text(&g_edit, out, sizeof(out)), s((char *)text));
}

static bool selected(size_t from, size_t to) {
    size_t a, b;
    edit_selection(&g_edit, &a, &b);
    return a == from && b == to;
}

static bool type(const wchar_t *text) {
    return edit_insert(&g_edit, text, wcslen(text));
}

static void test_typing(void) {
    edit_set(&g_edit, S("one two"));
    CHECK(has("one two") && selected(7, 7));
    CHECK(type(L"!") && type(L"?") && has("one two!?"));
    CHECK(edit_undo(&g_edit) && has("one two") && edit_undo(&g_edit) && has("one two!?")); // Both characters at once
    edit_move(&g_edit, EDIT_LINE, false, false);
    CHECK(selected(0, 0) && !edit_delete(&g_edit, EDIT_CHARACTER, false) && !edit_delete(&g_edit, EDIT_WORD, false));
    edit_move(&g_edit, EDIT_WORD, true, true);
    CHECK(selected(0, 4) && type(L"a\nb\t") && has("a b two!?")); // Stays in one line
    edit_move(&g_edit, EDIT_CHARACTER, false, true);
    edit_move(&g_edit, EDIT_CHARACTER, false, true);
    CHECK(selected(2, 4));
    edit_move(&g_edit, EDIT_CHARACTER, true, false); // To the end of what was selected
    CHECK(selected(4, 4));
    edit_select_all(&g_edit);
    CHECK(selected(0, g_edit.now.length) && edit_delete(&g_edit, EDIT_CHARACTER, true) && has(""));
    CHECK(edit_undo(&g_edit) && has("a b two!?") && selected(0, 9));
    edit_set(&g_edit, S(""));
    CHECK(!edit_undo(&g_edit) && !edit_delete(&g_edit, EDIT_CHARACTER, true) && !edit_insert(&g_edit, L"", 0));
    edit_select_word(&g_edit, 0);
    edit_select_all(&g_edit);
    CHECK(selected(0, 0));
}

static void test_words(void) {
    edit_set(&g_edit, S("a-b  caf\u00e9 (x)"));
    static const size_t STOPS[] = { 12, 11, 10, 5, 2, 1, 0, 0 };
    for (size_t i = 0; i < sizeof(STOPS) / sizeof(STOPS[0]); i++) {
        edit_move(&g_edit, EDIT_WORD, false, false);
        CHECK(selected(STOPS[i], STOPS[i]));
    }
    edit_select_word(&g_edit, 7);
    CHECK(selected(5, 9));
    edit_select_word(&g_edit, 99);
    CHECK(selected(12, 13));
    CHECK(edit_delete(&g_edit, EDIT_WORD, false) && has("a-b  caf\u00e9 (x"));
}

// A character of several units moves and goes as one
static void test_characters(void) {
    edit_set(&g_edit, S("e\u0301\U0001F468\u200D\U0001F469\U0001F44D\U0001F3FDz"));
    static const size_t STOPS[] = { 11, 7, 2, 0 };
    for (size_t i = 0; i < 4; i++) {
        edit_move(&g_edit, EDIT_CHARACTER, false, false);
        CHECK(selected(STOPS[i], STOPS[i]));
    }
    edit_point(&g_edit, 4, false);
    CHECK(selected(2, 2) && edit_delete(&g_edit, EDIT_CHARACTER, true) && has("e\u0301\U0001F44D\U0001F3FDz"));
}

static void test_room(void) {
    static wchar_t many[EDIT_CAP + 10];
    static char    bytes[2 * EDIT_CAP];
    wmemset(many, L'x', EDIT_CAP + 10);
    memset(bytes, 'y', sizeof(bytes));
    edit_set(&g_edit, S(""));
    CHECK(edit_insert(&g_edit, many, EDIT_CAP - 1) && !type(L"\U0001F44D") && type(L"\u20ac") && !type(L"a"));
    CHECK(g_edit.now.length == EDIT_CAP);
    edit_select_all(&g_edit);
    CHECK(edit_insert(&g_edit, many, EDIT_CAP + 10) && g_edit.now.length == EDIT_CAP);
    edit_set(&g_edit, str_view(bytes, sizeof(bytes)));
    CHECK(g_edit.now.length == EDIT_CAP);
}

// Whatever is done, positions stay inside of the text
static void test_random(void) {
    static const wchar_t *const TEXTS[] = { L"a",      L" ",      L"\u0301", L"\U0001F468", L"\u200d",
                                            L"-word ", L"\xD83D", L"\xDC4D", L"\U0001F3FD" };
    unsigned                    seed    = 1;
    edit_set(&g_edit, S(""));
    for (int i = 0; i < 100'000; i++) {
        seed       = seed * 1103515245 + 12345;
        unsigned a = seed >> 16, unit = a / 8 % 3;
        bool     flag = a / 32 % 2 != 0;
        switch (a % 8) {
            case 0:
            case 1:
            case 2:
                type(TEXTS[a / 8 % 9]);
                break;
            case 3:
                edit_delete(&g_edit, (EditUnit)unit, flag);
                break;
            case 4:
                edit_undo(&g_edit);
                break;
            case 5:
                edit_select_word(&g_edit, a / 8 % 300);
                break;
            default:
                edit_move(&g_edit, (EditUnit)unit, flag, a / 64 % 2 != 0);
        }
        CHECK(g_edit.now.length <= EDIT_CAP && g_edit.now.caret <= g_edit.now.length &&
              g_edit.now.anchor <= g_edit.now.length);
    }
}

static PanelView    g_view;
static PanelSession g_session;

static void build(const char *first, const char *second) {
    g_view = (PanelView){ .scroll_count = 1,
                          .scrolls      = { { .id = 7, .y = 10, .width = 100, .height = 50, .content = 120 } } };
    if (first != nullptr) {
        panel_add(&g_view, (PanelItem){ .action = 1, .role = PANEL_INPUT, .value = s((char *)first) }, S(""));
    }
    panel_add(&g_view, (PanelItem){ .action = 2, .role = PANEL_INPUT, .value = s((char *)second) }, S(""));
    for (int i = 0; i < 4; i++) {
        panel_add(&g_view,
                  (PanelItem){ .action = 3 + i, .y = 10 + 30 * (float)i, .width = 100, .height = 30, .clip = 1 },
                  S(""));
    }
    session_restore(&g_session, &g_view);
}

static bool typed(int action, const char *text) {
    SessionInput *input = session_input(&g_session, action);
    if (input == nullptr) {
        return false;
    }
    g_edit = input->edit;
    return has(text);
}

static void test_session(void) {
    build("a", "b");
    CHECK(typed(1, "a") && typed(2, "b") && session_input(&g_session, 3) == nullptr &&
          session_input(&g_session, 0) == nullptr);
    edit_insert(&session_input(&g_session, 2)->edit, L"c", 1);
    build("a", "b");
    CHECK(typed(2, "bc")); // The panel says the same as before, so the text stays
    build(nullptr, "b");
    CHECK(typed(2, "bc") && session_input(&g_session, 1) == nullptr);
    edit_move(&session_input(&g_session, 2)->edit, EDIT_LINE, false, false);
    build("a", "bc"); // The panel has taken it over
    CHECK(typed(1, "a") && typed(2, "bc") && g_edit.now.caret == 0);
    build("a", "new");
    CHECK(typed(2, "new"));
    edit_insert(&session_input(&g_session, 2)->edit, L"x", 1);
    session_input(&g_session, 2)->submitted = true;
    build("a", "new");
    CHECK(typed(2, "new")); // After Enter, the panel decides

    CHECK(session_scroll(&g_session, &g_view, 0, 40) && g_view.scrolls[0].offset == 40 && g_view.items[2].y == -30);
    CHECK(!panel_visible(&g_view, &g_view.items[2]) && panel_visible(&g_view, &g_view.items[3]) &&
          panel_visible(&g_view, &g_view.items[0]));
    build("a", "new");
    CHECK(g_view.scrolls[0].offset == 40 && g_view.items[2].y == -30);
    CHECK(session_scroll(&g_session, &g_view, 0, 500) && g_view.scrolls[0].offset == 70);
    CHECK(!session_scroll(&g_session, &g_view, 0, 1));
    session_reveal(&g_session, &g_view, 3);
    CHECK(g_view.scrolls[0].offset == 0 && g_view.items[2].y == 10);
    session_reveal(&g_session, &g_view, 5);
    CHECK(g_view.scrolls[0].offset == 40);
    session_reveal(&g_session, &g_view, 1); // Is not in it
    CHECK(g_view.scrolls[0].offset == 40);
    g_view.scrolls[0].id = 8; // Another one
    session_restore(&g_session, &g_view);
    CHECK(g_view.scrolls[0].offset == 0);
}

void test_edit(void) {
    test_typing();
    test_words();
    test_characters();
    test_room();
    test_random();
    test_session();
}
