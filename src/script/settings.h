#ifndef BRIM_SETTINGS_H
#define BRIM_SETTINGS_H

#include "script/script.h"

// What the user has changed in a panel: settings.toml. It is one more layer above brim.lua, and only Brim writes it.
// Each entry remembers what brim.lua said then; once that changes, the entry is dropped, so the file that the user
// edits counts again. Widgets of brim.lua appear only as an arrangement of their names, because they may contain
// functions; those that a panel added are tables with their settings.

constexpr size_t SETTINGS_MAX_BYTES = 256 * 1024;

typedef struct {
    char *name;
    bool  has_panel;
    bool  needs_more; // Settings of its own, or it shows nothing useful
} SettingsWidget;

typedef struct {
    const wchar_t        *themes; // The folder with the user's themes, or nullptr
    const SettingsWidget *widgets;
    size_t                widget_count;
    // Before brim.settings.set changes anything. Reports with luaL_error if that is not possible now
    void (*changing)(lua_State *L, void *context, const char *key);
    void *context;
} SettingsHost;

// These run inside a protected call.
// Adds brim.settings to the table on top of the stack. The host must live as long as the script.
void settings_add(lua_State *L, const SettingsHost *host);
// Pushes a table like that of brim.lua with what still counts. The arguments are places on the stack: the defaults,
// the user's configuration and the content of settings.toml. Returns whether something was dropped.
bool settings_layer(lua_State *L, int defaults, int own, int saved);
// Remembers for brim.settings.get what counts without settings.toml, from the layers `first` to `last`
void settings_note(lua_State *L, int first, int last);

// What settings.toml has to contain, with the latest changes; empty if there is nothing to save
bool settings_text(Script *script, Arena *arena, String *text, char *error, size_t cap);
void settings_revert(Script *script); // Forgets the changes since the configuration was loaded

#endif
