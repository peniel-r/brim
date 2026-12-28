# AGENTS.md

Rules for anyone changing this repository, human or AI. Read [DESIGN.md](DESIGN.md) first: its design rules are binding.

Before changing anything the user sees, read `D:\repo\AppDesign\AGENTS.md`. Name the rule when you deviate from one.

## Commands

```powershell
./build.ps1              # optimized build; -Optimize Debug adds checks
./run.ps1                # build and show the bar
./build.ps1 check        # tests, AddressSanitizer and budgets: required before every commit
clang-format -i <files>  # style; never on vendor/
```

`check` shows a bar at the top of the screen for about 25 seconds. It fails if Brim is already running, so ask before closing a bar you did not start.

## Before you write

1. Search `src/` and `vendor/base/base.h` for something that already does it.
2. Find the module it belongs to in the [architecture](DESIGN.md#architecture). If it needs a module above its own, it is in the wrong place.
3. Decide who owns each piece of memory and which arena it lives in.

## Code

- C23 for everything except `src/render/render.cpp`, which is C++20 without exceptions, RTTI or the standard library.
- Names: `module_action` for functions, `PascalCase` for types, `UPPER_CASE` for constants, `g_` for globals. `PascalCase` functions come from base.h or Windows.
- `constexpr` and `enum` instead of `#define` for constants, `nullptr` instead of `NULL`.
- Text is UTF-8 in `String`. Convert to UTF-16 only where a Windows function needs it.
- Comments say why, or what the code can't show. Don't repeat the code.
- New dependencies need a reason in DESIGN.md and an entry in THIRD_PARTY_NOTICES.md.

## Adding a widget

1. Create `src/widgets/<name>.c` with a `WidgetType`, as in `cpu.c`.
2. Declare it in `widget.h` and list it in `widget.c`.
3. Add it to the comment in `examples/brim.lua` and the tables in `docs/widgets.md`, and test it in `tests/widgets.c`.

`update` runs on the main thread, so it must not wait for a disk, a network or another program. For what Windows reports, use a `Service`, which others share. To follow another program, use a `Feed` as `wmstack.c` does, and release it in `destroy`. List what `format` may contain in `fields`; `widgets/format.h` fills it in and unknown fields are reported. Give a field with changing values a `widest` and call `widget_reserve` in `update`, so the widget keeps its width. To support telltales, list `statuses` and set `status` in `update`; name their icons `<type>.<status>` in `script/icons.c`, with codes that are in both of Windows' icon fonts, and add them to `themes/nerd-font.toml`, `themes/oxygen.toml` with a file in both sizes of `icons/oxygen`, `docs/themes.md` and `tests/icons.c`. Set `label` to what a screen reader should say in place of an icon. Set `needs_more` if it shows nothing useful without settings, and give it a form in `examples/modules/settings.lua`. `mouse` is optional and must not wait either: send requests with `pipe_post`.

To add a website for the weather, follow `platform/weather_source.h`.

## Adding a panel

Create `src/panels/<name>.c` with a `PanelType`, list it in `panel.c`, and give every item that reacts an action that keeps its number, because the keyboard selection follows that. Items that only show an icon, a slider or a bar need a `panel_label`. A new kind of control needs a `PanelRole`, its picture in `app/control.c` and a `PartKind` for screen readers. Document it in `docs/panels.md` and test it like a widget. Tests must never reach `power_run`, nor open `SERVICE_TRAY`, which changes the tray of the PC they run on.

## Adding something for scripts

What Windows reports goes into `src/script/services.c`, everything else into `src/script/runtime.c`. Do what can run out of memory inside a protected call, and what waits in a `Task`. Document it in `docs/modules.md` and test it in `tests/runtime.c`. Tests start no program but themselves and ask no website.

The modules and themes in `examples` are for users to copy. Show in each what the others do not, describe it in `docs/modules.md` or `docs/themes.md`, and test it in `tests/examples.c`.

## Adding a setting

Choose the name with care: names of settings, their values, widget types, fields, statuses, built-in panels and themes are never renamed or removed. Add it to `tests/names.c`, which guards them. Read it in `src/script/config.c` and describe it in `examples/brim.lua`. If a panel may change it, add its name to `KEYS` in `src/script/settings.c` and to `docs/modules.md`.

## Adding an IPC command

Add a function and an entry to `COMMANDS` in `src/app/commands.c`, then document it in `docs/commands.md`. What subscribers are told is in `src/app/events.c`.

## Documentation

The README is a short overview; details go in `docs/`, each in one place. The release zip has both.

## Tests

- Each `tests/<area>.c` has one `test_<area>` function, listed in `tests/main.c`.
- Test through the public header. A bug fix comes with a test that fails without it.
- `src/app` has no automatic tests, and of `src/render` only the drawing of SVG files has (`tests/drawings.c`). After changing them, run the bar and look at it; `tests/by-hand.md` lists what to try.
- Report what you didn't test.

## Never

- Raise a budget, disable a warning or skip a check to make something pass.
- Edit files in `vendor/`.
- Add GitHub Actions or another hosted build. Everything runs locally with `build.ps1`.
- Commit, push or publish unless asked to.
