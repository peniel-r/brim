#ifndef BRIM_PICTURES_H
#define BRIM_PICTURES_H

#include "app/style.h"
#include "script/icons.h"

// The pictures of the bar and its panels. Each is loaded in the background when it is drawn for the first time in a
// size, and kept while there is room. A name is a file, where a relative one starts at the folder of the
// configuration, a cover, see platform/media.h, or an icon of the tray, see tray_picture_name.

// Draws the picture into the middle of the rectangle, or nothing while it is not there. `color` stands for
// `currentColor` in an SVG.
void pictures_draw(Surface *surface, String name, float x, float y, float width, float height, float radius,
                   uint32_t color);

// Gives a text room for an icon that is a file, and draws a text with it, which is the same as surface_text for others.
// The second color of the icon is the accent of the style, unless `color` is not the usual one, such as for a warning.
void pictures_make_room(Text *text, const Icon *icon, float font_size);
void pictures_text(Surface *surface, const Style *style, const Text *text, float x, float y, float height,
                   uint32_t color);

void pictures_arrived(void); // For WM_BRIM_PICTURE. Draws everything again if there is a new one
void pictures_check(void);   // Files may have changed: looks at them again when they are drawn the next time
void pictures_clear(void);   // Before the renderer is destroyed

bool pictures_exist(String name); // Only for messages, as it may take a moment. True where that is not known

#endif
