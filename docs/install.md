# Install and build

## Download

1. Get `brim-<version>-windows-x86_64.zip` from the [latest release](https://github.com/peniel-r/brim/releases/latest) and extract it anywhere. Keep the folders `fonts` and `icons` next to `brim.exe`; nothing else needs to be downloaded.
2. Optional: copy `brim.lua` from the zip to `%APPDATA%\brim\brim.lua` and edit it.
3. Run `brim.exe`. To close it, run `brimc.exe quit` in the same folder.

To start it whenever you sign in, run `brimc.exe startup on` while it is open. Do that again if you move the folder.

Brim is not signed, so Windows may warn you the first time. The `.sha256` file next to the zip lets you check the download.

## Build from source

You need Windows 10 or 11, PowerShell 7, [Zig 0.17.1](https://ziglang.org/download/) and [Ninja](https://ninja-build.org), both on `PATH`.

```powershell
./run.ps1             # build and start the bar
./build.ps1 -Install  # or install it
```

`-Install` copies Brim to `%LOCALAPPDATA%\Programs\brim`, adds that folder to your user `PATH` and creates a Start menu shortcut. If you have no configuration yet, it also creates `%APPDATA%\brim\brim.lua`; an existing one is never changed. Run it again to update; a Brim running from there is restarted. Choose another folder with `-InstallDir`, and skip the other steps with `-NoPath` and `-NoShortcut`.

To start Brim whenever you sign in: `brimc startup on`. To stop an installed bar: `brimc quit`. `run.ps1` prints the command for the one it started.

## Build tasks

```powershell
./build.ps1          # build only; add -Optimize Debug for a debug build
./build.ps1 -Release # write a zip and its checksum to dist
./build.ps1 test     # tests with undefined-behavior checks
./build.ps1 asan     # the same tests with AddressSanitizer; needs LLVM Clang, such as llvm-mingw
./build.ps1 bench    # compare the release build with budgets.json
./build.ps1 check    # test, asan and bench
```

`bench` and `check` show a bar for about 25 seconds, and need any other Brim closed. Before changing something, read [DESIGN.md](../DESIGN.md) and [AGENTS.md](../AGENTS.md).
