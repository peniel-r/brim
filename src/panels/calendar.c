#include "panels/calendar.h"

#include <stdio.h>

constexpr int DAYS  = 7;
constexpr int WEEKS = 6; // As many as a month can touch, so the size never changes

constexpr float CELL_WIDTH     = 34;
constexpr float CELL_HEIGHT    = 30;
constexpr float HEADER_HEIGHT  = 34;
constexpr float WEEKDAY_HEIGHT = 24;

// Limits of the Windows functions, with some room
constexpr int FIRST_YEAR = 1700;
constexpr int LAST_YEAR  = 9000;

enum { ACTION_TODAY = 1, ACTION_PREVIOUS, ACTION_NEXT };

static int days_in_month(int year, int month) {
    static const int DAYS_IN[] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    bool             leap      = (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;
    return month == 2 && leap ? 29 : DAYS_IN[month - 1];
}

static void move_month(int *year, int *month, int by) {
    int months = *year * 12 + *month - 1 + by;
    if (months >= FIRST_YEAR * 12 && months < LAST_YEAR * 12) {
        *year  = months / 12;
        *month = months % 12 + 1;
    }
}

static int first_weekday(SYSTEMTIME first) { // 0 is Monday
    FILETIME file;
    SystemTimeToFileTime(&first, &file);
    FileTimeToSystemTime(&file, &first);
    return (first.wDayOfWeek + 6) % DAYS;
}

static String narrow(const wchar_t *wide, int length, char *text, size_t cap) {
    return str_from_wide(wide, length > 1 ? (size_t)length - 1 : 0, text, cap); // Without the null
}

void calendar_build(PanelView *view, int year, int month, const SYSTEMTIME *today, int first_day) {
    SYSTEMTIME first = { .wYear = (WORD)year, .wMonth = (WORD)month, .wDay = 1 };
    wchar_t    wide[64];
    char       text[64];
    float      x = PANEL_PADDING, y = PANEL_PADDING;
    view->width  = 2 * PANEL_PADDING + DAYS * CELL_WIDTH;
    view->height = 2 * PANEL_PADDING + HEADER_HEIGHT + WEEKDAY_HEIGHT + WEEKS * CELL_HEIGHT;

    int       length = GetDateFormatEx(LOCALE_NAME_USER_DEFAULT, 0, &first, L"MMMM yyyy", wide, 64, nullptr);
    PanelItem header = { .x = x, .y = y, .width = CELL_WIDTH, .height = HEADER_HEIGHT - 4, .icon = true };
    header.action    = ACTION_PREVIOUS;
    panel_add(view, header, S("\uE76B"));
    header.x += (DAYS - 1) * CELL_WIDTH;
    header.action = ACTION_NEXT;
    panel_add(view, header, S("\uE76C"));
    header.x      = x + CELL_WIDTH;
    header.width  = (DAYS - 2) * CELL_WIDTH;
    header.icon   = false;
    header.action = ACTION_TODAY;
    panel_add(view, header, narrow(wide, length, text, sizeof(text)));
    y += HEADER_HEIGHT;

    for (int i = 0; i < DAYS; i++) {
        LCTYPE name = LOCALE_SSHORTESTDAYNAME1 + (LCTYPE)((first_day + i) % DAYS);
        length      = GetLocaleInfoEx(LOCALE_NAME_USER_DEFAULT, name, wide, 64);
        panel_add(view,
                  (PanelItem){ .x      = x + (float)i * CELL_WIDTH,
                               .y      = y,
                               .width  = CELL_WIDTH,
                               .height = WEEKDAY_HEIGHT,
                               .role   = PANEL_DIM },
                  narrow(wide, length, text, sizeof(text)));
    }
    y += WEEKDAY_HEIGHT;

    int count          = days_in_month(year, month);
    int previous_count = days_in_month(year, month == 1 ? 12 : month - 1);
    int day            = 1 - (first_weekday(first) - first_day + DAYS) % DAYS; // Of the first cell
    for (int i = 0; i < DAYS * WEEKS; i++, day++) {
        bool inside  = day >= 1 && day <= count;
        bool current = inside && today->wYear == year && today->wMonth == month && today->wDay == day;
        int  shown   = day < 1 ? day + previous_count : day > count ? day - count : day;
        int  written = snprintf(text, sizeof(text), "%d", shown);
        panel_add(view,
                  (PanelItem){ .x      = x + (float)(i % DAYS) * CELL_WIDTH,
                               .y      = y + (float)(i / DAYS) * CELL_HEIGHT,
                               .width  = CELL_WIDTH,
                               .height = CELL_HEIGHT,
                               .role   = current  ? PANEL_ACCENT
                                         : inside ? PANEL_TEXT
                                                  : PANEL_DIM },
                  str_view(text, (size_t)written));
    }
}

static void show_today(Panel *panel) {
    SYSTEMTIME now;
    GetLocalTime(&now);
    panel->state.calendar.year  = now.wYear;
    panel->state.calendar.month = now.wMonth;
}

static bool open_calendar(Panel *panel, HWND, UINT, WPARAM) {
    show_today(panel);
    return true;
}

static void build(Panel *panel, PanelView *view) {
    SYSTEMTIME now;
    DWORD      first_day = 0;
    GetLocalTime(&now);
    GetLocaleInfoEx(LOCALE_NAME_USER_DEFAULT, LOCALE_IFIRSTDAYOFWEEK | LOCALE_RETURN_NUMBER, (wchar_t *)&first_day,
                    sizeof(first_day) / sizeof(wchar_t));
    calendar_build(view, panel->state.calendar.year, panel->state.calendar.month, &now, (int)(first_day % DAYS));
}

static void scroll(Panel *panel, int steps) {
    move_month(&panel->state.calendar.year, &panel->state.calendar.month, -steps);
}

static bool click(Panel *panel, int action, float) {
    if (action == ACTION_TODAY) {
        show_today(panel);
    } else {
        scroll(panel, action == ACTION_PREVIOUS ? 1 : -1);
    }
    return true;
}

const PanelType PANEL_CALENDAR = {
    .name = "calendar", .open = open_calendar, .build = build, .click = click, .scroll = scroll
};
