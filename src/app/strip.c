#include "app/strip.h"

#include "app/pictures.h"

#include <commctrl.h>
#include <string.h>

constexpr float ICON_SIZE = 16; // Most programs have a picture for this size, and others get blurred
constexpr float GAP       = 8;
constexpr float HIGHLIGHT = 4; // It reaches this far beside a part
constexpr float INSET     = 3; // Between the highlight and the edges of the bar
constexpr int   TIP_WIDTH = 300;
constexpr UINT  TIP_ID    = 1;

static struct {
    HWND     window; // nullptr before the first one
    HWND     bar;    // Whose part it is about, or nullptr
    uint32_t key;
    RECT     area;
    char     name[TRAY_NAME_CAP];
} g_tip;

size_t strip_parts(const Item *item) {
    const TrayStrip *strip = item->widget.strip;
    return strip != nullptr ? strip->count + (strip->more ? 1 : 0) : 0;
}

static float icon_size(const Item *item) {
    return item->widget.config->image_size > 0 ? item->widget.config->image_size : ICON_SIZE;
}

StripPlace strip_place(const Item *item, const Text *arrow, size_t part) {
    float size = icon_size(item);
    return (StripPlace){ (float)part * (size + GAP), part < item->widget.strip->count ? size
                                                     : arrow != nullptr               ? text_width(arrow)
                                                                                      : 0 };
}

float strip_width(const Item *item, const Text *arrow) {
    size_t parts = strip_parts(item);
    if (parts == 0) {
        return 0;
    }
    StripPlace last = strip_place(item, arrow, parts - 1);
    return last.x + last.width;
}

size_t strip_part_at(const Item *item, const Text *arrow, float x) {
    size_t parts = strip_parts(item), part = 0;
    while (part + 1 < parts && x >= strip_place(item, arrow, part + 1).x - GAP / 2) {
        part++;
    }
    return parts > 0 ? part : SIZE_MAX;
}

uint32_t strip_key(const Item *item, size_t part) {
    return part < item->widget.strip->count ? item->widget.strip->icons[part].id : 0;
}

size_t strip_follow(const Item *item, size_t part, uint32_t *key) {
    size_t parts = strip_parts(item);
    for (size_t i = 0; i < parts; i++) {
        if (strip_key(item, i) == *key) {
            return i;
        }
    }
    part = part < parts ? part : parts > 0 ? parts - 1 : 0;
    *key = strip_key(item, part);
    return part;
}

String strip_name(const Item *item, size_t part) {
    TrayStrip *strip = item->widget.strip;
    if (part >= strip->count) {
        return S("More tray icons");
    }
    return strip->icons[part].name[0] != '\0' ? s(strip->icons[part].name) : S("Tray icon");
}

void strip_draw(Surface *surface, const Item *item, const Text *arrow, float x, size_t selected, uint32_t color) {
    const Config *config = &g_app.active->config;
    for (size_t i = 0; i < strip_parts(item); i++) {
        StripPlace place = strip_place(item, arrow, i);
        if (i == selected) {
            style_highlight(&g_app.style, surface, x + place.x - HIGHLIGHT, INSET, place.width + 2 * HIGHLIGHT,
                            config->height - 2 * INSET, item->widget.config->radius, g_app.style.background);
        }
        if (i < item->widget.strip->count) {
            const TrayIcon *icon = &item->widget.strip->icons[i];
            char            name[TRAY_PICTURE_CAP];
            if (icon->picture != 0) {
                pictures_draw(surface, str_view(name, tray_picture_name(icon->id, icon->picture, name)), x + place.x,
                              (config->height - place.width) / 2, place.width, place.width,
                              item->widget.config->image_radius, color);
            }
        } else if (arrow != nullptr) {
            pictures_text(surface, &g_app.style, arrow, x + place.x, 0, config->height, color);
        }
    }
}

// The library is only needed here, so it is not loaded before there is something to show
static HWND create_tip(HWND bar) {
    HMODULE library = LoadLibraryExW(L"comctl32.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    typedef BOOL(WINAPI * Init)(const INITCOMMONCONTROLSEX *);
    Init init = library != nullptr ? (Init)(void *)GetProcAddress(library, "InitCommonControlsEx") : nullptr;
    if (init == nullptr || !init(&(INITCOMMONCONTROLSEX){ sizeof(INITCOMMONCONTROLSEX), ICC_BAR_CLASSES })) {
        return nullptr;
    }
    return CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, TOOLTIPS_CLASSW, nullptr,
                           WS_POPUP | TTS_ALWAYSTIP | TTS_NOPREFIX, 0, 0, 0, 0, bar, nullptr, GetModuleHandleW(nullptr),
                           nullptr);
}

static COLORREF tip_color(uint32_t color) {
    return RGB(color >> 16 & 0xFF, color >> 8 & 0xFF, color & 0xFF);
}

static TTTOOLINFOW tool_of(HWND bar) {
    return (TTTOOLINFOW){ .cbSize = TTTOOLINFOW_V2_SIZE, .hwnd = bar, .uId = TIP_ID }; // Without a manifest it is old
}

void strip_hide_tip(void) {
    if (g_tip.bar != nullptr) {
        TTTOOLINFOW tool = tool_of(g_tip.bar);
        SendMessageW(g_tip.window, TTM_DELTOOLW, 0, (LPARAM)&tool);
        g_tip.bar = nullptr;
    }
}

void strip_forget_tip(void) {
    g_tip.window = nullptr;
    g_tip.bar    = nullptr;
}

void strip_tip(HWND bar, const Item *item, size_t part, RECT area, LPARAM position) {
    String name = strip_name(item, part);
    if (g_tip.window == nullptr && (g_tip.window = create_tip(g_app.bars[0].window)) == nullptr) {
        return;
    }
    if (bar != g_tip.bar || strip_key(item, part) != g_tip.key || !EqualRect(&area, &g_tip.area) ||
        !StrEq(name, s(g_tip.name))) {
        Style       style = style_panel(&g_app.active->config);
        TTTOOLINFOW tool  = tool_of(bar);
        strip_hide_tip();
        g_tip.bar  = bar;
        g_tip.key  = strip_key(item, part);
        g_tip.area = area;
        name       = str_clip(name, sizeof(g_tip.name) - 1);
        memcpy(g_tip.name, name.data, name.length);
        g_tip.name[name.length] = '\0';
        tool.rect               = area;
        tool.lpszText           = (wchar_t *)str_to_wide(g_app.scratch, name).data;
        SendMessageW(g_tip.window, TTM_SETTIPBKCOLOR, tip_color(style.background), 0);
        SendMessageW(g_tip.window, TTM_SETTIPTEXTCOLOR, tip_color(style.foreground), 0);
        SendMessageW(g_tip.window, TTM_SETMAXTIPWIDTH, 0, MulDiv(TIP_WIDTH, (int)GetDpiForWindow(bar), 96));
        SendMessageW(g_tip.window, TTM_ADDTOOLW, 0, (LPARAM)&tool);
        arena_clear(&g_app.scratch);
    }
    MSG moved = { .hwnd = bar, .message = WM_MOUSEMOVE, .lParam = position };
    SendMessageW(g_tip.window, TTM_RELAYEVENT, 0, (LPARAM)&moved);
}
