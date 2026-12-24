#include "platform/motion.h"

#include <windows.h>

bool motion_enabled(void) {
    BOOL enabled = TRUE;
    SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &enabled, 0);
    return enabled;
}
