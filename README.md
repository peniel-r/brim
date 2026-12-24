<div align="center">

# Brim

**A tiny native status bar for Windows. C23, scripted in Lua, about 5 MB of RAM.**

![Platform](https://img.shields.io/badge/platform-Windows%2010%20%7C%2011-0078D4)
![Language](https://img.shields.io/badge/language-C23-555)
![Config](https://img.shields.io/badge/config-Lua%205.4-000080)
![Status](https://img.shields.io/badge/status-early%20development-orange)
![License](https://img.shields.io/badge/license-MIT-green)

</div>

> [!WARNING]
> Brim is at an early stage: settings may still change. See the [roadmap](PLAN.md).

## Features

- **Small**: one executable of less than 600 KB with no runtime to install.
- **Light**: draws on the CPU by default, so no GPU driver is loaded, and only when something changed.
- **Programmable**: the configuration is a Lua file, and a widget can be a Lua function.
- **Interactive**: a calendar, a volume slider, a power menu and panels you write in Lua open from the bar, with the mouse or the keyboard. Clicks and the mouse wheel can run your own Lua functions.
- **Themes**: Nord, Catppuccin, one that follows Windows, or your own in one small file, with blur if you like.
- **Safe to change**: a change applies when you save the file. A mistake keeps the bar you have and tells you what is wrong.
- **Scriptable**: other programs can control and query it through a named pipe.
- **Multi-monitor**: one sharp bar per monitor at any scaling, each with its own widgets if you like.
- **Accessible**: usable with the keyboard and with screen readers, and it follows the contrast themes of Windows.
- **Out of the way**: at the top or the bottom. Maximized windows leave room for it, or it hides until you need it.

### Measured

The default configuration on one 1920×1080 monitor (`build.ps1 bench`, December 2026):

| | Brim | Budget |
| --- | ---: | ---: |
| Private memory | 5.0 MB | 8 MB |
| Video memory | none | none |
| Idle CPU, share of one core | below 0.1% | 0.2% |
| Redraw | 0.5 ms | 3 ms |
| Start to first frame | 0.1 s | 0.25 s |

[DESIGN.md](DESIGN.md#performance-goals) explains the goals.

## Getting started

### Download

1. Get `brim-<version>-windows-x86_64.zip` from the [latest release](https://github.com/peniel-r/brim/releases/latest) and extract it anywhere.
2. Optional: copy `brim.lua` from the zip to `%APPDATA%\brim\brim.lua` and edit it.
3. Run `brim.exe`. To close it, run `brimc.exe quit` in the same folder.

To start it whenever you sign in, run `brimc.exe startup on` while it is open. Do that again if you move the folder.

Brim is not signed, so Windows may warn you the first time. The `.sha256` file next to the zip lets you check the download.

### Build from source

You need Windows 10 or 11, PowerShell 7, [Zig 0.17.1](https://ziglang.org/download/) and [Ninja](https://ninja-build.org), both on `PATH`.

```powershell
./run.ps1             # build and start the bar
./build.ps1 -Install  # or install it
```

`-Install` copies Brim to `%LOCALAPPDATA%\Programs\brim`, adds that folder to your user `PATH` and creates a Start menu shortcut. If you have no configuration yet, it also creates `%APPDATA%\brim\brim.lua`; an existing one is never changed. Run it again to update; a Brim running from there is restarted. Choose another folder with `-InstallDir`, and skip the other steps with `-NoPath` and `-NoShortcut`.

To start Brim whenever you sign in: `brimc startup on`. To stop an installed bar: `brimc quit`. `run.ps1` prints the command for the one it started.

## Configuration

Brim reads `%APPDATA%\brim\brim.lua`, or the file given with `--config`. Without one it uses the defaults, which are [`examples/brim.lua`](examples/brim.lua). The release zip has the same file as `brim.lua`. It lists every option; anything you leave out keeps its default or comes from the [theme](#themes). Brim follows the file: save it and the bar changes. Mistakes and unknown settings are shown on the bar for ten seconds, or until you click it.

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

| Widget | Shows | Fields for `format` |
| --- | --- | --- |
| `clock` | Date and time | [`strftime` codes](https://en.cppreference.com/w/c/chrono/strftime) |
| `cpu` | Processor use | `{percent}` |
| `memory` | Memory in use | `{percent}`, `{used}` and `{total}` in GB |
| `battery` | Charge. Hidden without a battery | `{percent}`, `{state}`, `{time}` left |
| `volume` | Volume of the default output. Click to mute, scroll to change it | `{level}` (the percentage or "muted"), `{percent}` |
| `network` | The connection that leads to the internet, or "offline" | `{name}`, `{down}` and `{up}` speed |
| `weather` | The weather at a place, every 15 minutes; see [below](#weather) | `{temperature}`, `{feels}`, `{high}` and `{low}` of today, `{condition}`, `{rain}` (its probability today), `{humidity}`, `{wind}`, `{place}` |
| `title` | The active window. Empty on the desktop | `{title}`, `{app}` |
| `keyboard` | Layout of the active window. Click for the next one | `{code}` such as EN, `{name}` |
| `media` | What is playing, as in Windows' own media controls. Click to play or pause; right-click for the next, middle-click for the previous one | `{title}`, `{artist}`, `{state}` |
| `notifications` | How many wait in Windows' notification center. Click to open it. Hidden without any | `{count}` |
| `wmstack` | Layout, zones and windows of [WMStack](https://github.com/peniel-r/WMStack), as they change. Hidden while WMStack is not running | See [below](#wmstack-zones) |
| `button` | Only its `icon` and `format`, for `on_click` or a panel | |
| `text` | What another program sends; see [below](#widgets-from-other-programs) | |
| `lua` | Whatever your function returns | |

Volume, network, title, media, notification and WMStack changes show at once; the others are read at an interval. If `notifications` stays hidden, allow access under Privacy & security > Notifications in Windows' settings. Brim reads only their number.

Texts that change because something happened, such as a title or a song, fade into the new one. A text that changes again within two seconds just changes. Panels fade too. All of this follows "Animation effects" in Windows' settings.

`cpu`, `memory`, `battery`, `volume`, `network` speeds and `notifications` keep the width of their widest value, such as 100%, so changing values do not move the widgets beside them.

### Style and mouse

Every widget takes these settings too:

| Setting | Meaning |
| --- | --- |
| `display` | `"telltale"` or `"extended"`; see [below](#telltales-more-text-and-clicks) |
| `clickable` | `true` lets a click open the [panel](#panels) that belongs to the widget |
| `icons`, `icon_font`, `alert` | Icons for each status, their font, and the color of a warning |
| `interval` | Seconds between updates, 0.1 or more |
| `monitor` | Show the widget only on the `"primary"` monitor, on the `"secondary"` ones, or on one by its number in Windows' name for it: `2` is `\\.\DISPLAY2` |
| `name` | How other programs refer to the widget. Without spaces |
| `icon` | Characters of the icon font, such as `"\u{E767}"`. Microsoft lists [the codes](https://learn.microsoft.com/windows/apps/design/style/segoe-fluent-icons-font) |
| `label` | What a [screen reader](#keyboard-screen-readers-and-contrast) says before the text. With an icon, most types have one of their own, such as "Volume" |
| `foreground`, `background` | [Colors](#colors) |
| `border`, `border_width` | The color of a frame, and its thickness from 0.5 to 10 |
| `padding`, `radius` | Space beside the text, 0 to 50, and the rounding of the corners |
| `max_width` | Longer text is shortened and ends in "…". 400 unless you set it |
| `panel` | What a left click opens; see [below](#panels) |
| `on_click` | `function(button)`, with `"left"`, `"right"` or `"middle"` |
| `on_scroll` | `function(steps)`, above 0 for up |

A widget that reacts to the mouse is highlighted under the pointer, in the color `hover`. Your functions replace what `volume`, `keyboard` and `media` do by themselves. `brim.run(target, arguments)` opens a program, file or address without making the bar wait:

```lua
{ type = "clock", on_click = function() brim.run("ms-settings:dateandtime") end }
```

### Telltales, more text and clicks

```lua
right = {
  { type = "network", display = "telltale", clickable = true },  -- only an icon, which shows the status
  { type = "volume",  display = "extended", clickable = true },  -- the icon and more text
  { type = "memory",  display = "extended", clickable = true },  -- a click shows a graph
},
```

- **`"telltale"`** shows only an icon, which changes with the status, like the lights in a car.
- **`"extended"`** shows that icon and more text. `format` replaces the text.
- **`clickable`** works with both, and without them. It opens a panel; `panel` chooses another one. A left click then no longer does what the widget does by itself, such as muting, and `on_click` gets only the other buttons.

| Widget | Statuses for `icons` | Extended text | `clickable` opens |
| --- | --- | --- | --- |
| `network` | `wifi`, `wifi_limited`\*, `ethernet`, `ethernet_limited`\*, `other`, `offline`\* | `↓ {down}  ↑ {up}` | `network` |
| `volume` | `muted`, `low`, `medium` (from 34%), `high` (from 67%) | `{level}` | `volume` |
| `battery` | `empty`\* (to 10%), `low`\* (to 20%), `half` (to 60%), `high` (to 90%), `full`, `charging` | `{percent}%` | `battery` |
| `cpu` | `normal`, `high`\* (from 90%) | `{percent}%` | `cpu` |
| `memory` | `normal`, `high`\* (from 90%) | `{used} / {total} GB` | `memory` |
| `weather` | `clear_day`, `clear_night`, `partly_day`, `partly_night`, `cloudy`, `fog`, `rain`, `snow`, `thunder`, `unknown` | `{temperature}  {condition}` | `weather` |
| `media` | `playing`, `paused` | as without it | nothing: a click plays or pauses, unless you set a `panel` |
| `notifications` | `waiting` | as without it | the notification center of Windows, unless you set a `panel` |
| `clock` | none | as without it | `calendar` |

A status with \* is a warning: the widget gets the color `alert`, which is the theme's `red` unless you set it. "Limited" means that Windows does not reach the internet through the connection, or only a sign-in page. It needs Windows 10 2004 or later. Types without statuses show their `icon` instead.

The built-in icons are from the icon font of Windows, and replace the `icon` of the widget. Choose your own with `icons`; what you leave out keeps its built-in icon. If they are from another font, such as a [Nerd Font](https://www.nerdfonts.com), name it in `icon_font` and set all of them. Both `icon_font` and `alert` also work in [`styles`](#styles-borders-panels-and-blur):

```lua
{ type = "network", display = "telltale", icon_font = "Symbols Nerd Font",
  icons = { wifi = "\u{F05A9}", wifi_limited = "\u{F16B5}", offline = "\u{F05AA}",
            ethernet = "\u{F0200}", ethernet_limited = "\u{F0200}", other = "\u{F0200}" } },
```

### Colors

A color is `"#RRGGBB"`, `"#AARRGGBB"` with the opacity first, or a name that you gave it in `colors`. A slash and a percentage from 0 to 100 set how opaque any of them is, so `/0` is fully transparent and `/100` leaves it as it is:

```lua
return {
  colors = { surface = "#1E293B", accent = "#7DD3FC" },
  background = "surface/90",
  right = { { type = "cpu", foreground = "accent" } },
}
```

The `background` of the bar and of `panel` may also be just the percentage, from 0 to 100. It then uses the theme's color `base`: `background = 90` is the same as `"base/90"`.

Names work everywhere, also in [your own panels](#your-own-panels). There can be 64.

### Themes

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

It may set `colors`, `height`, `margin`, `padding`, `spacing`, `radius`, `border`, `border_width`, `blur`, `background`, `foreground`, `hover`, `font`, `panel` and `styles`. Everything else comes from the default look. The bar follows it as you save. The [built-in ones](themes) are good starting points, and a file with the same name replaces one of them.

Every theme has the colors `base`, `surface`, `text`, `muted`, `accent`, `red`, `orange`, `yellow`, `green`, `blue` and `purple`. Use them in `brim.lua` and your widgets suit any theme: `{ type = "cpu", foreground = "accent" }`. Nord also has `nord0` to `nord15`, and Catppuccin has its own names, such as `mauve` and `peach`. In a theme, `windows.dark` and `windows.accent` tell how Windows is set up.

Themes can't start programs or read files, so you can try one from somebody else.

### Styles, borders, panels and blur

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

### Position, margins and hiding

```lua
return {
  position = "bottom",  -- "top" unless you set it
  margin = { left = 8, top = 0, right = 8, bottom = 8 },
  auto_hide = true,
}
```

`margin` is the space around the bar, in pixels at 100% scaling. Sides you leave out are 0, and a single number such as `margin = 8` sets all four. `top`, `bottom` and the single number go up to 100, `left` and `right` up to 500, so a short bar in the middle of a wide screen is possible. If less than 400 pixels would be left for the bar, `left` and `right` are ignored on that monitor. Maximized windows leave room for the margins as well. `padding` is the space inside the bar, between its ends and the first and last widget, 0 to 100. `radius` rounds the corners of the bar, 0 to 100; half the `height` makes the ends round.

With `auto_hide`, the bar slides away shortly after the pointer has left it and returns when the pointer touches that edge of the screen, even if there is a margin. It reserves no space then. It stays while a panel or a message is open, and doesn't appear over full-screen programs. The slide follows "Animation effects" in Windows' settings.

### Panels

A panel opens beside its widget. Click elsewhere or press Escape to close it. Tab and the arrow keys select something in it, Enter or the space bar uses it, the left and right arrows move a slider, and Page Up and Page Down do the same as the mouse wheel.

| Panel | Shows |
| --- | --- |
| `calendar` | A month. The arrows or the mouse wheel change it, and a click on its name returns to today |
| `volume` | A slider and a mute button for the default output |
| `cpu` | A graph of the processor use, processes, threads and up time |
| `memory` | A graph of the memory in use, and what is available and committed |
| `network` | The connection, and graphs of its speed in both directions |
| `battery` | Charge, state and time left |
| `weather` | What the `weather` widget knows, and the forecast for three or five days |
| `power` | Lock, sleep, sign out, restart and shut down. The last three need a second click |

```lua
{ type = "clock", panel = "calendar" },
{ type = "button", icon = "\u{E7E8}", panel = "power" },
```

A graph has the last 60 measurements of the widget with the same name, such as two minutes for `cpu` and five for `memory`. Without that widget it starts empty. The panels also have a button for the Task Manager or the right page of Windows' settings.

`brimc panel <name>` opens a panel on the monitor of the active window, or closes it. Bind it to a hotkey to use a panel without the mouse. It works for panels that no widget opens, too.

### Your own panels

Describe a panel with a function that returns its items. It is called when the panel opens and again after each click:

```lua
local dark = false
return {
  right = { { type = "button", icon = "\u{E713}", panel = "tools" } },
  panels = {
    tools = {
      width = 220,
      build = function()
        return {
          gap = 4,
          { text = "Tools", style = "dim" },
          { row = true, gap = 6,
            { width = "grow", text = "Dark", style = dark and "accent" or "normal",
              on_click = function() dark = not dark end },
            { width = "grow", icon = "\u{E8EF}", text = "Calculator",
              on_click = function() brim.run("calc.exe"); return false end },
          },
        }
      end,
    },
  },
}
```

A panel takes `build`, `width` (without it, as wide as its content) and `interval`, the seconds after which it is built again while it is open. An item can have:

| Setting | Meaning |
| --- | --- |
| `text`, `icon` | What it shows. Text wraps at spaces, and `\n` starts a new line |
| `slider` | A number from 0 to 1 instead of a text |
| other items | They are shown below each other, or side by side with `row = true`. `gap` is the space between them |
| `on_click` | A function. If it returns `false`, the panel closes |
| `on_change` | `function(level)`, for a slider |
| `width`, `height` | A number, `"grow"` to take the space that is left, or `"fit"`. An empty item with `width = "grow"` pushes the next ones to the right |
| `align` | `"left"`, `"center"` or `"right"` |
| `padding` | Space around the content, 0 to 50 |
| `style` | `"normal"`, `"dim"` or `"accent"` |
| `foreground`, `background` | [Colors](#colors) |
| `label` | What a screen reader says instead of the text. Give one to sliders and to buttons with only an icon |

Sizes are meant for a font size of 13 and grow with the font. A mistake is shown in the panel.

### Keyboard, screen readers and contrast

`brimc focus` gives the keyboard to the bar on the monitor of the active window. Bind it to a hotkey.

| Key | Effect |
| --- | --- |
| Left, Right, Tab, Home, End | Select a widget |
| Enter, Space | The same as a left click |
| Menu key, Shift+F10 | The same as a right click |
| Up, Down | The same as the mouse wheel |
| Escape, or `brimc focus` again | Return to the window you came from |

Screen readers that use UI Automation, such as Narrator, can read the bar and its panels, press their buttons and move their sliders. Messages on the bar are announced.

While a contrast theme is on in Windows, Brim uses its colors instead of those in your configuration, without transparency, and draws a frame around what is selected.

### Weather

```lua
{ type = "weather", location = "Berlin", display = "extended", clickable = true },
{ type = "weather", latitude = 40.71, longitude = -74.01, units = "imperial" },
{ type = "weather", provider = "wttr.in" },  -- where you are, as far as your IP address tells
```

| `provider` | Place | Forecast |
| --- | --- | --- |
| `"open-meteo"` | Needs a `location`, or `latitude` and `longitude` | Five days |
| `"wttr.in"` | The same, or none: then it uses the place of your IP address | Three days |

[Open-Meteo](https://open-meteo.com) is used unless you set a `provider`. Of the towns with the same name it takes the largest; if that is the wrong one, give the position. `units` is `"metric"` or `"imperial"`. `interval` can be 300 seconds or more. Without an answer, the last one stays for up to three hours.

Neither needs an account. The data of Open-Meteo is under [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/), and its free service is for non-commercial use. Brim asks through the `curl.exe` of Windows 10 1803 or later, and sends the name of the place, or the position rounded to about a kilometer. As with any website, the provider sees your IP address. Without a `weather` widget, Brim sends nothing.
### WMStack zones

In the `wmstack` widget, `{zones}` shows ● for the selected zone, ○ for one with windows and · for an empty one, followed by the number of windows if there are several. Each monitor shows its own layout and zones. `{layout}`, `{title}` and `{mode}` are also available; the last two appear only on the monitor with the selected zone:

```lua
{ type = "wmstack", format = "{layout}  {zones}  {title}" }
```

Click a mark to select that zone. On a monitor other than that of the focused window, this needs [WMStack 0.1.0](https://github.com/peniel-r/WMStack/releases/tag/v0.1.0) or later.

### Widgets from other programs

Any program or script can fill a `text` widget:

```lua
{ type = "text", name = "build", icon = "\u{E9F9}" }
```

```powershell
brimc set build "passed, 12 s"   # an empty text hides the widget
```

The text survives a reload, but not a restart of Brim. `brimc subscribe` runs until Brim closes and prints a line for everything that happens to widgets with a `name`, of any type. It starts with their current texts:

```json
{"ok":true,"event":"subscribed","version":"0.4.0"}
{"ok":true,"event":"text","name":"build","text":"passed, 12 s"}
{"ok":true,"event":"click","name":"build","button":"left"}
{"ok":true,"event":"scroll","name":"build","steps":-1}
{"ok":true,"event":"reload"}
```

Widgets that differ between monitors, such as `wmstack`, add a `monitor`. Up to eight programs can subscribe; one that stops reading is disconnected.

The first color emoji on the bar costs about 7.5 MB of memory, because Windows loads its emoji font. Icons from the icon font don't.

Lua functions run on the bar's own thread and are stopped after 50 ms, so they must not wait for anything.

## Commands

| Command | Effect |
| --- | --- |
| `brimc reload` | Read the configuration again |
| `brimc stats` | Memory, CPU cycles, redraws and more |
| `brimc set <name> <text>` | Change a `text` widget |
| `brimc panel <name>` | Open a panel, or close it |
| `brimc focus` | Use the bar [with the keyboard](#keyboard-screen-readers-and-contrast), or stop that |
| `brimc startup [on\|off]` | Start Brim when you sign in, or say whether it does: `on`, `off`, or `blocked` if you turned it off in Windows' settings |
| `brimc theme [name]` | Try a [theme](#themes) until `brimc reload`, or list them all |
| `brimc subscribe` | Print changes and clicks until the bar closes |
| `brimc quit` | Close the bar |

Each one prints a line of JSON and exits with 0 if it worked, so scripts can use it: `(brimc stats | ConvertFrom-Json).private_kb`. `reload` adds a `warning` if the file has unknown settings or a font that Windows does not have. `brim msg <command>` does the same, but shells don't wait for it because Brim is a windowed program.

Programs can also use the pipe `\\.\pipe\brim-<session id>` directly: send one command in UTF-8 and a line break, then read one line, or all that follow after `subscribe`. Only your own user account can connect.

## Development

```powershell
./build.ps1          # build only; add -Optimize Debug for a debug build
./build.ps1 -Release # write a zip and its checksum to dist
./build.ps1 test     # tests with undefined-behavior checks
./build.ps1 asan     # the same tests with AddressSanitizer; needs LLVM Clang, such as llvm-mingw
./build.ps1 bench    # compare the release build with budgets.json
./build.ps1 check    # test, asan and bench
```

- [DESIGN.md](DESIGN.md): architecture, performance goals and design rules
- [PLAN.md](PLAN.md): roadmap
- [AGENTS.md](AGENTS.md): working rules for contributors, human or not

## Acknowledgements

[mate.h](https://github.com/TomasBorquez/mate.h) builds Brim, [base.h](https://github.com/TomasBorquez/base.h) provides its strings and arenas, [Lua](https://www.lua.org) runs its configuration, and [Clay](https://github.com/nicbarker/clay) arranges the panels written in it. Their licenses are in [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

## License

[MIT](LICENSE) © 2026 Peniel
