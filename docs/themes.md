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
| `fluent`, `noto-emoji`, `noto-color-emoji`, `nerd-font`, `oxygen` | Dark blue like `default`, with other [icons](#icons) |

`brimc theme nord` tries a theme without changing your file, until Brim ends or `brimc reload`. `brimc theme` lists them all.

What you set in `brim.lua` wins over the theme. If a theme doesn't show, your file probably still sets `background`, `font` or others itself; `brimc theme <name>` tells you which. Remove those lines to let the theme decide.

Every theme has the colors `base`, `surface`, `text`, `muted`, `accent`, `red`, `orange`, `yellow`, `green`, `blue` and `purple`. Use them in `brim.lua` and your widgets suit any theme: `{ type = "cpu", foreground = "accent" }`. Nord also has `nord0` to `nord15`, and Catppuccin has its own names, such as `mauve` and `peach`.

## More themes

![The thirteen themes](images/themes.png)

These are in [`examples/themes`](../examples/themes), also in the release zip. Copy the ones you like into `%APPDATA%\brim\themes`, and they are in the settings panel and in `brimc theme`.

| Theme | Look | Uses |
| --- | --- | --- |
| `aurora` | Night sky, frosted | `"glass"`, margins, round corners |
| `capsules` | Only widgets, no bar | A transparent background, a look for light and dark |
| `confetti` | A color for each kind of widget | `styles` for types |
| `dock` | Short, at the bottom, mostly icons | `position`, wide margins, telltales |
| `ember` | Dark and warm | A border, another font |
| `frost` | Ice, light or dark as Windows is | `"acrylic"`, `[dark.colors]` |
| `graphite` | Gray; color is a warning | A look per status |
| `grove` | Forest green | A background behind the clock |
| `lagoon` | Blue-green, blurred | `"acrylic"` |
| `neon` | Glowing frames | A border for each widget, a higher bar |
| `parchment` | Ink on paper | A serif font, square corners |
| `phosphor` | An old terminal | A font of the console |
| `sakura` | Light pink | Round shapes |

## Your own theme

A theme is a [TOML](https://toml.io) file such as `%APPDATA%\brim\themes\mine.toml`, in the folder `themes` next to your `brim.lua`, which then has `theme = "mine"`:

```toml
inherits   = "nord"        # start from another theme; without this, from the default look
backdrop   = "glass"
background = 40
radius     = 8
margin     = { left = 12, top = 6, right = 12 }

[colors]
accent = "windows_accent"  # the accent color of Windows

[styles.network]
display = "telltale"

[light.colors]             # only while Windows is in light mode; [dark] works the same way
base = "#ECEFF4"
text = "#2E3440"
```

The bar follows it as you save. The settings have the same names as in `brim.lua`. A theme may set `position`, `height`, `margin`, `padding`, `spacing`, `radius`, `border`, `border_width`, `backdrop`, `background`, `foreground`, `hover`, `colors`, `font`, `icons`, `panel` and `styles`.

- **`inherits`** takes everything from another theme, yours or a [built-in one](../themes), and yours only has what differs. A file with the name of a built-in theme replaces it, and may still inherit from it.
- **`[light]` and `[dark]`** may have any of these settings, and win over the rest of the file.
- In TOML, settings without a heading come first. What follows a heading such as `[colors]` belongs to it.

Themes are only data, so you can try one from somebody else.

**Themes from before 0.6** were Lua files, which Brim no longer reads. To convert one:

1. Rename `mine.lua` to `mine.toml`, and remove `return {` and the last `}`.
2. Remove the comma at the end of each line, and write `#` instead of `--` before comments.
3. Move `colors = { … }` to the end as `[colors]`, with one color per line. Do the same with `styles`, as `[styles.cpu]`.
4. Write `backdrop = "acrylic"` instead of `blur = true`, which no longer works.
5. Replace `windows.accent` by `"windows_accent"`, and what depended on `windows.dark` by `[light]` and `[dark]`.

## Icons

A theme can replace every icon that Brim uses itself, on the bar and in panels:

```toml
[icons]
font     = "Symbols Nerd Font"
power    = "\U000F0425"
settings = "\U000F0493"

[icons.volume]             # the statuses of a widget
muted = "\U000F0581"
```

An icon that is not in the list stays the one of Windows, in the font of Windows. If there is no such `font`, the bar says so for a moment and uses the icons of Windows. Without `font`, the codes are those of the icon font of Windows. In TOML, a code with four digits is `"\uE767"` and a longer one `"\U000F0425"`, with eight.

| Built-in theme | Font |
| --- | --- |
| `fluent` | Segoe Fluent Icons, which Windows 11 has. Windows 10 has Segoe MDL2 Assets, which Brim uses there |
| `noto-emoji` | [Noto Emoji](https://fonts.google.com/noto/specimen/Noto+Emoji), in the color of the text |
| `noto-color-emoji` | [Noto Color Emoji](https://fonts.google.com/noto/specimen/Noto+Color+Emoji). Its icons keep their colors, also when a widget warns. Not tested on Windows 10, which may show nothing in their place: install the font from the link there |
| `nerd-font` | "Symbols Nerd Font" from [Nerd Fonts](https://www.nerdfonts.com/font-downloads) |
| `oxygen` | None: [files](#icons-from-files) with the icons of KDE's [Oxygen](https://invent.kde.org/frameworks/oxygen-icons), which come with Brim. The calculator is the one of Windows |

[Brim brings these fonts](#fonts), so there is nothing to install. To use their icons with other colors, let your theme inherit one of them and set `[colors]`. No emoji shows an arrow, the power button or a layout of WMStack, so those stay icons of Windows.

**By name.** Use the same names as an `icon` in `brim.lua`, in [panels](panels.md#your-own-panels) and in [modules](modules.md), and it follows the theme: `{ type = "button", icon = "power", panel = "power" }`. An icon given as a code, such as `"\u{E7E8}"`, stays as it is.

- `up`, `down`, `left`, `right`, `check`, `close`, `undo`, `refresh`, `delete`, `edit`, `search`, `error`, `download`, `list`
- `calendar`, `clock`, `palette`, `globe`, `computer`, `folder`, `terminal`, `calculator`, `tasks`, `settings`
- `power`, `lock`, `sleep`, `sign_out`, `restart`
- `speaker`, `play`, `pause`, `stop`, `previous`, `next`
- those of the [statuses](widgets.md#telltales-more-text-and-clicks) of `battery`, `cpu`, `media`, `memory`, `network`, `notifications`, `volume`, `weather` and `wmstack`, with a dot: `volume.muted`

**In `brim.lua`**, and as "Icons" in the settings panel, you can take only the icons of a theme and keep the look of another:

```lua
return {
  theme = "nord",
  icons = "oxygen",   -- or any theme with icons, also your own; "theme" is what you get without this
}
```

Or list them as in a theme, which adds to its icons: `icons = { power = "\u{E7E8}" }`. With a `font` or `files` of its own it replaces the icons of the theme, because the codes of one font mean something else in another. The same goes for a theme that inherits. What a widget or a style sets with `icon` or `icons` wins.

A `font` in the `icons` of your `brim.lua` is also the one for icons that you give as codes. Before there was `icons`, that was `font.icons`, which still works and wins for codes.

### Icons from files

Instead of a `font`, a theme can name a folder with `files`. Its icons are then the names of SVG files, without `.svg`:

```toml
panel = { accent = "accent" }

[icons]
files = "mine"
power = "system-shutdown"
```

- **Where:** `icons\mine\22\system-shutdown.svg` next to your `brim.lua`, or next to `brim.exe`, where `icons\oxygen` is. To change icons of Oxygen, copy its whole folder next to your `brim.lua`; that one wins.
- **Sizes:** files in the folder `22` are 22 by 22, with a margin of 3 around the drawing. A folder `32`, with the same names and also a margin of 3, is optional and looks sharper from 150% scaling on. An icon keeps its size in whole pixels, so that thin lines stay sharp.
- **Colors:** `currentColor` is the color of the text and `#3daee9` the `accent` of `panel`. Other colors stay. An icon has only the color of the text when that is not the usual one, such as for a warning, when `panel` has no `accent`, and in a contrast theme.
- **Names** are only names: with a path in them, the theme is refused. What else an SVG may contain is under [pictures](configuration.md#pictures).

If the folder is missing, the bar says so for a moment and uses the icons of Windows. Save `brim.lua` after changing a file.

## Fonts

`font` in a theme or in `brim.lua` can name any font family that is installed. These also work without installing them, because they are in the folder `fonts` next to `brim.exe`:

- `"Inter"` and `"Inter Display"`, for text: `font = { family = "Inter", size = 13 }`
- `"Noto Emoji"`, `"Noto Color Emoji"` and `"Symbols Nerd Font"`, for icons

Only Brim sees them, and only in the regular weight. If you have installed one of them yourself, Brim uses yours. You may delete the folder; then these fonts have to be installed.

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

**Dark or light text.** `foreground` is the color of the text and icons on the bar. Usually it is the color `text` of the theme, but on a transparent bar the wallpaper may need another one:

```lua
return {
  background = 0,
  foreground = "#1A1A1A",             -- dark, for a bright wallpaper; "#FFFFFF" is light
  panel = { foreground = "text" },    -- panels are not transparent, so they keep the text of the theme
}
```

"Text and icons" in the settings panel does both. Icons with colors of their own keep them. To change the background too, choose a dark or light theme instead.

`"windows_accent"` is always there: the accent color of Windows. Names work everywhere, also in [your own panels](panels.md#your-own-panels). There can be 64.

## Styles, borders, panels and backdrops

These work in `brim.lua`, as here, and in a theme:

```lua
return {
  backdrop = "acrylic",
  background = 60,
  border = "muted/40",                                   -- a frame around the bar
  panel = { accent = "accent", radius = 8 },
  styles = {
    all = { radius = 6 },                                -- every widget
    cpu = {                                              -- every widget of this type
      background = "surface",
      high = { background = "red/30" },                  -- while that is its status
    },
  },
}
```

- **`styles`** takes `foreground`, `alert`, `display`, `icon`, `icons`, `icon_font`, `background`, `border`, `border_width`, `padding`, `radius` and `max_width`. A type wins over `all`, and what a widget sets itself wins over both. A `display` that a type can't do is ignored.
- **A look per status** is a table in a style with the name of a [status](widgets.md#telltales-more-text-and-clicks), such as `high` or `offline`. It takes `foreground`, `background` and `border`, which win over all others while the widget has that status, whatever its `display` is. In TOML: `[styles.cpu.high]`.
- **`panel`** takes `background`, `foreground`, `hover`, `border`, `border_width`, `radius` (0 to 40) and the colors of its [controls](panels.md#controls): `accent` for what is on, `control` behind inputs and choices, and `focus` around what the keyboard has selected. Colors you leave out follow from the bar.
- **`font`** takes `family` and `size` (6 to 100). [Icons](#icons) have a setting of their own. `family` is the name that Windows shows for the font, such as `"Maple Mono NF"`, without a weight such as "Medium". [Some come with Brim](#fonts). If there is no such font, the bar says so for a moment and uses another one.
- **`backdrop`** is what shows through the bar and its panels. You only see it with a partly transparent `background`, whose percentage goes from 0 (only the backdrop) to 100 (hides it).

| `backdrop` | Look |
| --- | --- |
| `"none"` | What is behind the bar, unchanged |
| `"acrylic"` | Blurred, with a dark or light tint from Windows. |
| `"glass"` | Blurred without a tint. Windows has no official way to do this; where it doesn't work you get `"acrylic"` |
| `"mica"`, `"mica_alt"` | Not what is behind the bar, but the colors of your wallpaper; `mica_alt` is stronger |

Backdrops need Windows 11 22H2 or later, and "Transparency effects" has to be on in Windows' settings. Windows draws them and offers three corner sizes, so a `radius` becomes 0, 4 or 8, and it adds a shadow to round corners.
