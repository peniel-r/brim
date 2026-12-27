# Systray widget: design

Approved in conversation on 2026-12-26. Points marked **(call)** were decided afterwards, from what a throwaway test showed.

## Why

The taskbar hides itself on this PC, so the icons that programs put into the Windows tray are awkward to reach. Brim should show them, live and clickable.

## Goals

- `{ type = "systray" }` is enough.
- `show = "pinned"` (default), `"all"` or `"none"` says which icons are on the bar. Pinning follows Windows' own setting. The rest are in a panel behind an arrow.
- Left, right, middle and double clicks go to the program, so its own menu opens. Hovering shows its tooltip.
- The panel lists each icon that is not on the bar, with its name, and works with the keyboard and screen readers.
- Icons change, appear and disappear with their programs.

## Not goals

- Notifications: Windows still shows them.
- Windows 11's network, volume and battery icons, for which Brim has widgets.
- Changing what is pinned, or the order of the icons.

## It would be a failure if

- the real tray lost icons, or stopped working when Brim ends or crashes
- Brim touched the tray without this widget
- a program had to wait for Lua or for a redraw

## Approaches

1. **Stand in for the tray (chosen).** Programs find the tray by the window class `Shell_TrayWnd`. Brim has a window of that class above the real one, reads what arrives and passes it on. Gives live pictures, names and clicks. Undocumented, but other bars do it.
2. Read the taskbar through UI Automation. Gives names but no pictures, and hidden icons only while the overflow is open.
3. A button that opens Windows' own overflow. Little work, but no icons on the bar.

## What the test showed (Windows 11, build 26300)

- 11 icons arrived, with pictures that can be read. Each message took at most 47 ms to pass on.
- Windows refuses a program that announces an icon it has already. Passing the refused one on as a change (`NIM_MODIFY`) mended 5 of 6, so programs go on normally.
- The real taskbar takes its place at the top back now and then. `EVENT_OBJECT_SHOW..REORDER` events of Explorer caught this 6 of 6 times, so nothing has to poll.
- The pins are in `HKCU\Control Panel\NotifyIconSettings`: `ExecutablePath` (may start with the GUID of a known folder), `UID` or `IconGuid`, and `IsPromoted`.
- Not every program announces itself again. NVIDIA's icon did not arrive, and Windows Security's arrived without saying where clicks go. Both should work once they start after Brim.

## Decisions

- **(call)** A thread of its own has the stand-in window, so programs never wait for Lua or drawing.
- **(call)** The stand-in exists only while the real tray does. The thread waits for the end of Explorer, removes the window, and makes a new one after `TaskbarCreated`. Otherwise a restarting Explorer might take Brim for a running shell.
- **(call)** Programs are asked to announce themselves with `TaskbarCreated`, sent to every top-level window but Brim's own, which would rebuild the bar. Only when the first systray widget opens, not at each reload.
- **(call)** Icons act when the button is released, because a menu that opens earlier could take the release as a choice.
- **(call)** A left click in the panel leaves it open, so a double click works there. It closes when the program opens a window or menu, as always.
- **(call)** At most 64 icons are kept and 32 are on the bar. What does not fit is in the panel.
- **(call)** Changes wake the widget at most every 100 ms, for programs that animate their icon.
- **(call)** Icons of programs that have ended go when the panel opens, when any icon changes, or within a minute.

## Limits, for the documentation

- A program that runs as administrator may ignore clicks from Brim.
- A few icons appear, or react to clicks, only after their program has started again.
- Only one program can stand in for the tray: another bar that does it may get the icons instead.

## Left to the builder

Names of `static` functions, the look of the rows within the style of the other panels, and the wording of the documentation.
