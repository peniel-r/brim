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

static bool is_folder(const wchar_t *path) {
    DWORD attributes = GetFileAttributesW(path);
    return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
}

// Looks into the folder `icons` beside `file`. Leaves the path of the one with the files.
static bool find_files(IconSet *icons, const wchar_t *file) {
    wchar_t        path[1024], full[1024];
    const wchar_t *end    = wcsrchr(file, L'\\');
    int            folder = end != nullptr ? (int)(end - file) + 1 : 0;
    WideString     name   = str_to_wide(g_app.scratch, icons->folder);
    int            length = swprintf(path, 1000, L"%.*lsicons\\%ls", folder, file, name.data);
    arena_clear(&g_app.scratch);
    if (length < 0) {
        return false;
    }
    wcscpy(path + length, L"\\32");
    icons->large = is_folder(path);
    wcscpy(path + length, L"\\22");
    if (!is_folder(path) || GetFullPathNameW(path, 1024, full, nullptr) >= 1024) {
        return false;
    }
    size_t whole = wcslen(full) - 3;
    // One that does not fit is cut off, and not found
    icons->path[str_from_wide(full, whole, icons->path, sizeof(icons->path) - 1).length] = '\0';
    return true;
}

// Those of the user win over those that came with the program
static bool has_files(IconSet *icons) {
    wchar_t program[1024];
    DWORD   length = GetModuleFileNameW(nullptr, program, 1024);
    return find_files(icons, g_app.config_path) || (length > 0 && length < 1024 && find_files(icons, program));
}

static void warn(Config *config, const char *format, String name) {
    size_t used = strlen(config->warning);
    name        = str_clip(name, 80);
    snprintf(config->warning + used, sizeof(config->warning) - used, used > 0 ? "; " : "");
    used = strlen(config->warning);
    snprintf(config->warning + used, sizeof(config->warning) - used, format, STR_ARG(name));
}

void view_check_icons(Config *config) {
    IconSet *icons = &config->icons;
    if (icons->folder.length > 0 && !has_files(icons)) {
        warn(config, "'icons.files': there is no folder 'icons\\" STR_FMT "\\22'", icons->folder);
        *icons = (IconSet){ .windows = icons->windows };
    }
    if (icons_need_font(icons) && !has_font(icons->font)) {
        warn(config, "'icons.font': there is no font family '" STR_FMT "'", icons->font);
        *icons = (IconSet){ .windows = icons->windows };
    }
    if (!has_font(icons->windows)) {
        icons->windows = S(ICONS_FALLBACK); // Windows 10
    }
}

// Gives the folder with the fonts that came with the program. Empty if its path is too long.
static void fonts_folder(wchar_t *path, size_t cap) {
    DWORD    length = GetModuleFileNameW(nullptr, path, (DWORD)cap);
    wchar_t *name   = length > 0 && length < cap ? wcsrchr(path, L'\\') : nullptr;
    if (name == nullptr || (size_t)(name - path) + sizeof("\\fonts") > cap) {
        path[0] = L'\0';
    } else {
        wcscpy(name, L"\\fonts");
    }
}

bool view_create(void) {
    wchar_t    fonts[1024];
    Config    *config = &g_app.active->config;
    WideString family = str_to_wide(g_app.scratch, config->font_family);
    WideString icons  = str_to_wide(g_app.scratch, config->icon_font);
    fonts_folder(fonts, 1024);
    g_app.renderer = renderer_create(&(RendererOptions){ .font_family = family.data,
                                                         .font_size   = config->font_size,
                                                         .icon_font   = icons.data,
                                                         .gpu         = config->gpu,
                                                         .fonts       = fonts });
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
