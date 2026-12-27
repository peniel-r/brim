#include "panels/panel.h"
#include "platform/tray.h"

#include <string.h>

constexpr float  WIDTH    = 260;
constexpr float  HEIGHT   = 32; // Of a row
constexpr float  PICTURE  = 16;
constexpr float  INSET    = 8;  // Before the picture, and between it and the text
constexpr size_t MAX_ROWS = 12; // More are scrolled

static char g_images[TRAY_MAX_ICONS][TRAY_PICTURE_CAP]; // The names of the pictures, which have to outlive the items

static bool is_on_bar(const TrayStrip *strip, uint32_t id) {
    for (size_t i = 0; strip != nullptr && i < strip->count; i++) {
        if (strip->icons[i].id == id) {
            return true;
        }
    }
    return false;
}

// A tooltip may have several lines, a row has one
static String one_line(const char *name, char *line, size_t cap) {
    size_t length = 0;
    for (; *name != '\0' && length < cap; name++) {
        bool space = (unsigned char)*name <= ' ';
        if (!space || (length > 0 && line[length - 1] != ' ')) {
            line[length++] = space ? ' ' : *name;
        }
    }
    return str_trim(str_view(line, length));
}

void systray_rows(PanelView *view, const TrayIcon *icons, size_t count, const TrayStrip *strip) {
    size_t rows = 0;
    for (size_t i = 0; i < count; i++) {
        rows += !is_on_bar(strip, icons[i].id);
    }
    size_t shown   = rows < MAX_ROWS ? (rows > 0 ? rows : 1) : MAX_ROWS;
    bool   scrolls = rows > MAX_ROWS;
    view->width    = WIDTH;
    view->height   = (float)shown * HEIGHT + 2 * PANEL_PADDING;
    if (rows == 0) {
        panel_add(view, (PanelItem){ .y = PANEL_PADDING, .width = WIDTH, .height = HEIGHT, .role = PANEL_DIM },
                  S("No tray icons"));
        return;
    }
    if (scrolls) {
        view->scrolls[view->scroll_count++] = (PanelScroll){ .id      = 1,
                                                             .y       = PANEL_PADDING,
                                                             .width   = WIDTH,
                                                             .height  = (float)shown * HEIGHT,
                                                             .content = (float)rows * HEIGHT };
    }
    float  y    = PANEL_PADDING;
    size_t clip = scrolls ? 1 : 0;
    for (size_t i = 0; i < count && i < TRAY_MAX_ICONS; i++) {
        const TrayIcon *icon = &icons[i];
        char            line[TRAY_NAME_CAP];
        if (is_on_bar(strip, icon->id)) {
            continue;
        }
        String name = one_line(icon->name, line, sizeof(line));
        panel_add(view,
                  (PanelItem){ .x      = PANEL_PADDING,
                               .y      = y,
                               .width  = WIDTH - 2 * PANEL_PADDING,
                               .height = HEIGHT,
                               .action = (int)icon->id,
                               .indent = 2 * INSET + PICTURE,
                               .clip   = clip },
                  name.length > 0 ? name : S("Tray icon"));
        if (icon->picture != 0) {
            size_t length = tray_picture_name(icon->id, icon->picture, g_images[i]);
            panel_add(view,
                      (PanelItem){ .x      = PANEL_PADDING + INSET,
                                   .y      = y + (HEIGHT - PICTURE) / 2,
                                   .width  = PICTURE,
                                   .height = PICTURE,
                                   .role   = PANEL_PICTURE,
                                   .clip   = clip,
                                   .image  = str_view(g_images[i], length) },
                      S(""));
        }
        y += HEIGHT;
    }
}

static bool open_systray(Panel *panel, const PanelHost *host) {
    panel->state.tray.strip   = host->strip;
    panel->state.tray.service = service_open(SERVICE_TRAY, host->window, host->message, host->wparam);
    return panel->state.tray.service != nullptr;
}

static void close_systray(Panel *panel) {
    service_close(panel->state.tray.service);
}

static void build(Panel *panel, PanelView *view) {
    static TrayIcon icons[TRAY_MAX_ICONS]; // Too much for the stack
    systray_rows(view, icons, tray_list(icons, TRAY_MAX_ICONS), panel->state.tray.strip);
}

// Both leave the panel open, so that a second click makes a double one. It closes when the program shows something.
static bool click(Panel *panel, int action, float) {
    tray_click((uint32_t)action, panel->by_keyboard ? TRAY_USE : TRAY_LEFT, panel->at);
    return true;
}

static bool menu(Panel *panel, int action, bool middle) {
    tray_click((uint32_t)action, middle ? TRAY_MIDDLE : panel->by_keyboard ? TRAY_MENU : TRAY_RIGHT, panel->at);
    return true;
}

const PanelType PANEL_SYSTRAY = {
    .name = "systray", .open = open_systray, .close = close_systray, .build = build, .click = click, .menu = menu
};
