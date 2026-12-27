#ifndef BRIM_PICTURES_H
#define BRIM_PICTURES_H

#include "base/text.h"
#include "render/render.h"

// The pictures of the bar and its panels. Each is loaded in the background when it is drawn for the first time in a
// size, and kept while there is room. A name is a file, where a relative one starts at the folder of the
// configuration, a cover, see platform/media.h, or an icon of the tray, see tray_picture_name.

// Draws the picture into the middle of the rectangle, or nothing while it is not there. `color` stands for
// `currentColor` in an SVG.
void pictures_draw(Surface *surface, String name, float x, float y, float width, float height, float radius,
                   uint32_t color);

void pictures_arrived(void); // For WM_BRIM_PICTURE. Draws everything again if there is a new one
void pictures_check(void);   // Files may have changed: looks at them again when they are drawn the next time
void pictures_clear(void);   // Before the renderer is destroyed

bool pictures_exist(String name); // Only for messages, as it may take a moment. True where that is not known

#endif
