#ifndef BRIM_TRAY_TABLE_H
#define BRIM_TRAY_TABLE_H

#include "base/text.h"

#include <windows.h>

// The icons that programs put into the tray: reads their messages, and decides what a click sends to them. Knows no
// windows of its own; platform/tray does.

constexpr size_t TRAY_MAX_ICONS    = 64;
constexpr size_t TRAY_MAX_MESSAGES = 4;
constexpr size_t TRAY_NAME_CAP     = 256; // In UTF-8, with the zero at the end

// What Shell_NotifyIcon sends to the window of the tray. Not documented, but the same since Windows XP. Handles have 32
// bits in it, also from 64-bit programs. Later versions add more at the end.
typedef struct {
    uint32_t signature; // 0x34753423
    uint32_t message;   // NIM_ADD and so on
    uint32_t size, window, uid, flags, callback, icon;
    wchar_t  tip[128]; // This and the next texts may lack the zero at the end
    uint32_t state, state_mask;
    wchar_t  info[256];
    uint32_t version;
    wchar_t  title[64];
    uint32_t info_flags;
    GUID     guid;
    uint32_t balloon;
} TrayWire;
static_assert(sizeof(TrayWire) == 964);

typedef struct {
    uint32_t id;      // Our own number, above 0. It is never used again
    unsigned picture; // Another number for another picture; 0 without one
    HWND     window;
    uint32_t uid, callback, version; // How the program wants to hear of clicks
    GUID     guid;                   // All zero without one
    bool     hidden, pinned;
    char     name[TRAY_NAME_CAP]; // The tooltip, or empty
} TrayIcon;

constexpr size_t TRAY_MAX_STRIP = 32;

typedef struct { // Those that a widget shows on the bar
    TrayIcon icons[TRAY_MAX_STRIP];
    size_t   count;
    bool     more; // There are others. An arrow at the end opens the panel with them
} TrayStrip;

typedef struct {
    TrayIcon icons[TRAY_MAX_ICONS];
    size_t   count;
} TrayTable;

typedef struct {
    bool     changed;
    bool     only_picture; // Nothing else that can be seen has changed
    size_t   index;        // Of the icon, or SIZE_MAX if there is none, or none any more
    HICON    icon;         // Its new picture, which belongs to the program, or nullptr
    uint32_t message;      // NIM_ADD and so on
    unsigned before;       // The number of the picture it had
} TrayNews;

// Ignores what is damaged or does not fit. `refused`: Windows did not take it. Then it makes no new icon, because the
// real tray has none.
TrayNews tray_table_take(TrayTable *table, const void *data, size_t size, bool refused);

// Removes the icons of windows that are gone. Returns whether there were any
bool tray_table_prune(TrayTable *table, bool (*alive)(HWND window));

// Volume, network and battery: Windows still announces them, but shows them in another way
bool tray_is_system(const GUID *guid);

typedef enum { TRAY_LEFT, TRAY_RIGHT, TRAY_MIDDLE, TRAY_USE, TRAY_MENU } TrayAction; // The last two are of the keyboard

typedef struct {
    WPARAM wparam;
    LPARAM lparam;
} TrayMessage;

// What to post to the window of the icon, as its `callback`. `twice`: the second click of a double one. `at` is in
// pixels of the screen. Returns how many; 0 if the program never said where clicks go.
size_t tray_messages(const TrayIcon *icon, TrayAction action, bool twice, POINT at, TrayMessage out[TRAY_MAX_MESSAGES]);

// The name that the picture of an icon has where a picture can be shown, such as "tray:7:12"
constexpr size_t TRAY_PICTURE_CAP = 32;
size_t           tray_picture_name(uint32_t id, unsigned picture, char name[TRAY_PICTURE_CAP]); // Returns its length
bool             tray_picture_parse(String name, uint32_t *id, unsigned *picture); // False if it is not such a name

#endif
