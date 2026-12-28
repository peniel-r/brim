#include "app/app.h"

#include "app/commands.h"
#include "app/draw.h"
#include "app/events.h"
#include "app/input.h"
#include "app/mouse.h"
#include "app/pictures.h"
#include "app/popup.h"
#include "app/profile.h"
#include "app/strip.h"
#include "app/view.h"
#include "base/log.h"
#include "platform/file.h"
#include "platform/service.h"
#include "platform/taskbar.h"
#include "script/settings.h"

#include <objbase.h>
#include <shellapi.h>
#include <windowsx.h>
#include <stdio.h>
#include <string.h>

constexpr size_t SCRATCH_CHUNK   = 4 * 1024;
constexpr UINT   CONFIG_DELAY_MS = 200; // Editors save in several steps
constexpr UINT   DRAG_DELAY_MS   = 120; // A slider that is being moved changes all the time

static const wchar_t MAIN_CLASS[] = L"BrimMain";

App g_app;

// Whether the windows and the renderer can stay. Creating them again would move other windows.
static bool same_view(const Config *a, const Config *b) {
    const Margin *m = &a->margin, *n = &b->margin;
    return m->left == n->left && m->top == n->top && m->right == n->right && m->bottom == n->bottom &&
           a->height == b->height && a->bottom == b->bottom && a->auto_hide == b->auto_hide &&
           a->reserve_space == b->reserve_space && a->gpu == b->gpu && a->taskbar == b->taskbar &&
           a->font_size == b->font_size && StrEq(a->font_family, b->font_family) && StrEq(a->icon_font, b->icon_font);
}

static void watch_files(void) {
    const wchar_t *const FOLDERS[] = { [WATCH_THEMES] = g_app.themes, [WATCH_MODULES] = g_app.modules };
    for (size_t i = 0; i < WATCH_COUNT; i++) {
        wchar_t inside[MAX_PATH + 16];
        if (g_app.watches[i] != nullptr) {
            continue;
        }
        if (i == WATCH_CONFIG) {
            g_app.watches[i] = file_watch(g_app.config_path, false);
        } else if (FOLDERS[i][0] != L'\0') {
            swprintf(inside, MAX_PATH + 16, L"%ls\\*", FOLDERS[i]);
            g_app.watches[i] = file_watch(inside, i == WATCH_MODULES);
        }
    }
}
static bool check_font(Config *config, const char *setting, String family) {
    size_t used  = strlen(config->warning);
    bool   found = renderer_has_font(g_app.renderer, str_to_wide(g_app.scratch, family).data);
    arena_clear(&g_app.scratch);
    if (!found) {
        family = str_clip(family, 80);
        snprintf(config->warning + used, sizeof(config->warning) - used,
                 "%s'%s': there is no font family '" STR_FMT "'", used > 0 ? "; " : "", setting, STR_ARG(family));
    }
    return found;
}

// Only the renderer knows the fonts, so config_load cannot do this
static void check_fonts(Profile *profile) {
    check_font(&profile->config, "font.family", profile->config.font_family);
    for (size_t i = 0; i < profile->count; i++) {
        String family = profile->items[i].widget.config->icon_font;
        if (family.length > 0 && !check_font(&profile->config, "icon_font", family)) {
            return; // A style may give the same one to every widget
        }
    }
}

static void check_pictures(Profile *profile) {
    for (size_t i = 0; i < profile->count; i++) {
        size_t used = strlen(profile->config.warning);
        String name = profile->items[i].widget.config->image;
        if (!pictures_exist(name)) {
            name = str_clip(name, 100);
            snprintf(profile->config.warning + used, sizeof(profile->config.warning) - used,
                     "%s'image': there is no file '" STR_FMT "'", used > 0 ? "; " : "", STR_ARG(name));
        }
    }
}

static bool write_settings(void) {
    char   error[ERROR_CAP];
    String text  = {};
    Arena *arena = arena_create(SCRATCH_CHUNK);
    bool   ok =
        settings_text(&g_app.active->script, arena, &text, error, sizeof(error)) && file_write(g_app.settings, text);
    g_app.settings_stamp = file_stamp(g_app.settings);
    ArenaFree(arena);
    return ok;
}

// With `settings`, tries what a panel has changed, and keeps that panel open
static bool reload(bool use_file, const String *settings, char *error, size_t cap) {
    Profile *previous = g_app.active;
    Profile *next     = previous == &g_app.profiles[0] ? &g_app.profiles[1] : &g_app.profiles[0];
    watch_files();
    HeldPanel held = {};
    if (!profile_load(next, use_file, settings, error, cap)) {
        return false;
    }
    for (size_t i = 0; i < next->count; i++) {
        for (size_t p = 0; previous != nullptr && p < previous->count; p++) {
            widget_inherit(&next->items[i].widget, &previous->items[p].widget);
        }
    }
    bool keep = previous != nullptr && g_app.renderer != nullptr && same_view(&previous->config, &next->config);
    if (previous != nullptr) {
        if (settings != nullptr) {
            input_hold_panel(&held);
        } else {
            popup_close();
        }
        g_app.hover = nullptr;
        g_app.focus = nullptr;
        strip_hide_tip();
        if (!keep) {
            view_destroy();
        }
        profile_free(previous);
    }
    g_app.active = next;
    taskbar_apply(next->config.taskbar);
    runtime_start(next->runtime);
    view_apply_style();
    pictures_check();
    event_reload(); // The texts follow as they are updated
    if (keep) {
        view_check_icons(&next->config);
        draw_update(true);
    } else if (!view_create()) {
        popup_close();
        snprintf(error, cap, "drawing could not be set up");
        return false;
    }
    input_restore_panel(&held);
    if (settings != nullptr || (use_file && next->config.settings_dropped)) {
        if (!write_settings()) {
            snprintf(next->config.warning, sizeof(next->config.warning), "settings.toml cannot be written");
        }
    }
    check_fonts(next);
    check_pictures(next);
    view_notice(next->config.warning);
    return true;
}

bool app_reload(bool use_file, char *error, size_t cap) {
    return reload(use_file, nullptr, error, cap);
}

// Uses and saves what a script has changed, or goes back to what was there if that is a mistake
static void save_settings(void) {
    char     error[ERROR_CAP] = {}, theme[sizeof(g_app.theme)];
    String   text             = {};
    Profile *profile          = g_app.active;
    Arena   *arena            = arena_create(SCRATCH_CHUNK);
    KillTimer(g_app.window, TIMER_SETTINGS);
    memcpy(theme, g_app.theme, sizeof(theme));
    if (runtime_wants_theme(profile->runtime)) {
        g_app.theme[0] = '\0'; // It wins over one that was only tried
    }
    runtime_saved(profile->runtime);
    if (!settings_text(&profile->script, arena, &text, error, sizeof(error)) ||
        !reload(true, &text, error, sizeof(error))) {
        if (g_app.active == profile) {
            memcpy(g_app.theme, theme, sizeof(theme));
            settings_revert(&profile->script);
            popup_refresh();
        }
        view_notice(error);
    }
    ArenaFree(arena);
}

bool app_check(char *message, size_t cap) {
    Profile *spare = g_app.active == &g_app.profiles[0] ? &g_app.profiles[1] : &g_app.profiles[0];
    message[0]     = '\0';
    profile_end_fade(g_app.active); // Freeing a profile stops its timer
    for (int i = 0; i < 2; i++) {
        bool  dark            = (i == 0) == g_app.look.dark; // As it is now first: its messages need no explanation
        char  text[ERROR_CAP] = {};
        bool  ok              = profile_check(spare, dark, text, sizeof(text));
        char *when            = i == 0 ? "" : dark ? "while Windows is dark: " : "while Windows is light: ";
        if (ok) {
            view_check_icons(&spare->config);
            check_fonts(spare);
            check_pictures(spare);
            snprintf(text, sizeof(text), "%s", spare->config.warning);
            profile_free(spare);
        }
        if (message[0] == '\0' && text[0] != '\0') {
            snprintf(message, cap, "%s%s", when, text);
        }
        if (!ok) {
            snprintf(message, cap, "%s%s", when, text);
            return false;
        }
    }
    return true;
}

// Calls functions of the script: for a message, or those whose timer is due
static void run_script(WPARAM wparam, bool timer) {
    char     error[ERROR_CAP] = {};
    Profile *profile          = g_app.active;
    if (profile == nullptr || g_app.renderer == nullptr) {
        return;
    }
    if (timer) {
        runtime_tick(profile->runtime, error, sizeof(error));
    } else {
        runtime_wake(profile->runtime, wparam, error, sizeof(error));
    }
    if (runtime_wants_refresh(profile->runtime)) {
        for (size_t i = 0; i < profile->count; i++) {
            Widget *widget = &profile->items[i].widget;
            if (runtime_refreshes(profile->runtime, widget->config->type) ||
                (widget->config->name.length > 0 && runtime_refreshes(profile->runtime, widget->config->name))) {
                widget_wake(widget);
            }
        }
        runtime_refreshed(profile->runtime);
        draw_update(false);
        popup_refresh();
    }
    if (error[0] != '\0') {
        view_notice(error);
    }
    if (runtime_wants_save(profile->runtime)) {
        if (popup_dragging()) {
            SetTimer(g_app.window, TIMER_SETTINGS, DRAG_DELAY_MS, nullptr);
        } else {
            save_settings();
        }
    }
}

// The colors of Windows may have been changed
static void check_style(void) {
    if (g_app.renderer != nullptr) {
        bool contrast = g_app.style.contrast;
        view_apply_style();
        if (contrast || g_app.style.contrast) {
            popup_close();
            draw_all();
        }
    }
}

// The light and dark mode or the accent color of Windows may have been changed
static void check_look(void) {
    char        error[ERROR_CAP] = {};
    WindowsLook look             = look_get();
    if (g_app.active != nullptr && (look.dark != g_app.look.dark || look.accent != g_app.look.accent) &&
        !app_reload(true, error, sizeof(error))) {
        view_notice(error);
    }
}

// The file may have been changed
static void check_config(void) {
    char error[ERROR_CAP] = {};
    KillTimer(g_app.window, TIMER_CONFIG);
    watch_files(); // A folder may be new
    bool changed = profile_stamp() != g_app.config_stamp || file_stamp(g_app.settings) != g_app.settings_stamp;
    if (!changed) {
        pictures_check(); // One may be in this folder
        if (g_app.renderer != nullptr) {
            draw_all();
            popup_redraw();
        }
    } else if (!app_reload(true, error, sizeof(error))) {
        view_notice(error);
    }
}

static LRESULT CALLBACK main_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    switch (message) {
        case WM_BRIM_IPC:
            command_run((IpcRequest *)lparam);
            return 0;
        case WM_BRIM_SCRIPT:
            run_script(wparam, false);
            return 0;
        case WM_BRIM_FRONT:
            for (size_t i = 0; i < g_app.bar_count; i++) {
                bar_cover(&g_app.bars[i]);
            }
            return 0;
        case WM_BRIM_WIDGET:
            draw_wake(wparam);
            return 0;
        case WM_BRIM_PICTURE:
            pictures_arrived();
            return 0;
        case WM_TIMER:
            if (wparam == TIMER_REBUILD) {
                view_destroy();
                if (!view_create()) {
                    SetTimer(window, TIMER_REBUILD, 5000, nullptr);
                }
            } else if (wparam == TIMER_CONFIG) {
                check_config();
            } else if (wparam == TIMER_FADE) {
                if (g_app.fade_start != 0) {
                    draw_fade();
                }
            } else if (wparam == TIMER_HIDE) {
                view_hide_bars();
            } else if (wparam == TIMER_SCRIPT) {
                run_script(0, true);
            } else if (wparam == TIMER_SETTINGS) {
                KillTimer(window, TIMER_SETTINGS);
                if (g_app.active != nullptr && runtime_wants_save(g_app.active->runtime)) {
                    save_settings();
                }
            } else if (wparam == TIMER_NOTICE) {
                view_notice("");
            } else if (g_app.renderer != nullptr) {
                draw_update(false);
            }
            return 0;
        case WM_TIMECHANGE:
            if (g_app.renderer != nullptr) {
                draw_update(false);
            }
            return 0;
        case WM_POWERBROADCAST:
            if (wparam == PBT_APMPOWERSTATUSCHANGE || wparam == PBT_APMRESUMEAUTOMATIC) {
                draw_wake_all();
                service_notify(SERVICE_POWER);
            }
            return TRUE;
        case WM_DWMCOLORIZATIONCOLORCHANGED:
            check_look();
            return 0;
        case WM_SYSCOLORCHANGE:
            check_style();
            return 0;
        case WM_SETTINGCHANGE:
            if (wparam == SPI_SETHIGHCONTRAST) {
                check_style();
            } else if (lparam != 0 && wcscmp((const wchar_t *)lparam, L"ImmersiveColorSet") == 0) {
                check_look();
            }
            for (size_t i = 0; wparam == SPI_SETWORKAREA && i < g_app.bar_count; i++) {
                if (!g_app.bars[i].reserved) {
                    bar_place(&g_app.bars[i], &g_app.active->config);
                }
            }
            return 0;
        case WM_DISPLAYCHANGE:
            SetTimer(window, TIMER_REBUILD, REBUILD_DELAY_MS, nullptr);
            return 0;
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
    }
    if (message == g_app.taskbar_created && message != 0) {
        taskbar_refresh();
        SetTimer(window, TIMER_REBUILD, REBUILD_DELAY_MS, nullptr); // It has forgotten the space we reserved
        return 0;
    }
    return DefWindowProcW(window, message, wparam, lparam);
}

static LRESULT CALLBACK bar_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    size_t bar   = view_find_bar(window);
    float  scale = 96 / (float)GetDpiForWindow(window);
    if (bar == NO_BAR) {
        return DefWindowProcW(window, message, wparam, lparam); // Being created or destroyed
    }
    switch (message) {
        case WM_GETOBJECT:
            return accessible_answer(&g_app.bars[bar].accessible, input_list_widgets, WM_BRIM_ACCESS, window, wparam,
                                     lparam);
        case WM_BRIM_ACCESS:
            input_obey(bar, (int)wparam, lparam);
            return 0;
        case WM_KEYDOWN:
            if (input_key(bar, wparam)) {
                return 0;
            }
            break;
        case WM_CONTEXTMENU:
            if (lparam == -1) { // By keyboard
                input_key(bar, VK_APPS);
            }
            return 0;
        case WM_NCACTIVATE:
            return DefWindowProcW(window, message, TRUE, lparam); // See backdrop.h
        case WM_ACTIVATE:
            if (LOWORD(wparam) == WA_INACTIVE && g_app.focus != nullptr) {
                input_select(bar, nullptr);
            }
            break;
        case WM_BRIM_APPBAR:
            if (wparam == ABN_POSCHANGED) {
                bar_place(&g_app.bars[bar], &g_app.active->config);
            } else if (wparam == ABN_FULLSCREENAPP) {
                bar_cover(&g_app.bars[bar]);
            }
            return 0;
        case WM_LBUTTONDOWN:
        case WM_RBUTTONDOWN:
        case WM_MBUTTONDOWN: {
            MouseAction action = message == WM_LBUTTONDOWN   ? MOUSE_LEFT
                                 : message == WM_RBUTTONDOWN ? MOUSE_RIGHT
                                                             : MOUSE_MIDDLE;
            input_press(bar, (float)GET_X_LPARAM(lparam) * scale, action);
            return 0;
        }
        case WM_LBUTTONUP:
        case WM_RBUTTONUP:
        case WM_MBUTTONUP: {
            MouseAction action = message == WM_LBUTTONUP   ? MOUSE_LEFT
                                 : message == WM_RBUTTONUP ? MOUSE_RIGHT
                                                           : MOUSE_MIDDLE;
            input_release(bar, (float)GET_X_LPARAM(lparam) * scale, action);
            return 0;
        }
        case WM_KEYUP:
            if (wparam == VK_APPS) { // Windows would make a second WM_CONTEXTMENU of it
                return 0;
            }
            break;
        case WM_MOUSEWHEEL: {
            POINT at    = { GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam) };
            int   steps = mouse_wheel_steps(wparam);
            if (steps != 0 && ScreenToClient(window, &at)) {
                input_mouse(bar, (float)at.x * scale, (MouseInput){ .action = MOUSE_SCROLL, .steps = steps });
            }
            return 0;
        }
        case WM_MOUSEMOVE:
            view_reveal(&g_app.bars[bar]);
            if (g_app.hover == nullptr || g_app.hover_bar != bar) {
                mouse_track_leave(window);
            }
            input_hover(bar, lparam);
            return 0;
        case WM_MOUSELEAVE:
            if (g_app.hover_bar == bar) {
                input_leave();
            }
            return 0;
        case WM_DPICHANGED:
            SetTimer(g_app.window, TIMER_REBUILD, REBUILD_DELAY_MS, nullptr);
            return 0;
        case WM_MOUSEACTIVATE:
            return MA_NOACTIVATE;
    }
    return DefWindowProcW(window, message, wparam, lparam);
}

static bool start(char *error, size_t cap) {
    HINSTANCE instance   = GetModuleHandleW(nullptr);
    HICON     icon       = LoadIconW(instance, MAKEINTRESOURCEW(1)); // brim.rc; nullptr in the tests
    WNDCLASSW main_class = {
        .lpfnWndProc = main_proc, .hInstance = instance, .hIcon = icon, .lpszClassName = MAIN_CLASS
    };
    WNDCLASSW bar_class = { .lpfnWndProc   = bar_proc,
                            .hInstance     = instance,
                            .hIcon         = icon,
                            .lpszClassName = BAR_CLASS,
                            .hCursor       = LoadCursorW(nullptr, IDC_ARROW) };
    // A hidden top-level window, because message-only windows miss display and clock changes
    if (!RegisterClassW(&main_class) || !RegisterClassW(&bar_class) ||
        (g_app.window = CreateWindowExW(WS_EX_TOOLWINDOW, MAIN_CLASS, L"brim", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr,
                                        instance, nullptr)) == nullptr) {
        snprintf(error, cap, "the window could not be created");
        return false;
    }
    if (!ipc_start(g_app.window, L"brim")) {
        snprintf(error, cap, "brim is already running");
        return false;
    }
    g_app.front = foreground_watch(g_app.window, WM_BRIM_FRONT, 0);
    if (app_reload(true, error, cap)) {
        return true;
    }
    // A mistake in the file: show it on the bar, which picks up the corrected file by itself
    char ignored[ERROR_CAP];
    if (g_app.active != nullptr || !app_reload(false, ignored, sizeof(ignored))) {
        return false;
    }
    view_notice(error);
    return true;
}

static void stop_watching(size_t index) {
    if (g_app.watches[index] != nullptr) {
        FindCloseChangeNotification(g_app.watches[index]);
        g_app.watches[index] = nullptr;
    }
}

// Handles messages, and changes in the folders of the configuration and the themes, until the program ends
static void run_messages(void) {
    for (;;) {
        HANDLE handles[WATCH_COUNT];
        DWORD  count = 0;
        for (size_t i = 0; i < WATCH_COUNT; i++) {
            if (g_app.watches[i] != nullptr) {
                handles[count++] = g_app.watches[i];
            }
        }
        DWORD ready = MsgWaitForMultipleObjectsEx(count, handles, INFINITE, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
        if (count > 0 && ready != WAIT_OBJECT_0 + count) {
            for (size_t i = 0; i < WATCH_COUNT; i++) {
                bool changed = ready >= WAIT_OBJECT_0 + count || g_app.watches[i] == handles[ready - WAIT_OBJECT_0];
                if (changed && (ready >= WAIT_OBJECT_0 + count || !FindNextChangeNotification(g_app.watches[i]))) {
                    stop_watching(i); // The folder is gone; the next reload tries again
                }
            }
            SetTimer(g_app.window, TIMER_CONFIG, CONFIG_DELAY_MS, nullptr);
            continue;
        }
        MSG message;
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
            if (message.message == WM_QUIT) {
                return;
            }
            TranslateMessage(&message); // For the inputs of panels
            DispatchMessageW(&message);
        }
    }
}

int app_run(const wchar_t *config_path, bool is_default) {
    char error[ERROR_CAP] = {};
    g_app.config_path     = config_path;
    const wchar_t *name   = wcsrchr(config_path, L'\\');
    int            folder = name != nullptr ? (int)(name - config_path) + 1 : 0;
    if (swprintf(g_app.themes, MAX_PATH + 8, L"%.*lsthemes", folder, config_path) < 0) {
        g_app.themes[0] = L'\0';
    }
    if (swprintf(g_app.modules, MAX_PATH + 8, L"%.*lsmodules", folder, config_path) < 0) {
        g_app.modules[0] = L'\0';
    }
    if (swprintf(g_app.settings, MAX_PATH + 16, L"%.*lssettings.toml", folder, config_path) < 0) {
        g_app.settings[0] = L'\0';
    }
    g_app.default_config  = is_default;
    g_app.taskbar_created = RegisterWindowMessageW(L"TaskbarCreated");
    g_app.scratch         = arena_create(SCRATCH_CHUNK);
    log_listen(event_log);
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);

    bool started = start(error, sizeof(error));
    if (started) {
        run_messages();
    } else {
        MessageBoxW(nullptr, str_to_wide(g_app.scratch, s(error)).data, L"brim", MB_ICONERROR);
        if (g_app.window != nullptr) {
            DestroyWindow(g_app.window);
        }
    }

    ipc_stop();
    taskbar_apply(TASKBAR_SHOW);
    foreground_unwatch(g_app.front);
    for (size_t i = 0; i < WATCH_COUNT; i++) {
        stop_watching(i);
    }
    view_destroy();
    if (g_app.active != nullptr) {
        profile_free(g_app.active);
    }
    ArenaFree(g_app.scratch);
    CoUninitialize();
    return started ? 0 : 1;
}
