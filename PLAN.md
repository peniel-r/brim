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
- [x] The icons of the Windows tray, on the bar and in a panel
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
- [x] Icons by name, which themes replace, and themes for Noto Emoji and Nerd Fonts
- [x] Blur behind the bar and its panels

## 0.5 Status at a glance

- [x] Widgets that show their status as an icon, or that icon and more text
- [x] Panels with graphs for the processor, memory and network, and one for the battery
- [x] Weather from Open-Meteo or wttr.in, with a forecast
- [ ] Test by hand: a battery, Wi-Fi, and a connection without internet

## 0.5.1 Repairs

- [x] Blur with rounded corners: it shows a flat gray instead. Setting the corners again after the backdrop helped in a prototype. Correct what `docs/themes.md` says about the blur
- [x] An endless loop inside `pcall` escapes the time limit and freezes the bar
- [x] Lua can load DLLs with `require` and `package.loadlib`, and close Brim with `os.exit`: remove all three ways

## 0.6 Themes in TOML

The goal of 0.6 to 0.9 is described in [DESIGN.md](DESIGN.md#planned-layers).

- [x] Split `app.c` before it grows further
- [x] Read themes from `themes/<name>.toml` with tomlc17, through the checks that exist
- [x] Convert the built-in themes. Themes in Lua stop working in this version, with a message that says what to do
- [x] New in themes: `position`, `backdrop` (`none`, `acrylic`, `mica`, `mica_alt`, `glass`), icons, and a look per status
- [x] `inherits`, light and dark variants, and the accent color of Windows, which replace the logic in `system.lua`
- [x] Describe in the release notes how to convert a theme

Done when a theme can set everything about the look, and an existing `brim.lua` with a built-in theme looks the same as before.

## 0.7 Modules and services

- [x] `require` finds modules in `modules/` beside `brim.lua`, and saving one reloads the bar
- [x] Widget types in Lua with what built-in ones have: statuses, displays, theme styles, a panel, a label for screen readers
- [x] Timers, events, and access to the services: audio, media, network, power, notifications, windows, weather
- [x] `brim.exec` and `brim.fetch`, which call back instead of waiting. `io.popen` and `os.execute` are gone, because they would hold up the bar
- [x] `brimc log` and `brimc check`, which also reads the variant of a theme that is not in use

Done when the weather widget could be rebuilt as a module with only the public functions.

## 0.8 Controls

- [x] Items of panels have a name that stays the same, so focus and typed text survive a rebuild
- [x] Toggle, check box, choice, progress bar, scrolling
- [x] Text input with a caret, selection, clipboard and input methods
- [x] Every control works with the keyboard and a screen reader, and themes can style its states

Done when the built-in panels use the same controls.

## 0.9 Settings panel

- [x] Changes made while Brim runs are saved in `settings.toml`; `brim.lua` is never written
- [x] A panel for theme, backdrop, position and widgets, written as a Lua module
- [x] Example modules, and documentation for writing one
- [x] The panel also adds widgets that need settings, such as `weather`

Done when Brim can be set up without opening a file.

## 1.0 Ready for others

- [x] [Names of settings](docs/configuration.md#names-that-stay) no longer change; `tests/names.c` has them all
- [ ] Names of Lua functions no longer change
- [x] Modules and themes to copy, in `examples`
- [x] Pictures on the bar and in panels: SVG, what Windows can decode, and covers
- [x] Portable zip and install script
- [x] Start with Windows
- [x] Screen reader and high contrast support, and the bar can be used with the keyboard
- [x] Test by hand on one PC, as in [tests/by-hand.md](tests/by-hand.md): Narrator, a contrast theme, `brimc focus` from a hotkey, full screen, sleep
- [ ] Test by hand the rest of that list: a second monitor, a laptop
- [ ] Measured on Windows 10 and on ARM64

## Not planned

- Linux and macOS: nearly every widget depends on Windows.
- Styling with CSS or HTML: it would need an engine larger than the bar.
- GitHub Actions or another hosted build: builds, checks and releases are made on the maintainer's machine with `build.ps1`.
- Plugins as DLLs: they would bypass the memory and time limits. Lua and IPC cover this.
- Drawing from Lua: it describes widgets and panels, and the engine draws them. Otherwise a slow script would slow down every redraw.
- A store or package manager for modules: a module is a file in a folder.

## Open questions

- Album art and app icons may use more memory than all the rest. Do they need a budget of their own?
