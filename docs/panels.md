# Panels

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

## Your own panels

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
| `foreground`, `background` | [Colors](themes.md#colors) |
| `label` | What a screen reader says instead of the text. Give one to sliders and to buttons with only an icon |

[Modules](modules.md) can bring panels too. Sizes are meant for a font size of 13 and grow with the font. A mistake is shown in the panel.
