#ifndef BRIM_ICONS_H
#define BRIM_ICONS_H

#include "script/table.h"

// The icons that Brim uses itself, by name. Panels and widgets hand names around until they are drawn, so a theme can
// replace each one with `icons`. Names are never renamed or removed, because themes and configurations refer to them.

constexpr size_t ICONS_MAX = 80;

// Those of Windows 11, and of Windows 10. The same codes mean the same in both.
#define ICONS_WINDOWS "Segoe Fluent Icons"
#define ICONS_FALLBACK "Segoe MDL2 Assets"

typedef struct {
    String font;              // Of `glyphs`; empty: the one of the bar
    String glyphs[ICONS_MAX]; // By the index of the name. Empty: that of Windows
    String windows;           // The font for those
} IconSet;

typedef struct {
    String text, font; // An empty font is the one of the bar
} Icon;

// Reads `icons` from a layer of the configuration on top of the last one. A set with a font of its own starts afresh,
// because codes for one font mean something else in another.
void icons_read(Table *in, IconSet *set);
void icons_choose(IconSet *set, String bar_font); // After the last layer: sets `windows`
bool icons_need_font(const IconSet *set);         // Whether `font` is one that Windows may not have

// `icon` is a name from the list, or characters of `font`
Icon   icons_find(const IconSet *set, String icon, String font);
String icons_name(size_t index); // Empty after the last one, for tests

#endif
