# Configuration

Brim reads `%APPDATA%\brim\brim.lua`, or the file given with `--config`. Without one it uses the defaults, which are [`examples/brim.lua`](../examples/brim.lua). The release zip has the same file as `brim.lua`. It lists every option; anything you leave out keeps its default or comes from the [theme](themes.md). Brim follows the file: save it and the bar changes. Mistakes and unknown settings are shown on the bar for ten seconds, or until you click it.

```lua
return {
  height = 36,
  background = "#CC101418",
  center = { { type = "clock", format = "%H:%M:%S" } },
  right = {
    { type = "volume", icon = "\u{E767}" },
    { type = "cpu", background = "#334155", on_click = function() brim.run("taskmgr.exe") end },
    { type = "lua", interval = 60, update = function() return os.date("Day %j") end },
  },
}
```

- [Widgets](widgets.md): every type and its settings
- [Themes and styles](themes.md): colors, themes, borders, fonts and backdrops
- [Panels](panels.md): the built-in ones and your own
- [Modules](modules.md): widgets of your own in files of their own, timers, programs and websites

## Settings without a file

A right click on a free part of the bar opens a panel for the theme, icons, text color, position, backdrop, opacity, hiding and the widgets on each side. `brimc panel settings` does the same, and so does a widget with `panel = "settings"`. Changes apply at once.

- **Where they go:** into `settings.toml` next to your `brim.lua`. Brim never writes `brim.lua`.
- **What wins:** what you changed in the panel, until you change the same setting in `brim.lua`. Then that counts again, and Brim removes the entry from `settings.toml`. "Undo all changes" or deleting `settings.toml` brings everything back.
- **Widgets:** the panel moves, removes and brings back the widgets of your `brim.lua`, with their settings, and adds new ones. For `weather`, `button` and `text` it asks for what they need. Only widgets with functions, such as `lua` ones, have to be added in `brim.lua`. If you add, remove or rename widgets there, its arrangement counts again; other settings of a widget can change without that.

If `settings.toml` has a mistake, the bar says so and goes on without it.

## Position, margins and hiding

```lua
return {
  position = "bottom",  -- "top" unless you set it
  margin = { left = 8, top = 0, right = 8, bottom = 8 },
  auto_hide = true,
}
```

`margin` is the space around the bar, in pixels at 100% scaling. Sides you leave out are 0, and a single number such as `margin = 8` sets all four. `top`, `bottom` and the single number go up to 100, `left` and `right` up to 500, so a short bar in the middle of a wide screen is possible. If less than 400 pixels would be left for the bar, `left` and `right` are ignored on that monitor. Maximized windows leave room for the margins as well. `padding` is the space inside the bar, between its ends and the first and last widget, 0 to 100. `radius` rounds the corners of the bar, 0 to 100; half the `height` makes the ends round.

With `auto_hide`, the bar slides away shortly after the pointer has left it and returns when the pointer touches that edge of the screen, even if there is a margin. It reserves no space then. It stays while a panel or a message is open, and doesn't appear over full-screen programs. Without `auto_hide`, the bar goes under them as well. The slide follows "Animation effects" in Windows' settings.

### The taskbar of Windows

```lua
return { taskbar = "hidden" }  -- "show" unless you set it
```

"auto_hide" turns on Windows' own setting "Automatically hide the taskbar" while Brim runs, so the taskbar reserves no space and appears when the pointer touches its edge. "hidden" does that and also keeps it from appearing at all, on every monitor, which Windows does not support itself: Brim hides it again whenever Explorer shows it. Your own setting comes back when Brim ends or when you change 	askbar to "show". If Brim is killed, the next start restores it.

## Pictures

Widgets and items of [your own panels](panels.md#your-own-panels) can show an `image` instead of an icon:

```lua
{ type = "button", image = "images\\logo.svg", image_size = 20, panel = "power" },
{ type = "media", image = "media:cover", image_size = 24, image_radius = 4 },
```

- **Where:** a path starts at the folder of your `brim.lua`, unless it is a whole one such as `"C:\\pictures\\cat.jpg"`. `"media:cover"` is the cover of what is playing, for the widget `media`; modules use [`brim.media.cover()`](modules.md#services).
- **Formats:** SVG, PNG, JPEG, GIF (without animation), BMP, ICO, TIFF, and others that Windows can open, such as WebP. Up to 32 MB, or 1 MB for SVG.
- **Size:** a picture keeps its proportions within its square, and small ones are made larger.
- **Colors of an SVG:** `currentColor` is the text color of the widget, so icons that use it follow your theme. Icons without any color are black.
- **Not in an SVG:** text, `<style>` and filters. Direct2D, which draws them, leaves these out.
- **Refused:** an SVG that would take long to draw, as with thousands of groups that use each other, or a dashed line without an end. `brimc log` says that it cannot be read.

Pictures are loaded in the background. If a file cannot be shown, its place stays empty and `brimc log` says why. Save `brim.lua` to load a changed picture again. The first picture costs 2 to 3 MB of memory. Themes cannot set an `image`. The only files they make Brim open are [icons](themes.md#icons-from-files) in its own folders.

## Names that stay

From version 0.9.1 on, an update does not rename or remove what your files refer to:

- settings in `brim.lua` and in themes, and the values they accept by name, such as `backdrop = "glass"`
- widget types, the fields for `format`, and the statuses for `icons` and `styles`
- the names of [icons](themes.md#icons)
- the built-in themes and panels, and the [colors that every theme has](themes.md#themes)

New ones may come, and what a default looks like may change. The functions of `brim`, such as `brim.exec`, and what modules and [panels of your own](panels.md) are made of are not part of this promise yet.

## Memory and time

The first color emoji on the bar costs about 7.5 MB of memory, because Windows loads its emoji font. Icons from the icon font don't. Those from files, as in the theme `oxygen`, are [pictures](#pictures) and cost as much.

Lua functions run on the bar's own thread, so they must not wait for anything; use [`brim.exec` and `brim.fetch`](modules.md#programs-and-websites) for that. Loading the file and its modules may take half a second and each function 50 ms; one that takes longer is stopped with a message.

The file has all of Lua's libraries, except what would harm the bar or hold it up: `os.exit`, `os.execute`, `io.popen`, `debug.sethook` and loading DLLs.
