# Roadmap

Each milestone ends with `build.ps1 check` passing. The limits are in [DESIGN.md](DESIGN.md#performance-goals).

## 0.1 Foundation

- [x] Build with mate.h and Zig, tests, AddressSanitizer build, benchmark
- [x] One bar per monitor, clock, CPU and Lua widgets
- [x] Lua configuration with defaults, checks and a safe reload
- [x] IPC: `stats`, `reload`, `quit`
- [ ] Test by hand: reserved space, two monitors with different scaling, unplugging a monitor, full-screen apps, sleep and wake
- [ ] A small console client, so that shells wait for `brim msg`

## 0.2 Useful every day

- [x] **WMStack widget**: layout, zones and windows, from its `subscribe` command
- [x] WMStack widget: every monitor shows its own zones
- [x] WMStack widget: click a zone to select it
- [ ] WMStack widget: click zones on other monitors. WMStack's `select_zone` must accept a monitor first
- [ ] Mouse: click and scroll actions as Lua functions, hover style
- [ ] Style per widget: color, padding, background, rounded corners, icons from a font
- [ ] Reload when the file is saved
- [ ] Warn about unknown settings
- [ ] Memory, battery, volume and network widgets, driven by Windows events where they exist
- [ ] Redraw only the part that changed, if the benchmark shows a gain

## 0.3 Comfort

- [ ] Active window title, media controls, keyboard layout, notifications
- [ ] Pop-up panels: calendar, volume, power menu
- [ ] IPC: `subscribe`, and setting the text of a widget from outside
- [ ] Bar at the bottom, automatic hiding, a different layout per monitor
- [ ] Animations that follow the Windows setting

## 1.0 Ready for others

- [x] Portable zip and install script
- [ ] Start with Windows, signed releases
- [ ] Automatic checks for every pull request
- [ ] Screen reader and high contrast support
- [ ] Guide for moving from YASB
- [ ] Measured on Windows 10 and on ARM64

## Not planned

- Linux and macOS: nearly every widget depends on Windows.
- Styling with CSS or HTML: it would need an engine larger than the bar.
- Plugins as DLLs: they would bypass the memory and time limits. Lua and IPC cover this.

## Open questions

- Lua widgets that wait, such as a web request: a helper process that uses IPC, or a second Lua state on its own thread?
- Album art and app icons may use more memory than all the rest. Do they need a budget of their own?
