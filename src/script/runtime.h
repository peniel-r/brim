#ifndef BRIM_RUNTIME_H
#define BRIM_RUNTIME_H

#include "script/script.h"
#include "script/settings.h"

#include <windows.h>

// What a script can do besides returning a configuration: modules, widget types and panels of its own, timers,
// events, services, and waiting for programs and websites. docs/modules.md describes it for users.

typedef struct {
    HWND                  window; // Gets `message` when runtime_wake has something to do. nullptr: never
    UINT                  message;
    UINT_PTR              timer;   // Of `window`, for runtime_tick
    const wchar_t        *modules; // The folder for `require`, or nullptr
    const wchar_t        *themes;  // For brim.settings, like the next two; or nullptr
    const SettingsWidget *widgets;
    size_t                widget_count;
    bool                  check; // Only reads the configuration: starts no programs and asks no websites
} RuntimeHost;

typedef struct Runtime Runtime;

// Adds the functions to the table `brim` of a script that has just been opened. nullptr on failure.
Runtime *runtime_open(Script *script, const RuntimeHost *host);
// After the script, which may call them until its end. Accepts nullptr. Ends what it still waits for.
void runtime_close(Runtime *runtime);

// Runs a module as `require` does, before config_load. Its panel counts unless the configuration has one of that name.
bool runtime_require(Runtime *runtime, const char *name, char *error, size_t cap);

void runtime_start(Runtime *runtime); // Once the configuration is in use: its timers run from now on

// Calls the functions that are due. The first mistake goes to `error`, the others to the log.
void runtime_tick(Runtime *runtime, char *error, size_t cap);
// The same for a message, with its wParam; ignores those for an older runtime.
void runtime_wake(Runtime *runtime, WPARAM wparam, char *error, size_t cap);

// What brim.refresh has asked for since runtime_refreshed
bool runtime_wants_refresh(const Runtime *runtime);
bool runtime_refreshes(const Runtime *runtime, String name);
void runtime_refreshed(Runtime *runtime);

// Whether brim.settings.set was called since runtime_saved, and for the theme. The app saves and reloads, because Lua
// is still running then.
bool runtime_wants_save(const Runtime *runtime);
bool runtime_wants_theme(const Runtime *runtime);
void runtime_saved(Runtime *runtime);

#endif
