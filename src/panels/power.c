#include "panels/panel.h"
#include "platform/power.h"

static const struct {
    PowerAction action;
    char       *icon;
    char       *text;
    char       *question; // Asked before anything that closes programs
} ROWS[] = {
    { POWER_LOCK, "\uE72E", "Lock", nullptr },
    { POWER_SLEEP, "\uE708", "Sleep", nullptr },
    { POWER_SIGN_OUT, "\uF3B1", "Sign out", "Sign out now?" },
    { POWER_RESTART, "\uE777", "Restart", "Restart now?" },
    { POWER_SHUT_DOWN, "\uE7E8", "Shut down", "Shut down now?" },
};
constexpr size_t ROW_COUNT = sizeof(ROWS) / sizeof(ROWS[0]);

static void build(Panel *panel, PanelView *view) {
    constexpr float ROW_HEIGHT = 34;
    view->width                = 190;
    view->height               = 2 * PANEL_PADDING + (float)ROW_COUNT * ROW_HEIGHT;
    for (size_t i = 0; i < ROW_COUNT; i++) {
        int       action = (int)i + 1;
        bool      asking = panel->state.confirm == action;
        PanelItem row    = { .x      = PANEL_PADDING,
                             .y      = PANEL_PADDING + (float)i * ROW_HEIGHT,
                             .width  = view->width - 2 * PANEL_PADDING,
                             .height = ROW_HEIGHT,
                             .role   = asking ? PANEL_ACCENT : PANEL_TEXT,
                             .action = action,
                             .indent = 38 };
        panel_add(view, row, s(asking ? ROWS[i].question : ROWS[i].text));
        if (!asking) {
            row.action = 0;
            row.icon   = true;
            row.indent = 10;
            panel_add(view, row, s(ROWS[i].icon));
        }
    }
}

static bool click(Panel *panel, int action, float) {
    size_t row = (size_t)action - 1;
    if (row >= ROW_COUNT) {
        return true;
    }
    if (ROWS[row].question != nullptr && panel->state.confirm != action) {
        panel->state.confirm = action;
        return true;
    }
    power_run(ROWS[row].action);
    return false;
}

const PanelType PANEL_POWER = { .name = "power", .build = build, .click = click };
