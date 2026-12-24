#ifndef BRIM_LOOK_H
#define BRIM_LOOK_H

#include <stdint.h>

// How the user has set up the colors of Windows
typedef struct {
    bool     dark;   // The taskbar and the Start menu
    uint32_t accent; // 0xAARRGGBB, in the shade that Windows uses for text in this mode
} WindowsLook;

WindowsLook look_get(void);

#endif
