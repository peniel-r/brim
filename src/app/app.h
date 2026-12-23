#ifndef BRIM_APP_H
#define BRIM_APP_H

#include <stddef.h>

#define BRIM_VERSION "0.2.0"

// Shows the bar until it is told to quit. `config_path` may not exist. Returns the exit code.
int app_run(const wchar_t *config_path);

#endif
