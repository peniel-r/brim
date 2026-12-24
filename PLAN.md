# Roadmap

Each milestone ends with `build.ps1 check` passing. The limits are in [DESIGN.md](DESIGN.md#performance-goals).

## 0.1 Foundation

- [x] Build with mate.h and Zig, tests, AddressSanitizer build, benchmark
- [x] One bar per monitor, clock, CPU and Lua widgets
- [x] Lua configuration with defaults, checks and a safe reload
- [x] IPC: `stats`, `reload`, `quit`
- [x] Test by hand: hover, clicks and the wheel with a real mouse, changing the audio device, media buttons, panels
- [ ] Test by hand: a battery, changing the network, reserved space, two monitors with different scaling, unplugging a monitor, full-screen apps, sleep and wake
- [x] A small console client, `brimc`, because shells don't wait for `brim msg`

## 0.2 Useful every day

- [x] **WMStack widget**: layout, zones and windows, from its `subscribe` command
- [x] WMStack widget: every monitor shows its own zones
- [x] WMStack widget: click a zone to select it
- [x] WMStack widget: click zones on other monitors
- [x] Mouse: click and scroll actions as Lua functions, hover style
- [x] Style per widget: color, padding, background, rounded corners, icons from a font
- [x] Reload when the file is saved
- [x] Warn about unknown settings
- [x] Memory, battery, volume and network widgets, driven by Windows events where they exist
- [x] Redraw only the part that changed, if the benchmark shows a gain. It doesn't: 20 texts that stay the same add 0.07 ms to a redraw of 0.47 ms, so the bar is still drawn whole

## 0.3 Comfort

- [x] Active window title, media controls, keyboard layout
- [x] Notifications: how many wait, and a click to see them
- [x] Pop-up panels: calendar, volume, power menu
- [x] Panels: use them with the keyboard, and describe them in Lua
- [x] IPC: `subscribe`, and setting the text of a widget from outside
- [x] Bar at the bottom, automatic hiding, a different layout per monitor
- [x] Slide of the hiding bar, which follows the Windows setting for animations
- [x] Animations for panels and changing texts

## 0.4 Looks

- [x] Names and opacity for colors
- [x] Theme files, built-in themes, and `brimc theme` to try one
- [x] Styles per widget type, borders, and a look for panels
- [x] Blur behind the bar and its panels

## 0.5 Status at a glance

- [x] Widgets that show their status as an icon, or that icon and more text
- [x] Panels with graphs for the processor, memory and network, and one for the battery
- [x] Weather from Open-Meteo or wttr.in, with a forecast
- [ ] Test by hand: a battery, Wi-Fi, and a connection without internet

## 1.0 Ready for others

- [x] Portable zip and install script
- [x] Start with Windows
- [x] Screen reader and high contrast support, and the bar can be used with the keyboard
- [ ] Test by hand: Narrator, a contrast theme, `brimc focus` from a hotkey
- [ ] Measured on Windows 10 and on ARM64

## Not planned

- Linux and macOS: nearly every widget depends on Windows.
- Styling with CSS or HTML: it would need an engine larger than the bar.
- GitHub Actions or another hosted build: builds, checks and releases are made on the maintainer's machine with `build.ps1`.
- Plugins as DLLs: they would bypass the memory and time limits. Lua and IPC cover this.

## Open questions

- Lua widgets that wait, such as a web request: a helper process that uses IPC, or a second Lua state on its own thread?
- Album art and app icons may use more memory than all the rest. Do they need a budget of their own?
