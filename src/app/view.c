#include "app/view.h"

#include "app/draw.h"
#include "app/pictures.h"
#include "app/popup.h"
#include "app/profile.h"
#include "app/strip.h"
#include "base/log.h"
#include "platform/foreground.h"

#include <stdio.h>
#include <string.h>

constexpr UINT NOTICE_MS = 10000;

size_t view_find_bar(HWND window) {
    for (size_t i = 0; i < g_app.bar_count; i++) {
        if (g_app.bars[i].window == window) {
            return i;
        }
    }
    return NO_BAR;
}

void view_reveal(Bar *bar) {
    if (bar->state == BAR_SHOWN || foreground_fullscreen(&bar->monitor, bar->cover) != nullptr) {
        return;
    }
    bool drawn = bar->state == BAR_HIDING;
    bar_reveal(bar);
    if (!drawn) {
        draw_all(); // Hidden bars are not kept up to date
    }
    SetTimer(g_app.window, TIMER_HIDE, BAR_STEP_MS, nullptr);
}

void view_notice(const char *notice) {
    if (notice[0] == '\0' && g_app.notice[0] == '\0') {
        return;
    }
    if (notice != g_app.notice) {
        if (notice[0] != '\0') {
            log_add(s((char *)notice));
        }
        snprintf(g_app.notice, sizeof(g_app.notice), "%s", notice);
    }
    text_destroy(g_app.notice_text);
    g_app.notice_text = nullptr;
    if (g_app.renderer == nullptr) {
        return; // create_view comes back to it
    }
    if (g_app.notice[0] != '\0') {
        WideString wide   = str_to_wide(g_app.scratch, s(g_app.notice));
        float      room   = g_app.bar_count > 0 ? g_app.bars[0].width - 2 * g_app.active->config.padding : 0;
        g_app.notice_text = text_create(g_app.renderer, L"", L"", wide.data, room);
        arena_clear(&g_app.scratch);
        SetTimer(g_app.window, TIMER_NOTICE, NOTICE_MS, nullptr);
        accessible_announce(g_app.bar_count > 0 ? g_app.bars[0].accessible : nullptr, s(g_app.notice));
        for (size_t i = 0; i < g_app.bar_count; i++) {
            view_reveal(&g_app.bars[i]);
        }
    } else {
        KillTimer(g_app.window, TIMER_NOTICE);
    }
    draw_all();
}

static void destroy_bars(void) {
    KillTimer(g_app.window, TIMER_HIDE);
    for (size_t i = 0; i < g_app.bar_count; i++) {
        bar_destroy(&g_app.bars[i]);
    }
    g_app.bar_count = 0;
}

static BOOL CALLBACK create_bar(HMONITOR monitor, HDC, RECT *, LPARAM) {
    if (g_app.bar_count == MAX_BARS) {
        return FALSE;
    }
    if (bar_create(&g_app.bars[g_app.bar_count], monitor, BAR_CLASS, g_app.renderer, &g_app.active->config)) {
        bar_set_backdrop(&g_app.bars[g_app.bar_count], style_backdrop(&g_app.style));
        g_app.bar_count++;
    }
    return TRUE;
}

void view_hide_bars(void) {
    bool busy = popup_owner() != nullptr || g_app.notice[0] != '\0' || view_find_bar(GetForegroundWindow()) != NO_BAR;
    bool more = false;
    for (size_t i = 0; i < g_app.bar_count; i++) {
        more = bar_step(&g_app.bars[i], busy) || more;
    }
    if (!more) {
        KillTimer(g_app.window, TIMER_HIDE);
    }
}

void view_destroy(void) {
    popup_destroy();
    KillTimer(g_app.window, TIMER_REBUILD);
    g_app.hover = nullptr;
    g_app.focus = nullptr;
    text_destroy(g_app.notice_text);
    g_app.notice_text = nullptr;
    destroy_bars();
    strip_forget_tip();
    if (g_app.active != nullptr) {
        profile_free_texts(g_app.active);
    }
    pictures_clear();
    renderer_destroy(g_app.renderer);
    g_app.renderer = nullptr;
}

static bool has_font(String family) {
    bool found = renderer_has_font(g_app.renderer, str_to_wide(g_app.scratch, family).data);
    arena_clear(&g_app.scratch);
    return found;
}

void view_check_icons(Config *config) {
    IconSet *icons = &config->icons;
    if (icons_need_font(icons) && !has_font(icons->font)) {
        size_t used = strlen(config->warning);
        String font = str_clip(icons->font, 80);
        snprintf(config->warning + used, sizeof(config->warning) - used,
                 "%s'icons.font': there is no font family '" STR_FMT "'", used > 0 ? "; " : "", STR_ARG(font));
        *icons = (IconSet){ .windows = icons->windows };
    }
    if (!has_font(icons->windows)) {
        icons->windows = S(ICONS_FALLBACK); // Windows 10
    }
}

bool view_create(void) {
    Config    *config = &g_app.active->config;
    WideString family = str_to_wide(g_app.scratch, config->font_family);
    WideString icons  = str_to_wide(g_app.scratch, config->icon_font);
    g_app.renderer    = renderer_create(&(RendererOptions){ family.data, config->font_size, icons.data, config->gpu });
    arena_clear(&g_app.scratch);
    if (g_app.renderer == nullptr) {
        return false;
    }
    view_check_icons(config);
    EnumDisplayMonitors(nullptr, nullptr, create_bar, 0);
    for (size_t i = 0; i < g_app.active->count; i++) {
        if (g_app.active->items[i].widget.type->per_monitor) {
            widget_wake(&g_app.active->items[i].widget); // The monitors may be different ones now
        }
    }
    draw_update(true);
    if (config->auto_hide) {
        SetTimer(g_app.window, TIMER_HIDE, BAR_STEP_MS, nullptr); // After the user has seen where it is
    }
    if (g_app.notice[0] != '\0') {
        view_notice(g_app.notice);
    }
    return true;
}

void view_apply_style(void) {
    g_app.style = style_bar(&g_app.active->config);
    for (size_t i = 0; i < g_app.bar_count; i++) {
        bar_set_backdrop(&g_app.bars[i], style_backdrop(&g_app.style));
    }
}
