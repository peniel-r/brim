# Panels

A panel opens beside its widget. Click elsewhere or press Escape to close it. Tab and the arrow keys select something in it, Enter or the space bar uses it, the left and right arrows move a slider, and Page Up and Page Down scroll as the mouse wheel does.

| Panel | Shows |
| --- | --- |
| `calendar` | A month. The arrows or the mouse wheel change it, and a click on its name returns to today |
| `volume` | A slider and a mute button for the default output |
| `cpu` | A graph of the processor use, processes, threads and up time |
| `memory` | A graph of the memory in use, and what is available and committed |
| `network` | The connection, and graphs of its speed in both directions |
| `battery` | Charge with a bar, state and time left |
| `weather` | What the `weather` widget knows, and the forecast for three or five days |
| `systray` | The icons of the Windows [tray](widgets.md#tray) that are not on the bar, with their names. Clicks and right clicks go to their programs |
| `settings` | The look and the widgets of the bar; see [settings without a file](configuration.md#settings-without-a-file) |
| `power` | Lock, sleep, sign out, restart and shut down. The last three need a second click |

```lua
{ type = "clock", panel = "calendar" },
{ type = "button", icon = "power", panel = "power" },
```

A graph has the last 60 measurements of the widget with the same name, such as two minutes for `cpu` and five for `memory`. Without that widget it starts empty. The panels also have a button for the Task Manager or the right page of Windows' settings.

`brimc panel <name>` opens a panel on the monitor of the active window, or closes it. Bind it to a hotkey to use a panel without the mouse. It works for panels that no widget opens, too.

## Your own panels

Describe a panel with a function that returns its items. It is called when the panel opens and again after each click:

```lua
local dark = false
return {
  right = { { type = "button", icon = "settings", panel = "tools" } },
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
            { width = "grow", icon = "calculator", text = "Calculator",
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
| `text`, `icon` | What it shows. An icon is a [name](themes.md#icons) or a character of the icon font. Text wraps at spaces, and `\n` starts a new line |
| `image` | A [picture](configuration.md#pictures) instead of `icon`. `image_size` is its width and height, 20 unless you set it, and `image_radius` rounds its corners. An item with nothing but a picture may use `width` and `height` instead |
| other items | They are shown below each other, or side by side with `row = true`. `gap` is the space between them |
| `scroll` | For an item with others in it: it scrolls when they are higher than this number, 30 to 1000 |
| `on_click` | A function. If it returns `false`, the panel closes |
| `id` | A name that no other item has. See [below](#items-that-come-and-go) |
| `width`, `height` | A number, `"grow"` to take the space that is left, or `"fit"`. An empty item with `width = "grow"` pushes the next ones to the right |
| `align` | `"left"`, `"center"` or `"right"` |
| `padding` | Space around the content, 0 to 50 |
| `style` | `"normal"`, `"dim"` or `"accent"` |
| `foreground`, `background` | [Colors](themes.md#colors) |
| `label` | What a screen reader says instead of the text. Give one to controls and to buttons with only an icon |

### Controls

An item can be one of these. `on_change` gets the new value; keep it, because the panel shows what `build` returns. If the function returns `false`, the panel closes.

| Setting | Shows | `on_change` gets |
| --- | --- | --- |
| `toggle = true` | A switch, with `text` and `icon` before it | `true` or `false` |
| `check = true` | A check box, with `icon` and `text` after it | `true` or `false` |
| `slider = 0.5` | A slider from 0 to 1 | The number |
| `progress = 0.5` | A bar from 0 to 1 that cannot be moved | |
| `options = { "small", 5, { value = 7, text = "large" } }`, `choice = 5` | The choice; a click shows the options below it. Up to 100 | The value |
| `input = "text"` | A line to type into, up to 256 characters | The text, at every change |

```lua
local dark, size, tasks = true, "small", {}

local function build()
  return {
    gap = 6,
    { toggle = dark, text = "Dark", on_change = function(on) dark = on end },
    { choice = size, options = { "small", "large" }, label = "Size", on_change = function(value) size = value end },
    { input = "", placeholder = "New task", on_submit = function(text) tasks[#tasks + 1] = text end },
    { text = #tasks .. " tasks", style = "dim" },
  }
end
```

- **`placeholder`** is shown while an input is empty or nothing is chosen.
- **`on_submit`** is for Enter in an input. Afterwards the input shows what `input` says, so `""` empties it.
- **What is typed stays** when the panel is built again, unless `input` says something else than the last time. So an input without `on_change` works too.
- **Keys in an input** are those of Windows: Ctrl with A, C, X, V and Z, Home, End, Shift to select, Ctrl with the arrows for words. Input methods work, and so does the emoji panel. A panel can have 16 inputs.

### Items that come and go

Brim remembers what is selected, typed and scrolled by the place of an item among those that react. If items before it come and go, give it an `id`, such as `id = "new task"`, and it is found again.

[Modules](modules.md) can bring panels too. Sizes are meant for a font size of 13 and grow with the font. A mistake is shown in the panel.
