# Themes and styles

## Themes

```lua
return { theme = "catppuccin-mocha" }
```

| Theme | Look |
| --- | --- |
| `default` | Dark blue |
| `light` | Light gray |
| `system` | Follows the light or dark mode and the accent color of Windows, as you change them |
| `nord` | [Nord](https://www.nordtheme.com) |
| `catppuccin-latte`, `-frappe`, `-macchiato`, `-mocha` | [Catppuccin](https://catppuccin.com), from light to dark |

`brimc theme nord` tries a theme without changing your file, until Brim ends or `brimc reload`. `brimc theme` lists them all.

What you set in `brim.lua` wins over the theme. If a theme doesn't show, your file probably still sets `background`, `font` or others itself; `brimc theme <name>` tells you which. Remove those lines to let the theme decide.

**Your own theme** is a file such as `%APPDATA%\brim\themes\mine.lua`, in the folder `themes` next to your `brim.lua`:

```lua
return {
  colors = { base = "#4C1D95", accent = "#F0ABFC" },
  background = 90,
  radius = 12,
}
```

It may set `colors`, `height`, `margin`, `padding`, `spacing`, `radius`, `border`, `border_width`, `blur`, `background`, `foreground`, `hover`, `font`, `panel` and `styles`. Everything else comes from the default look. The bar follows it as you save. The [built-in ones](../themes) are good starting points, and a file with the same name replaces one of them.

Every theme has the colors `base`, `surface`, `text`, `muted`, `accent`, `red`, `orange`, `yellow`, `green`, `blue` and `purple`. Use them in `brim.lua` and your widgets suit any theme: `{ type = "cpu", foreground = "accent" }`. Nord also has `nord0` to `nord15`, and Catppuccin has its own names, such as `mauve` and `peach`. In a theme, `windows.dark` and `windows.accent` tell how Windows is set up.

Themes can't start programs or read files, so you can try one from somebody else.

## Colors

A color is `"#RRGGBB"`, `"#AARRGGBB"` with the opacity first, or a name that you gave it in `colors`. A slash and a percentage from 0 to 100 set how opaque any of them is, so `/0` is fully transparent and `/100` leaves it as it is:

```lua
return {
  colors = { surface = "#1E293B", accent = "#7DD3FC" },
  background = "surface/90",
  right = { { type = "cpu", foreground = "accent" } },
}
```

The `background` of the bar and of `panel` may also be just the percentage, from 0 to 100. It then uses the theme's color `base`: `background = 90` is the same as `"base/90"`.

Names work everywhere, also in [your own panels](panels.md#your-own-panels). There can be 64.

## Styles, borders, panels and blur

These work in `brim.lua` and in a theme:

```lua
return {
  blur = true,
  background = 60,
  border = "muted/40",                                   -- a frame around the bar
  panel = { accent = "accent", radius = 8 },
  styles = {
    all = { radius = 6 },                                -- every widget
    cpu = { background = "surface", border = "accent" }, -- every widget of this type
  },
}
```

- **`styles`** takes `foreground`, `alert`, `icon_font`, `background`, `border`, `border_width`, `padding`, `radius` and `max_width`. A type wins over `all`, and what a widget sets itself wins over both.
- **`panel`** takes `background`, `foreground`, `hover`, `accent`, `border`, `border_width` and `radius` (0 to 40). Colors you leave out follow from the bar.
- **`font`** takes `family`, `size` (6 to 100) and `icons`, the font for icons. `family` is the name that Windows shows for the font, such as `"Maple Mono NF"`, without a weight such as "Medium". If there is no such font, the bar says so for a moment and uses another one.
- **`blur`** blurs what is behind the bar and its panels. You only see it through a partly transparent `background`, whose percentage goes from 0 (only the blur) to 100 (hides it). Windows adds a dark or light tint of its own to the blur, so even `background = 0` is not fully clear; for that, set `blur = false` as well. It needs Windows 11 22H2 or later, and "Transparency effects" has to be on in Windows' settings. Windows does the blurring and offers three corner sizes, so a `radius` becomes 0, 4 or 8, and it adds a shadow to round corners.
