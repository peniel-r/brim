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
    if (profile->arena != nullptr) {
        ArenaFree(profile->arena);
        profile->arena = nullptr;
    }
}

uint64_t profile_stamp(void) {
    wchar_t pattern[MAX_PATH + 16];
    swprintf(pattern, MAX_PATH + 16, L"%ls\\*.toml", g_app.themes);
    return file_stamp(g_app.config_path) * 31 + (g_app.themes[0] != L'\0' ? file_stamp(pattern) : 0);
}

static bool profile_fill(Profile *profile, bool use_file, char *error, size_t cap) {
    String source  = {};
    profile->arena = arena_create(PROFILE_CHUNK);
    if (!script_open(&profile->script, LUA_MEMORY_LIMIT)) {
        snprintf(error, cap, "not enough memory");
        return false;
    }
    if (use_file) {
        g_app.config_stamp = profile_stamp();
    }
    if (use_file && !file_read(profile->arena, g_app.config_path, MAX_CONFIG_BYTES, &source)) {
        snprintf(error, cap, "the configuration file cannot be read");
        return false;
    }
    Config *config    = &profile->config;
    g_app.look        = look_get();
    ConfigInput input = { .source = source, .look = g_app.look };
    if (use_file) {
        input.theme  = s(g_app.theme);
        input.themes = g_app.themes[0] != L'\0' ? g_app.themes : nullptr;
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

bool profile_load(Profile *profile, bool use_file, char *error, size_t cap) {
    if (!profile_fill(profile, use_file, error, cap)) {
        profile_free(profile);
        return false;
    }
    return true;
}
