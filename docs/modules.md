# Modules

A module is a Lua file in the folder `modules` next to your `brim.lua`. It can bring widgets and panels of its own, so they are easy to keep and to share:

```lua
-- %APPDATA%\brim\modules\focus.lua
local brim = require("brim")
local left, minutes = 0, 25  -- `left` is in seconds

brim.widget("focus", {
  label = "Focus",
  settings = { minutes = 25 },
  statuses = {
    { name = "idle",    icon = "play" },
    { name = "running", icon = "\u{E916}" },
  },
  update = function(settings)
    minutes = settings.minutes
    if left == 0 then return { text = minutes .. " min", status = "idle" } end
    return { text = ("%d:%02d"):format(left // 60, left % 60), status = "running", widest = "00:00" }
  end,
  on_click = function() left = left == 0 and minutes * 60 or 0 end,
})

brim.every(1, function()
  if left > 0 then left = left - 1; brim.refresh("focus") end
end)
```

```lua
-- brim.lua
require("focus")
return { right = { { type = "focus", display = "extended", minutes = 50 } } }
```

`require("focus")` runs `modules\focus.lua` or `modules\focus\init.lua`; `require("a.b")` looks in the folder `a`. Save a module and the bar reloads, which starts its variables afresh.

## Ready to use

These are in [`examples/modules`](../examples/modules), also in the release zip. Copy one into your folder `modules`; the first lines of each file say what to write in `brim.lua`. Each has a panel.

| Module | What it does | Shows how to |
| --- | --- | --- |
| [`pomodoro`](../examples/modules/pomodoro.lua) | A timer for work and breaks | Use timers only while they are needed, statuses with a warning, a progress bar |
| [`todo`](../examples/modules/todo.lua) | A list of tasks, kept in `%APPDATA%\brim\todo.md` | Read and write a file, use inputs and check boxes |
| [`git`](../examples/modules/git.lua) | The branch of a folder and its changed files | Run a program and read its output |
| [`player`](../examples/modules/player.lua) | The song, its cover and buttons, and the volume | Follow news from Windows, show pictures, use a slider and the mouse wheel |
| [`launcher`](../examples/modules/launcher.lua) | Starts programs as you type their name | Make a panel for a hotkey, and a module that `brim.lua` sets up |
| [`currency`](../examples/modules/currency.lua) | An exchange rate and a converter | Ask a website and get along without an answer |
| [`theme_picker`](../examples/modules/theme_picker.lua) | Tries themes, and changes them by day and night | Change settings of the bar |
| [`screentime`](../examples/modules/screentime.lua) | How long you have used each program | Follow the active window, and update an open panel |
| [`openmeteo`](../examples/modules/openmeteo.lua) | A weather widget | Ask one website after another |

`currency` asks frankfurter.dev for the rates, `openmeteo` asks Open-Meteo.com, and `launcher` opens DuckDuckGo with what you typed if no program matches. The others send nothing.

The panel [`settings`](../examples/modules/settings.lua) is a module too, which Brim has built in. A copy in your folder `modules` replaces it.

> [!IMPORTANT]
> A module has the same rights as your `brim.lua`: it can read your files and start programs. Install only those you trust. [Themes](themes.md) are just data and safe to try.

## Widget types

`brim.widget(name, definition)` adds a type. It can have:

| Setting | Meaning |
| --- | --- |
| `update` | A function that returns what to show. Required |
| `interval` | Seconds between updates, 1 unless you set it. Choose a long one if you use `brim.refresh` |
| `settings` | Settings of its own with their defaults. A widget may change them, to values of the same type. `update` gets them, with `name` and `display` of the widget |
| `statuses` | A list with the `name` and `icon` of each; `alert = true` marks a warning. The first is used unless `update` returns another one |
| `panel` | What `clickable` opens |
| `label` | What a [screen reader](accessibility.md) says instead of the icon |
| `on_click`, `on_scroll` | As in [every widget](widgets.md#style-and-mouse), which may replace them |
| `animated` | `true` fades from one text to the next |

`update` returns a text, or a table with any of these:

| Field | Meaning |
| --- | --- |
| `text` | What to show. Without any the widget is hidden, except as a telltale |
| `extended` | Instead of `text` with `display = "extended"` |
| `status` | The name of a status. It chooses the icon, and the [style](themes.md#styles-borders-panels-and-backdrops), such as `[styles.focus.running]` in a theme |
| `widest` | The longest text to expect, so that the widget keeps its width |
| `image` | A [picture](configuration.md#pictures) instead of the icon; `""` for none, and without this the `image` of the widget |

`type = "lua"` widgets may return such a table too, without a `status`. A type with the name of a built-in one replaces it.

`brim.panel(name, definition)` adds a [panel](panels.md#your-own-panels). One with the same name in `panels` of `brim.lua` replaces it. Both functions work only while the configuration is read.

## Functions

| Function | Effect |
| --- | --- |
| `brim.refresh(name)` | Updates the widgets with this type or `name`, and the open panel. Without a name, all. Not allowed in `update` and `build` |
| `brim.after(seconds, f)` | Calls `f` once. Returns a number for `brim.cancel` |
| `brim.every(seconds, f)` | Calls `f` again and again, 0.1 seconds or more apart. Ends if `f` fails |
| `brim.cancel(timer)` | Ends a timer |
| `brim.on(event, f)` | Calls `f` when there is news of a [service](#services) |
| `brim.run(target, arguments)` | Opens a program, file or address |
| `brim.exec(command, f)` | Runs a program and hands its output to `f` |
| `brim.fetch(url, f)` | Gets a text from the web and hands it to `f` |
| `brim.json(text)` | Turns JSON into Lua values. `null` becomes `nil`. Returns `nil` and a message if it is not valid |
| `brim.log(...)`, `print(...)` | Writes a line for `brimc log` |

## Programs and websites

Functions run on the bar's own thread, for up to 50 ms. `brim.exec` and `brim.fetch` don't wait: they return at once and call your function later.

```lua
brim.exec({ "git", "status", "--short", folder = "C:\\project", timeout = 5 }, function(result)
  changes = result.ok and result.text or "?"
  brim.refresh("git")
end)
brim.fetch("https://api.github.com/zen", function(result) brim.log(result.status, result.text) end)
```

| Field of `result` | Meaning |
| --- | --- |
| `ok` | The program ended with 0, or the website answered with a status from 200 to 299 |
| `text` | What the program printed, without its error output, or the answer |
| `code`, `status` | The exit code, or the status of HTTP |
| `error` | Why there is neither of these |

- **`brim.exec`** takes the program and each argument as a text of its own, so nothing needs quotes. Run commands of the console with `{ "cmd", "/c", "dir" }`, and scripts with `{ "pwsh", "-NoProfile", "-File", "x.ps1" }`. The program is ended after 30 seconds, or after `timeout`, up to 600.
- **`brim.fetch`** takes `http` and `https`, follows redirects to `https`, and gives up after 20 seconds. It uses the `curl.exe` of Windows. Write spaces and accents in an address as `%20`.
- Texts may have up to 1 MB, and 16 programs and requests can run at once. A reload ends them.
- `os.execute` and `io.popen` are not available, because they would hold up the bar.

## Services

What Windows reports, without asking again and again. Each has a `get`, and is the name of an event for `brim.on`:

| Function | Returns |
| --- | --- |
| `brim.audio.get()` | `level` from 0 to 1, `muted` |
| `brim.media.get()` | `title`, `artist`, `playing` |
| `brim.network.get()` | `name`, `kind` (`"wifi"`, `"ethernet"` or `"other"`), `limited`, and the bytes `received` and `sent` so far |
| `brim.power.get()` | `plugged`, and with a battery `percent`, `charging` and perhaps `seconds` left |
| `brim.notifications.get()` | The number that wait |
| `brim.windows.get()` | `title` and `app` of the active window |
| `brim.weather.get()` | What a `weather` widget knows: `place`, `condition`, `icon`, `temperature`, `feels`, `humidity`, `wind`, `units`, and `days` with `date`, `condition`, `icon`, `high`, `low` and `rain` |

They return `nil` if there is nothing, such as no audio output, no connection or no `weather` widget.

`brim.audio.set({ level = 0.5, muted = false })` changes the volume; leave out what should stay. `brim.media.send("toggle")` plays or pauses; `"next"` and `"previous"` change the song.

`brim.media.cover()` returns the name of the cover of what is playing, for `image`, or `nil` if there is none. It has a new name for every cover. The event `media` tells when it is there, which may be a moment after the song.

```lua
brim.on("audio", function() brim.refresh("my_volume") end)
```

## Settings

`brim.settings` changes settings of the bar and [saves them](configuration.md#settings-without-a-file). The bar reloads right after your function, which starts the variables of modules afresh; an open panel stays open.

| Function | Effect |
| --- | --- |
| `brim.settings.get(name)` | The value that counts, or `nil` if there is none |
| `brim.settings.set(name, value)` | Changes it. `nil` goes back to `brim.lua`. If the value is a mistake, the bar says so and nothing changes |
| `brim.settings.changed()` | A list of the names that were changed |
| `brim.settings.choices(name)` | The values for `theme`, `icons`, `foreground`, `position` and `backdrop`. For `icons` the last one is the table of `brim.lua`, if it has one, and for `foreground` its color, if that is another one. For `widgets`, a list of those in `brim.lua` and all types, with the `value` and `text` of each, and `needs_more = true` for types that need settings. Otherwise nothing |

The names are `theme`, `position`, `height`, `margin`, `padding`, `spacing`, `radius`, `backdrop`, `background`, `foreground`, `hover`, `border`, `border_width`, `auto_hide`, `reserve_space`, `taskbar`, `gpu`, `icons`, those inside `font` and `panel` such as `font.size` and `panel.radius`, and `widgets`. That one is a table with the lists `left`, `center` and `right`. They have the `name` of each widget or else its type; a second `cpu` is `cpu#2`. A widget that `brim.lua` does not have can be the name of a type, or a table with its settings, such as `{ type = "weather", location = "Berlin" }`, but without functions.

`set` works in functions that run later, such as `on_click`, but not in `update` and `build`; `get` does not know anything while the configuration is still being read.

```lua
{ type = "button", icon = "\u{E708}", on_click = function()
    local dark = brim.settings.get("theme") ~= "light"
    brim.settings.set("theme", dark and "light" or "nord")
  end }
```

## Finding mistakes

The bar shows the first mistake for ten seconds. `brimc log` has the latest ones and what `brim.log` wrote, with their times; `brimc subscribe` prints them as they come. `brimc check` reads your files without using them.
