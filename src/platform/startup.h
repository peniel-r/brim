#ifndef BRIM_STARTUP_H
#define BRIM_STARTUP_H

#include <stddef.h>

// Programs that Windows starts when the user signs in

typedef enum {
    STARTUP_OFF, // Also if `name` starts something else
    STARTUP_ON,
    STARTUP_BLOCKED, // Turned off by the user in Windows' settings or the Task Manager
} StartupState;

constexpr size_t STARTUP_COMMAND_CAP = 261; // Windows ignores longer ones

StartupState startup_get(const wchar_t *name, const wchar_t *command);
bool         startup_set(const wchar_t *name, const wchar_t *command); // nullptr: do not start it any more

// Writes the command that starts this program, with `--config` unless `config_path` is nullptr.
// False if it is too long.
bool startup_command(const wchar_t *config_path, wchar_t command[static STARTUP_COMMAND_CAP]);

#endif
