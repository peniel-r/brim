#include "app/profile.h"

#include "platform/file.h"
#include "panels/panel.h"

#include <stdio.h>

constexpr size_t PROFILE_CHUNK    = 16 * 1024;
constexpr size_t MAX_CONFIG_BYTES = 1024 * 1024;
constexpr size_t LUA_MEMORY_LIMIT = 8 * 1024 * 1024;

void profile_end_fade(Profile *profile) {
    KillTimer(g_app.window, TIMER_FADE);
    g_app.fade_start = 0;
    for (size_t i = 0; i < profile->count; i++) {
        for (size_t t = 0; t < MAX_BARS; t++) {
            text_destroy(profile->items[i].old_texts[t]);
            profile->items[i].old_texts[t] = nullptr;
        }
    }
}

void profile_free_texts(Profile *profile) {
    profile_end_fade(profile);
    for (size_t i = 0; i < profile->count; i++) {
        for (size_t t = 0; t < MAX_BARS; t++) {
            text_destroy(profile->items[i].texts[t]);
            profile->items[i].texts[t] = nullptr;
        }
        profile->items[i].was_measured = false; // The font may change
    }
}

void profile_free(Profile *profile) {
    profile_free_texts(profile);
    for (size_t i = 0; i < profile->count; i++) {
        widget_destroy(&profile->items[i].widget);
    }
    profile->count = 0;
    script_close(&profile->script);
    runtime_close(profile->runtime);
    profile->runtime = nullptr;
    if (profile->arena != nullptr) {
        ArenaFree(profile->arena);
        profile->arena = nullptr;
    }
}

uint64_t profile_stamp(void) {
    wchar_t pattern[MAX_PATH + 16];
    swprintf(pattern, MAX_PATH + 16, L"%ls\\*.toml", g_app.themes);
    return file_stamp(g_app.config_path) * 31 + (g_app.themes[0] != L'\0' ? file_stamp(pattern) : 0) +
           (g_app.modules[0] != L'\0' ? file_stamp_tree(g_app.modules, L".lua") * 7 : 0);
}

typedef enum { USE_DEFAULTS, USE_FILE, USE_CHECK } Use;

static bool profile_fill(Profile *profile, Use use, WindowsLook look, const String *settings, char *error, size_t cap) {
    bool   use_file = use != USE_DEFAULTS;
    String source   = {};
    profile->arena  = arena_create(PROFILE_CHUNK);
    if (!script_open(&profile->script, LUA_MEMORY_LIMIT)) {
        snprintf(error, cap, "not enough memory");
        return false;
    }
    static SettingsWidget widgets[32];
    RuntimeHost           scripts = { .window       = g_app.window,
                                      .message      = WM_BRIM_SCRIPT,
                                      .timer        = TIMER_SCRIPT,
                                      .modules      = use_file && g_app.modules[0] != L'\0' ? g_app.modules : nullptr,
                                      .themes       = g_app.themes[0] != L'\0' ? g_app.themes : nullptr,
                                      .widgets      = widgets,
                                      .widget_count = widget_list(widgets, sizeof(widgets) / sizeof(widgets[0])),
                                      .check        = use == USE_CHECK };
    profile->runtime              = runtime_open(&profile->script, &scripts);
    if (profile->runtime == nullptr) {
        snprintf(error, cap, "not enough memory");
        return false;
    }
    if (use == USE_FILE) {
        g_app.config_stamp   = profile_stamp();
        g_app.settings_stamp = file_stamp(g_app.settings);
    }
    if (!runtime_require(profile->runtime, "settings", error, cap)) {
        return false;
    }
    if (use_file && !file_read(profile->arena, g_app.config_path, MAX_CONFIG_BYTES, &source)) {
        snprintf(error, cap, "the configuration file cannot be read");
        return false;
    }
    Config     *config = &profile->config;
    ConfigInput input  = { .source = source, .look = look };
    if (use_file) {
        input.settings = *settings;
        input.theme    = s(g_app.theme);
        input.themes   = g_app.themes[0] != L'\0' ? g_app.themes : nullptr;
    }
    if (!config_load(config, &profile->script, profile->arena, &input, error, cap)) {
        return false;
    }
    size_t total = 0;
    for (size_t side = 0; side < SIDE_COUNT; side++) {
        total += config->widgets[side].count;
    }
    WidgetHost host = { .window = g_app.window, .message = WM_BRIM_WIDGET };
    profile->items  = arena_new(profile->arena, Item, total);
    for (size_t side = 0; side < SIDE_COUNT; side++) {
        for (size_t i = 0; i < config->widgets[side].count; i++) {
            Item *item = &profile->items[profile->count++];
            item->side = (Side)side;
            PanelSource source;
            if (!widget_init(&item->widget, &config->widgets[side].items[i], &host, error, cap)) {
                return false;
            }
            String panel = widget_panel(&item->widget);
            if (panel.length > 0 && !panel_find(&config->panels, panel, &source)) {
                snprintf(error, cap, "unknown panel '" STR_FMT "'", STR_ARG(panel));
                return false;
            }
        }
    }
    return true;
}

// The user did not write settings.toml, so a mistake in it must not take away the rest of their configuration
static bool profile_try(Profile *profile, Use use, WindowsLook look, const String *settings, char *error, size_t cap) {
    char   reason[128] = {};
    Arena *arena       = arena_create(1024);
    String none = {}, saved = {};
    bool   given = settings != nullptr || use == USE_DEFAULTS, ok = false;
    if (!given && !file_read(arena, g_app.settings, SETTINGS_MAX_BYTES, &saved)) {
        snprintf(reason, sizeof(reason), "it cannot be read");
    }
    settings = settings != nullptr ? settings : &saved;
    ok       = profile_fill(profile, use, look, settings, error, cap);
    if (!ok && !given && saved.length > 0) {
        profile_free(profile);
        snprintf(reason, sizeof(reason), "%s", error);
        ok = profile_fill(profile, use, look, &none, error, cap);
    }
    if (!ok) {
        profile_free(profile);
    } else if (reason[0] != '\0') {
        snprintf(profile->config.warning, sizeof(profile->config.warning), "settings.toml is not used: %s", reason);
    }
    ArenaFree(arena);
    return ok;
}

bool profile_load(Profile *profile, bool use_file, const String *settings, char *error, size_t cap) {
    g_app.look = look_get();
    return profile_try(profile, use_file ? USE_FILE : USE_DEFAULTS, g_app.look, settings, error, cap);
}

bool profile_check(Profile *profile, bool dark, char *error, size_t cap) {
    WindowsLook look = look_get();
    look.dark        = dark;
    return profile_try(profile, USE_CHECK, look, nullptr, error, cap);
}
