#ifndef BRIM_APP_H
#define BRIM_APP_H

#include <stddef.h>

#define BRIM_VERSION "0.10.0"

// Shows the bar until it is told to quit. `config_path` may not exist; `is_default` says that nobody
// chose it. Returns the exit code.
int app_run(const wchar_t *config_path, bool is_default);

// Reads the configuration again, or the built-in one without `use_file`. If it has a mistake, writes a message to
// `error` and keeps the current one.
bool app_reload(bool use_file, char *error, size_t cap);

// Tries the file for both modes of Windows, light and dark, and changes nothing. On a mistake, and for unknown settings
// and fonts, writes a message. False only for a mistake.
bool app_check(char *message, size_t cap);

#endif
