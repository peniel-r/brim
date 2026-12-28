# Testing by hand

What the automatic tests cannot see. Do it before a release that changes windows, input or drawing, and note the version, the version of Windows and what went wrong. Afterwards `brimc log` shows mistakes that you may have missed.

The first two parts need only one PC with one monitor. Tick what works; for the rest, write down what you saw instead.

## Any PC

**Keyboard**

Make a shortcut to `brimc.exe focus` on the desktop. In its properties, set the shortcut key Ctrl+Alt+B and "Run: Minimized".

- [x] Click into a text editor and press Ctrl+Alt+B: a widget on the bar gets a frame
- [x] Left, Right, Home and End move the frame; Enter opens a panel, such as the calendar of the clock
- [x] Escape closes the panel. Escape on the bar returns to the editor, and typing works there at once
- [x] Ctrl+Alt+B twice also ends in the editor

**Settings panel**

It writes `settings.toml` next to your `brim.lua`. "Undo all changes" at the end brings everything back.

- [x] A right click with a real mouse on a free part of the bar opens it there; another one closes it
- [x] Dragging "Opacity" changes the bar while you hold the button, and the slider follows the pointer
- [x] The mouse wheel scrolls the panel, and a list of choices in it
- [x] Add "New text" with a name, by typing, Shift with the arrows, and Ctrl with C, V and Z. Win+. puts an emoji into the input
- [x] Move the new widget to another side, and remove it

**Icons of a theme**

- [ ] `brimc theme nerd-font`, `noto-emoji` and `noto-color-emoji` on a PC where their fonts are not installed: the bar and every panel change; arrows are there too
- [ ] "Icons" in the settings panel: the bar and the open panel change at once, and the look stays that of the theme
- [ ] "Text and icons" there, with a transparent bar: only the bar changes, and panels stay readable
- [ ] The same without the folder `fonts`: the bar names it, and shows the icons of Windows
- [ ] `brimc theme oxygen`: every icon is sharp on the bar and in panels, at 100, 150 and 200% scaling; in a contrast theme each has one color

**Contrast theme**

Left Alt+Left Shift+Print Screen turns it on and off.

- [x] The bar takes the colors of the contrast theme, without transparency
- [x] In the settings panel, texts, switches, sliders and choices are readable, and the selected item has a frame
- [x] After turning it off, your own colors are back, also the backdrop

**Narrator**

Win+Ctrl+Enter turns it on and off.

- [x] Ctrl+Alt+B, then Right: it says each widget, and "button" for those that react. An icon alone has a name, such as "Volume"
- [x] In the settings panel, Tab: it says the name, the kind and the state of a choice, the slider and the switch
- [x] The slider: the arrows change it, and Narrator says the new value
- [x] The switch: Space changes it, and Narrator says "on" or "off"
- [x] An input: it says the letters as you type them
- [x] Write a mistake into `brim.lua`, such as `height = "x"`, and save: it reads the message on the bar. Take the mistake out again

**Windows and power**

- [x] A maximized window ends at the bar. It does so again after `brimc quit` and a new start; while Brim is closed, it uses the whole screen
- [x] A video or a game in full screen covers the bar, and the bar is back afterwards. With `auto_hide`, touching the edge does not bring it up over the full screen (auto_hide works as expected but when is not enabled the bar appears even wtih a video in fullscreen mode)
- [x] Sleep for a few minutes, then wake: the clock is right at once, and network and weather recover
- [x] Lock and unlock, and end and restart `explorer.exe` in the Task Manager: the bar is there, and maximized windows still end at it
- [x] Change the scaling to 150% and back in Windows' display settings: the bar and an opened panel are sharp and complete

**Pictures**

Have `{ type = "media", image = "media:cover" }`, and the module `player` with `clickable = true`.

- [ ] Play songs in the program you use: the cover changes with the song, on the bar and in the open panel
- [ ] A program or a video without a cover shows the icon or only the text
- [ ] A photo and an SVG as `image` are sharp at 100% and at 150% scaling

**Tray**

Have a `systray` widget.

- [ ] Each icon looks as in the tray of Windows. A left, right, middle and double click do the same as there, on the bar and in the panel; a click elsewhere closes a menu
- [ ] Start Brim ten times with `show = "all"`: all icons are there each time
- [ ] A maximized window ends at the bar, also after `brimc quit` and a new start
- [ ] In the panel `calendar`, hold the right button on an arrow and click it with the left one: the month changes once
- [ ] Select an icon with `brimc focus` and the arrows, then close the program of one before it: the frame stays on the same icon
- [ ] Start and close a program with an icon: it comes and goes on the bar and in Windows' tray
- [ ] Turn an icon on and off in Windows' settings (Personalization > Taskbar > Other system tray icons): it moves between the bar and the panel at once
- [ ] End and restart `explorer.exe` in the Task Manager: all icons are back in both places, and maximized windows still end at the bar
- [ ] End `brim.exe` in the Task Manager: Windows' tray has all its icons, and new ones arrive there
- [ ] The icons are sharp at 100% and at 150% scaling

**Network**

Have a `network` widget with `display = "telltale"`, and a `weather` widget.

- [x] Pull the cable, or turn the adapter off: the icon turns red and stands for "offline"
- [x] Pull only the cable between the router and the internet: the icon turns red, but stands for a connection
- [x] Connect again: the icon is normal within a few seconds, and the weather stayed or comes back

**Taskbar**

Set `taskbar = "hidden"` in `brim.lua`.

- [ ] The taskbar goes and the bar keeps its place; the Windows key opens Start and the taskbar stays hidden
- [ ] Plugging in a monitor does not show the taskbar on it
- [ ] `taskbar = "auto_hide"` slides it in at the edge of the screen; `taskbar = "show"` brings it back for good
- [ ] Ending Brim from Task Manager and starting it again with `taskbar = "show"` leaves the setting as it was before the first start (check Settings > Personalization > Taskbar)

## With a second monitor

Give the two different scaling, such as 100% and 150%.

- [ ] Each has its own sharp bar, and maximized windows leave room on both
- [ ] A panel opens on the monitor where you clicked, in the right size
- [ ] `monitor = "secondary"` shows a widget only there
- [ ] Change position or theme in the settings panel on the second monitor: the panel stays open there
- [ ] Unplug it: one bar is left, and windows leave room for only that. Plug it in: the second bar is back
- [ ] Make the other one the primary monitor: both bars stay right

## With a laptop

- [ ] `battery` shows the same percentage as Windows, and changes within seconds when you plug the charger in or out
- [ ] Its panel shows the bar, the state, and after a few minutes the time left
- [ ] At 20% the icon turns red (as a telltale)
- [ ] `network` shows the icon of Wi-Fi and the name of the connection; changing to another one changes the name
- [ ] Close the lid and open it again: everything on the bar is up to date

## Windows 10 and ARM64

- [ ] The bar starts, with icons from Segoe MDL2 Assets, and the panels open
- [ ] `backdrop = "acrylic"` shows a plain or transparent background, and nothing worse
- [ ] `./build.ps1 bench` passes, or, without the tools to build, `brimc stats` after a minute with the default configuration shows less than 8192 for `private_kb`. On ARM64 say so in the notes: the program is built for x64 and Windows translates it
