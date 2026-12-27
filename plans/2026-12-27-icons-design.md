# Icons in themes: design

Approved in conversation on 2026-12-27. Points marked **(call)** were decided while building.

## Why

A theme could set an icon font, but the icons in panels were fixed codes of Windows' font, and `font.icons` in `brim.lua` won over the theme. So no theme could change all icons.

## Design

- Themes get `[icons]`: `font`, one entry per icon, and a table per widget type for its statuses. It works in `brim.lua` too.
- What is left out stays Windows' icon in Windows' font. A missing font is reported, and Windows' icons are used.
- `icon = "power"` works by name in `brim.lua`, panels and modules. Codes stay as they are.
- Four built-in themes with the default colors: `fluent`, `noto-emoji`, `noto-color-emoji`, `nerd-font`. Fonts are not bundled.
- **(call)** Icons with a `font` replace inherited ones as a whole; without one they add to them.
- **(call)** Noto Color Emoji can be drawn. Its check mark is dark gray, so that theme keeps the one of Windows.

## Files instead of a font

Asked for later the same day: a theme with the Oxygen icons, which are SVG files. Decided while building:

- `files = "oxygen"` beside `font`; values are then names of files. Not `folder`, because an icon has that name.
- The files are beside the program (300 KB, LGPL), not in it.
- They are never stretched: each has a drawing for 22 and one for 32 pixels. Oxygen has none for 32 of the battery, the weather and `network-limited`; there the smaller one is used, with thicker lines.

## Considered

- The old settings only: no new code, but panels would keep Windows' icons, and buttons of the user could show the wrong symbol in the new font.
- Replacing by code (`E7E8` means "power"): old files would follow the theme too, but a code that the user chose on purpose would change.
