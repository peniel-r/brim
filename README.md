<div align="center">

<img src="assets/brim.svg" width="96" height="96" alt="Brim">

# Brim

**A tiny native status bar for Windows. C23, scripted in Lua, about 5 MB of RAM.**

![Platform](https://img.shields.io/badge/platform-Windows%2010%20%7C%2011-0078D4)
![Language](https://img.shields.io/badge/language-C23-555)
![Config](https://img.shields.io/badge/config-Lua%205.4-000080)
![Status](https://img.shields.io/badge/status-early%20development-orange)
![License](https://img.shields.io/badge/license-MIT-green)

</div>

> [!WARNING]
> Brim is at an early stage. [Names of settings stay](docs/configuration.md#names-that-stay), but Lua functions may still change. See the [roadmap](PLAN.md).

- **Small and light**: one executable of about 750 KB with no runtime to install. It draws on the CPU, and only when something changed.
- **Set up with the mouse**: a right click on the bar [changes its look and its widgets](docs/configuration.md#settings-without-a-file).
- **Scripted in Lua**: a change applies when you save the file. A mistake keeps the bar you have and tells you what is wrong.
- **Widgets**: clock, processor, memory, battery, volume, network, weather, media, notifications, the Windows tray and [more](docs/widgets.md), or your own Lua function. They can show their status as an icon.
- **Panels**: a calendar, graphs, a volume slider, a forecast, a power menu and [your own](docs/panels.md#your-own-panels), with switches, choices and inputs.
- **Pictures**: [SVG, PNG, JPEG and more](docs/configuration.md#pictures) on the bar and in panels, and the cover of what is playing.
- **Modules**: [nine to use](docs/modules.md#ready-to-use), such as a to-do list, a Git status and a pomodoro timer, or write your own.
- **Themes**: Nord, Catppuccin, one that follows Windows, [thirteen more](docs/themes.md#more-themes), or your own in TOML, with blur if you like.
- **Fits in**: one sharp bar per monitor at any scaling, at the top or bottom, and hidden until you need it if you like.
- **For everyone**: works with the [keyboard, screen readers and contrast themes](docs/accessibility.md), and other programs can [control it](docs/commands.md).

## Install

1. Extract the zip of the [latest release](https://github.com/peniel-r/brim/releases/latest) anywhere.
2. Run `brim.exe`. To close it, run `brimc.exe quit` in the same folder.
3. Optional: `brimc.exe startup on` starts it whenever you sign in.

Or build it with PowerShell 7, [Zig 0.17.1](https://ziglang.org/download/) and [Ninja](https://ninja-build.org):

```powershell
./run.ps1             # build and start the bar
./build.ps1 -Install  # or install it, or update it
```

More in [Install and build](docs/install.md).

## Configure

Right-click a free part of the bar for the theme, icons, text color, position, backdrop and widgets. For everything else, copy [`examples/brim.lua`](examples/brim.lua), which lists every option, to `%APPDATA%\brim\brim.lua`, unless you have one already. What you leave out keeps its default.

```lua
return {
  theme = "nord",
  center = { { type = "clock", format = "%H:%M", panel = "calendar" } },
  right = {
    { type = "weather", location = "Berlin", display = "extended", clickable = true },
    { type = "network", display = "telltale", clickable = true },
    { type = "cpu", on_click = function() brim.run("taskmgr.exe") end },
  },
}
```

## Documentation

| | |
| --- | --- |
| [Install and build](docs/install.md) | Download, install options, build tasks |
| [Configuration](docs/configuration.md) | The settings panel, the file, position, margins, automatic hiding |
| [Widgets](docs/widgets.md) | Every type and its settings, status icons, weather, texts from other programs |
| [Themes and styles](docs/themes.md) | Colors, themes, borders, fonts, backdrops |
| [Panels](docs/panels.md) | The built-in ones, and your own in Lua |
| [Modules](docs/modules.md) | Widget types of your own, timers, programs, websites, volume, media and more |
| [Keyboard, screen readers and contrast](docs/accessibility.md) | Using the bar without a mouse |
| [Commands](docs/commands.md) | `brimc`, and the pipe for other programs |
| [Design](DESIGN.md), [roadmap](PLAN.md), [contributor rules](AGENTS.md) | For changing Brim itself |

## Performance

The default configuration on one 1920×1080 monitor (`build.ps1 bench`, December 2026):

| | Brim | Budget |
| --- | ---: | ---: |
| Private memory | 5.0 MB | 8 MB |
| Video memory | none | none |
| Idle CPU, share of one core | below 0.1% | 0.2% |
| Redraw | 0.5 ms | 3 ms |
| Start to first frame | 0.1 s | 0.25 s |

The weather, media and other widgets add to this. [DESIGN.md](DESIGN.md#performance-goals) explains the goals.

## Acknowledgements

[mate.h](https://github.com/TomasBorquez/mate.h) builds Brim, [base.h](https://github.com/TomasBorquez/base.h) provides its strings and arenas, [Lua](https://www.lua.org) runs its configuration, [tomlc17](https://github.com/cktan/tomlc17) reads its themes, and [Clay](https://github.com/nicbarker/clay) arranges the panels written in it. Their licenses are in [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

## License

[MIT](LICENSE) © 2026 Peniel
