#ifndef BRIM_APP_H
#define BRIM_APP_H

#include <stddef.h>

#define BRIM_VERSION "0.5.0"

// Shows the bar until it is told to quit. `config_path` may not exist; `is_default` says that nobody
// chose it. Returns the exit code.
int app_run(const wchar_t *config_path, bool is_default);

#endif
