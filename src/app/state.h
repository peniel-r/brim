#ifndef BRIM_STATE_H
#define BRIM_STATE_H

#include "app/bar.h"
#include "app/style.h"
#include "platform/look.h"
#include "script/runtime.h"
#include "widgets/widget.h"

// What the files of `app` share. All of it belongs to the main thread.

constexpr wchar_t BAR_CLASS[] = L"BrimBar";

constexpr size_t   ERROR_CAP        = 512;
constexpr UINT     WM_BRIM_WIDGET   = WM_APP + 3; // wParam: the widget that has something new
constexpr UINT     WM_BRIM_ACCESS   = WM_APP + 4; // From a screen reader; see accessible.h
constexpr UINT     WM_BRIM_SCRIPT   = WM_APP + 5; // For runtime_wake
constexpr UINT     WM_BRIM_FRONT    = WM_APP + 6; // From g_app.front
constexpr UINT     WM_BRIM_PICTURE  = WM_APP + 7; // A picture was loaded
constexpr UINT_PTR TIMER_WIDGETS    = 1;
constexpr UINT_PTR TIMER_REBUILD    = 2;
constexpr UINT_PTR TIMER_CONFIG     = 3;
constexpr UINT_PTR TIMER_NOTICE     = 4;
constexpr UINT_PTR TIMER_HIDE       = 5;
constexpr UINT_PTR TIMER_FADE       = 6;
constexpr UINT_PTR TIMER_SCRIPT     = 7;
constexpr UINT_PTR TIMER_SETTINGS   = 8;
constexpr UINT     REBUILD_DELAY_MS = 300; // Display changes arrive in bursts
constexpr size_t   NO_BAR           = SIZE_MAX;

// The folders of the configuration, the themes and the modules
enum { WATCH_CONFIG, WATCH_THEMES, WATCH_MODULES, WATCH_COUNT };

typedef struct {
    Widget widget;
    Side   side;
    Text  *texts[MAX_BARS]; // The laid-out texts of the widget
    float  x[MAX_BARS];     // Where the last redraw put it on each bar
    float  width[MAX_BARS]; // 0 if it is hidden there
    // The least width of its text, and the text that was measured for it
    float      reserved;
    WidgetText measured;
    bool       was_measured;
    size_t     shown[MAX_BARS]; // What look_of said when the text was laid out
    // For the fade from one text to the next
    Text    *old_texts[MAX_BARS];                      // nullptr without a fade
    float    shown_x[MAX_BARS], shown_width[MAX_BARS]; // As last drawn
    float    from_x[MAX_BARS], from_width[MAX_BARS];   // As drawn when the fade began
    uint64_t changed_ms;
} Item;

// Everything that comes from one version of the configuration. A reload fills the spare one and
// switches to it only if that worked.
typedef struct {
    Arena   *arena;
    Script   script;
    Runtime *runtime;
    Config   config;
    Item    *items;
    size_t   count;
} Profile;

typedef struct {
    const wchar_t   *config_path;
    bool             default_config;
    UINT             taskbar_created; // Windows sends this message when its taskbar has started
    HWND             window;
    ForegroundWatch *front; // For bars that have to go under full-screen windows
    Renderer        *renderer;
    Arena           *scratch; // Cleared after every use
    Profile          profiles[2];
    Profile         *active;
    Bar              bars[MAX_BARS];
    size_t           bar_count;
    uint64_t         redraws, redraw_us, startup_us;
    wchar_t          themes[MAX_PATH + 8]; // The folder with the user's themes; empty if the path is too long
    char             theme[128];           // Tried with the command `theme` instead of the configured one; or empty
    WindowsLook      look;
    wchar_t          modules[MAX_PATH + 8];   // The folder with modules, in the same way
    HANDLE           watches[WATCH_COUNT];    // nullptr if a folder cannot be watched
    wchar_t          settings[MAX_PATH + 16]; // The path of settings.toml
    uint64_t         settings_stamp;
    uint64_t         config_stamp; // Of the other files that were read last, even if they had a mistake
    Item            *hover;        // The widget under the pointer that reacts to the mouse, or nullptr
    size_t           hover_bar;
    size_t           hover_part; // Of its strip, if it has one
    Item            *focus;      // The widget that the keyboard has selected, or nullptr
    size_t           focus_bar;
    size_t           focus_part;
    uint32_t         focus_key;  // Of that part, see strip_key
    HWND             focus_from; // The window that had the focus before the bar
    Style            style;
    uint64_t         fade_start;        // In microseconds; 0 if no text is fading
    char             notice[ERROR_CAP]; // Shown instead of the widgets for a while; empty for none
    Text            *notice_text;
} App;

extern App g_app; // In app.c

#endif
