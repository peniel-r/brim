#ifndef BRIM_PROFILE_H
#define BRIM_PROFILE_H

#include "app/state.h"

// Without `use_file` it gets the built-in configuration. On failure nothing is left to free.
bool     profile_load(Profile *profile, bool use_file, char *error, size_t cap);
void     profile_free(Profile *profile);
void     profile_free_texts(Profile *profile); // Before the renderer goes, or the font changes
void     profile_end_fade(Profile *profile);
uint64_t profile_stamp(void); // Differs after the configuration or a theme was changed

#endif
