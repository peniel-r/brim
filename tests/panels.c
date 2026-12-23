#include "panels/calendar.h"
#include "panels/panel.h"
#include "test.h"

#include <objbase.h>
#include <string.h>

constexpr size_t FIRST_DAY = 10; // Items before it: two arrows, the title and seven weekdays

static PanelView g_view;

static bool day_is(size_t cell, const char *text, PanelRole role) {
    const PanelItem *item = &g_view.items[FIRST_DAY + cell];
    return strcmp(item->text, text) == 0 && item->role == role;
}

static void check_bounds(void) {
    for (size_t i = 0; i < g_view.count; i++) {
        const PanelItem *item = &g_view.items[i];
        CHECK(item->x >= 0 && item->y >= 0 && item->width > item->indent && item->height > 0);
        CHECK(item->x + item->width <= g_view.width && item->y + item->height <= g_view.height);
    }
}

static void test_calendar(void) {
    SYSTEMTIME today = { .wYear = 2026, .wMonth = 12, .wDay = 23 };
    g_view.count     = 0;
    calendar_build(&g_view, 2026, 12, &today, 0); // Starts on a Tuesday
    CHECK(g_view.count == FIRST_DAY + 42);
    CHECK(day_is(0, "30", PANEL_DIM) && day_is(1, "1", PANEL_TEXT) && day_is(23, "23", PANEL_ACCENT));
    CHECK(day_is(31, "31", PANEL_TEXT) && day_is(32, "1", PANEL_DIM));
    check_bounds();
    g_view.count = 0;
    calendar_build(&g_view, 2026, 12, &today, 6); // Weeks from Sunday
    CHECK(day_is(1, "30", PANEL_DIM) && day_is(2, "1", PANEL_TEXT) && day_is(24, "23", PANEL_ACCENT));
    g_view.count = 0;
    calendar_build(&g_view, 2028, 2, &today, 0); // A leap year; starts on a Tuesday
    CHECK(day_is(0, "31", PANEL_DIM) && day_is(29, "29", PANEL_TEXT) && day_is(30, "1", PANEL_DIM));
    g_view.count = 0;
    calendar_build(&g_view, 2100, 2, &today, 0); // Not a leap year; starts on a Monday
    CHECK(day_is(0, "1", PANEL_TEXT) && day_is(27, "28", PANEL_TEXT) && day_is(28, "1", PANEL_DIM));
}

static int find_action(const char *text) {
    for (size_t i = 0; i < g_view.count; i++) {
        if (strcmp(g_view.items[i].text, text) == 0) {
            return g_view.items[i].action;
        }
    }
    return 0;
}

static void test_calendar_moves(void) {
    Panel panel;
    char  title[64];
    CHECK(panel_open(&panel, panel_find(S("calendar")), nullptr, 0, 0));
    panel_build(&panel, &g_view);
    memcpy(title, g_view.items[2].text, sizeof(title));
    int previous = g_view.items[0].action, next = g_view.items[1].action, now = g_view.items[2].action;
    for (int i = 0; i < 13; i++) {
        CHECK(panel_click(&panel, next, 0));
    }
    panel_build(&panel, &g_view);
    CHECK(strcmp(title, g_view.items[2].text) != 0);
    for (int i = 0; i < 13; i++) {
        CHECK(panel_click(&panel, previous, 0));
    }
    panel_build(&panel, &g_view);
    CHECK(strcmp(title, g_view.items[2].text) == 0);
    panel_scroll(&panel, 1000 * 12); // Stops at a limit
    panel_scroll(&panel, INT16_MAX);
    panel_build(&panel, &g_view);
    check_bounds();
    CHECK(panel_click(&panel, now, 0));
    panel_build(&panel, &g_view);
    CHECK(strcmp(title, g_view.items[2].text) == 0);
    panel_close(&panel);
}

// Never clicks twice, and never on Lock or Sleep: that would really happen
static void test_power(void) {
    Panel panel;
    CHECK(panel_open(&panel, panel_find(S("power")), nullptr, 0, 0));
    panel_build(&panel, &g_view);
    check_bounds();
    int restart = find_action("Restart"), sign_out = find_action("Sign out");
    CHECK(find_action("Lock") != 0 && restart != 0 && sign_out != 0 && find_action("Restart now?") == 0);
    CHECK(panel_click(&panel, restart, 0)); // Only asks
    panel_build(&panel, &g_view);
    CHECK(find_action("Restart now?") == restart && find_action("Restart") == 0);
    CHECK(panel_click(&panel, sign_out, 0)); // Another row asks again
    panel_build(&panel, &g_view);
    CHECK(find_action("Restart") == restart && find_action("Sign out now?") == sign_out);
    CHECK(panel_click(&panel, 99, 0));
    panel_close(&panel);
}

static void test_volume(void) {
    Panel panel;
    CHECK(SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)));
    if (panel_open(&panel, panel_find(S("volume")), nullptr, 0, 0)) { // Fails without an audio service
        panel_build(&panel, &g_view);
        CHECK(g_view.count == 1 || g_view.count == 3);
        check_bounds();
        panel_close(&panel);
    }
    panel_close(&panel);
    CoUninitialize();
}

void test_panels(void) {
    CHECK(panel_find(S("calender")) == nullptr && panel_find(S("")) == nullptr);
    test_calendar();
    test_calendar_moves();
    test_power();
    test_volume();
    g_view.count = PANEL_MAX_ITEMS - 1;
    char long_text[200];
    memset(long_text, 'x', sizeof(long_text));
    panel_add(&g_view, (PanelItem){}, str_view(long_text, sizeof(long_text)));
    panel_add(&g_view, (PanelItem){}, S("too many"));
    CHECK(g_view.count == PANEL_MAX_ITEMS && strlen(g_view.items[PANEL_MAX_ITEMS - 1].text) == 63);
}
