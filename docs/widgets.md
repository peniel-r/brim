# Widgets

Widgets go in the lists `left`, `center` and `right` of your [configuration](configuration.md).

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
| `systray` | The icons of the Windows tray, which you can click as there; see [below](#tray). Hidden without any | |
| `wmstack` | Layout, zones and windows of [WMStack](https://github.com/peniel-r/WMStack), as they change. Hidden while WMStack is not running | See [below](#wmstack-zones) |
| `button` | Only its `icon` and `format`, for `on_click` or a panel | |
| `text` | What another program sends; see [below](#widgets-from-other-programs) | |
| `lua` | Whatever your function returns. For more, make a [type of your own](modules.md) | |

Volume, network, title, media, notification, tray and WMStack changes show at once; the others are read at an interval. `media` shows the cover of what is playing with `image = "media:cover"`. If `notifications` stays hidden, allow access under Privacy & security > Notifications in Windows' settings. Brim reads only their number.

Texts that change because something happened, such as a title or a song, fade into the new one. A text that changes again within two seconds just changes. Panels fade too. All of this follows "Animation effects" in Windows' settings.

`cpu`, `memory`, `battery`, `volume`, `network` speeds and `notifications` keep the width of their widest value, such as 100%, so changing values do not move the widgets beside them.

## Style and mouse

Every widget takes these settings too:

| Setting | Meaning |
| --- | --- |
| `display` | `"text"`, `"telltale"` or `"extended"`; see [below](#telltales-more-text-and-clicks) |
| `clickable` | `true` lets a click open the [panel](panels.md) that belongs to the widget |
| `image`, `image_size`, `image_radius` | A [picture](configuration.md#pictures) instead of the icon, such as `"logo.svg"`, how large it is (8 to 200, unless you set it a little more than the text), and how round its corners are |
| `icons`, `icon_font`, `alert` | Icons for each status, their font, and the color of a warning |
| `interval` | Seconds between updates, 0.1 or more |
| `monitor` | Show the widget only on the `"primary"` monitor, on the `"secondary"` ones, or on one by its number in Windows' name for it: `2` is `\\.\DISPLAY2` |
| `name` | How other programs refer to the widget. Without spaces |
| `icon` | A [name](themes.md#icons) such as `"power"`, which follows the theme, or characters of the icon font, such as `"\u{E767}"`. Microsoft lists [the codes](https://learn.microsoft.com/windows/apps/design/style/segoe-fluent-icons-font) |
| `label` | What a [screen reader](accessibility.md) says before the text. With an icon, most types have one of their own, such as "Volume" |
| `foreground`, `background` | [Colors](themes.md#colors) |
| `border`, `border_width` | The color of a frame, and its thickness from 0.5 to 10 |
| `padding`, `radius` | Space beside the text, 0 to 50, and the rounding of the corners |
| `max_width` | Longer text is shortened and ends in "…". 400 unless you set it |
| `panel` | What a left click opens; see [Panels](panels.md) |
| `on_click` | `function(button)`, with `"left"`, `"right"` or `"middle"` |
| `on_scroll` | `function(steps)`, above 0 for up |

A widget that reacts to the mouse is highlighted under the pointer, in the color `hover`. Your functions replace what `volume`, `keyboard` and `media` do by themselves. `brim.run(target, arguments)` opens a program, file or address without making the bar wait:

```lua
{ type = "clock", on_click = function() brim.run("ms-settings:dateandtime") end }
```

## Telltales, more text and clicks

```lua
right = {
  { type = "network", display = "telltale", clickable = true },  -- only an icon, which shows the status
  { type = "volume",  display = "extended", clickable = true },  -- the icon and more text
  { type = "memory",  display = "extended", clickable = true },  -- a click shows a graph
},
```

- **`"telltale"`** shows only an icon, which changes with the status, like the lights in a car.
- **`"extended"`** shows that icon and more text. `format` replaces the text.
- **`"text"`** is what widgets show without this setting, except `wmstack`, which is `"extended"`. Use it where a theme or a style chooses one of the others.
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
| `wmstack` | `split`, `columns`, `main`, `grid`, `uniwindow`, `custom` | `{zones}` | nothing, unless you set a `panel` |
| `systray` | none | as without it | `systray`, also without `clickable`: from the arrow |
| `clock` | none | as without it | `calendar` |

A status with \* is a warning: the widget gets the color `alert`, which is the theme's `red` unless you set it. "Limited" means that Windows does not reach the internet through the connection, or only a sign-in page. It needs Windows 10 2004 or later. Types without statuses show their `icon` instead.

The built-in icons are from the icon font of Windows, unless the [theme](themes.md#icons) has others, and replace the `icon` of the widget. Choose your own with `icons`; what you leave out keeps its built-in icon. If they are from another font, such as a [Nerd Font](https://www.nerdfonts.com), name it in `icon_font`. `display`, `icons`, `icon_font` and `alert` also work in [`styles`](themes.md#styles-borders-panels-and-backdrops), and so do colors for each status:

```lua
{ type = "network", display = "telltale", icon_font = "Symbols Nerd Font",
  icons = { wifi = "\u{F05A9}", wifi_limited = "\u{F16B5}", offline = "\u{F05AA}",
            ethernet = "\u{F0200}", ethernet_limited = "\u{F0200}", other = "\u{F0200}" } },
```

## Weather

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

## Tray

```lua
{ type = "systray" },                -- the icons you have pinned, and an arrow for the others
{ type = "systray", show = "all" },
```

| `show` | On the bar |
| --- | --- |
| `"pinned"` | Those that Windows 11 shows beside the clock, unless you set another one. Choose them in Windows' settings under Personalization > Taskbar > Other system tray icons |
| `"all"` | All, up to 32 |
| `"none"` | Only the arrow |

The arrow opens the [panel](panels.md) `systray` with the icons that are not on the bar. Clicks, right clicks, middle clicks and double clicks go to the program of the icon, and its name appears when the pointer rests on it. `image_size` is the size of the icons, 16 unless you set it, and `icon` replaces the arrow.

Windows has no way to ask what is in its tray. While there is a `systray` widget or its panel is open, Brim therefore receives what programs tell the tray, and passes it on. The tray of Windows keeps working, also after Brim has closed. Without this widget, Brim leaves the tray alone. Some limits remain:

- A program that runs as administrator may ignore clicks from Brim.
- A program that does not answer when Windows says that the tray has started again shows up only once its icon changes, and may not react to clicks before you restart that program. Windows Security is one of these.
- Windows' own icons for volume, network and battery are not included; there are widgets for them. Windows 10 does not say which icons you have pinned, so `"pinned"` shows only the arrow there.

## WMStack zones

The `wmstack` widget shows an icon for the layout, then the zones. Each preset of WMStack has its own icon: `split` (50/50), `columns` (three), `main` (60/40), `grid` (2x2) and `uniwindow`. All layouts of your own share `custom`. Change them with [`icons`](#telltales-more-text-and-clicks). `display = "text"` shows the name of the layout instead.

`{zones}` shows ● for the selected zone, ○ for one with windows and · for an empty one, followed by the number of windows if there are several. Each monitor shows its own layout and zones. `{layout}`, `{title}` and `{mode}` are also available; the last two appear only on the monitor with the selected zone:

```lua
{ type = "wmstack", format = "{zones}  {title}" }
```

Click a mark to select that zone. On a monitor other than that of the focused window, this needs [WMStack 0.1.0](https://github.com/peniel-r/WMStack/releases/tag/v0.1.0) or later.

## Widgets from other programs

Any program or script can fill a `text` widget:

```lua
{ type = "text", name = "build", icon = "\u{E9F9}" }
```

```powershell
brimc set build "passed, 12 s"   # an empty text hides the widget
```

The text survives a reload, but not a restart of Brim. `brimc subscribe` runs until Brim closes and prints a line for everything that happens to widgets with a `name`, of any type. It starts with their current texts:

```json
{"ok":true,"event":"subscribed","version":"0.11.0"}
{"ok":true,"event":"text","name":"build","text":"passed, 12 s"}
{"ok":true,"event":"click","name":"build","button":"left"}
{"ok":true,"event":"scroll","name":"build","steps":-1}
{"ok":true,"event":"reload"}
```

Widgets that differ between monitors, such as `wmstack`, add a `monitor`. Up to eight programs can subscribe; one that stops reading is disconnected.
