# Design

What Brim is made of, what it may cost, and the rules that keep it that way.

## Performance goals

[`budgets.json`](budgets.json) holds the limits and `build.ps1 bench` enforces them, using the default configuration on one monitor.

| Goal | Limit | Why |
| --- | --- | --- |
| Private memory | 8 MB; 20 MB with every planned widget in use | Working set also counts shared system files, so it says less |
| Video memory | 0 by default | Loading a GPU driver costs over 40 MB |
| Threads | 14 | Most belong to Windows' own graphics libraries |
| Idle CPU | 0.2% of one core | Counted in cycles; CPU time is too coarse |
| Redraw, all bars | 3 ms | |
| Start to first frame | 250 ms | |
| Executable | 1.5 MB | |

Also required, but not measured by the benchmark yet:

- No timer runs unless a widget needs one, and widgets that are due together share one wakeup.
- No heap allocation of our own during a redraw.
- Memory levels off, however often the configuration is reloaded.

Raising a limit is a design decision: do it in a commit of its own that says why.

## Why this stack

The same 1920×36 bar with ten texts, drawn in different ways on one PC (GTX 1660):

| Stack | Private memory | Video memory |
| --- | ---: | ---: |
| GDI | 1.9 MB | 0 |
| **Direct2D on the CPU (WARP) with DirectComposition** | **6.7 MB** | **0** |
| SDL3, Direct3D 11 | 49.5 MB | 7 MB |
| Direct2D on the GPU | 50 MB | 7 MB |
| SDL3, `SDL_GPU` | 100 MB | 21 MB |

A bar is small and changes about once a second, so a GPU saves almost nothing. GDI is lighter still, but it has no per-pixel transparency or color emoji. `gpu = true` remains available for future widgets that animate.

## Architecture

```text
 app       windows, one timer, IPC commands      → everything below
 panels    what a pop-up shows, as items         → script, platform, base
 widgets   what to show, as text                 → script, platform, base
 render    Direct2D behind a C interface         → nothing
 script    Lua state, runtime, settings, themes  → platform, base
 ipc       accepts commands, sends events        → client, platform, base
 client    sends one command, for brim and brimc → platform, base
 platform  pipes, files, audio, screen readers   → base
 base      text views, arenas, JSON, history, log → vendor/base
```

A module may use only what its row names. `render` is C++ because the Direct2D headers are awkward in C; nothing else is.

**Files of `app`.** `app.c` has the message loop and the reload, `profile` fills a `Profile`, `draw` lays out and draws the widgets, `view` owns the windows and the notice, `pictures` keeps the pictures, `strip` draws the icons of the tray, `input` handles mouse, keyboard and screen readers, and `commands` answers IPC. They share `state.h`; only these files may use it.

**Threads.** The main thread owns the windows, Lua, widgets and drawing. The IPC thread owns the pipe and hands each command to the main thread with `SendMessage`, so no state needs a lock. After `subscribe` a connection gets a thread of its own, and the server listens on a new one. The main thread only adds events to the subscriber's queue of 16 KB, so it never waits; a subscriber whose queue is full is disconnected. A widget that has to wait for something needs a thread of its own that posts its result. For programs that report changes on a named pipe, `platform/feed` is that thread: it keeps the latest line, reconnects, and wakes the widget through `WidgetHost`.

**Updates.** Each widget is due at a multiple of its interval on the wall clock. One timer fires when the next one is due. A widget with news of its own is woken early. A widget has one text for all monitors, unless its type is `per_monitor`; even then there is only one widget, so it needs only one connection. The bar is redrawn only if a text changed.

**Widths.** A field whose values have a limit names its widest one in `Field.widest`. The app measures the format with those values, only when that text or the font changes, and gives the widget at least that width. The text stays at the left, so its icon does not move either.

**Displays.** A type lists its `statuses`, and `update` chooses one. A telltale keeps its text for screen readers and subscribers, but the bar is laid out and redrawn only when the status changes. Its width fits the widest of its icons.

**Graphs.** A widget notes what it measures in its `History`, 60 values, whether or not a panel is open. The app hands a copy to the panel of the same name, which goes on measuring for itself with the same `platform/meter`. So neither needs the other. A `network` widget that opens this panel measures every two seconds even without speeds in its text; the others measure anyway.

**Weather.** Each request has a thread of its own, which runs the `curl.exe` of Windows and ends with the answer. So Brim loads no network libraries, which would stay in its memory, and between requests nothing is left. Requests are HTTPS only, limited in time and size, and repeated less often the longer they fail. Each website is a `WeatherSource` in a file of its own that translates its codes to those of the WMO, so the widget and the panel know no website. The last answer survives a reload.

**Windows events.** Volume and network changes arrive on threads that belong to Windows. Their callbacks only post the same message as a feed; the main thread then asks for the new state. Power changes come as a window message. The active window is followed with event hooks, and only its own thread is watched for new titles. Media changes need a thread of ours, because each question to Windows has to be waited for. It is shared by all media widgets and is never stopped: Windows loses about 3 KB each time it is asked for its media manager.

**Mouse.** Each redraw notes where every widget is. Input is turned into a byte offset in the widget's text. The widget type gets it first, then `on_click` or `on_scroll`. Keys and screen readers take the same way, without an offset.

**Hiding.** `app/bar` owns the window of a bar. A hidden bar is an invisible strip two pixels high that notices the pointer, so nothing has to watch the mouse. The window never covers the margins, because it would catch clicks there; the pointer still counts as on the bar while it is in them. A timer runs only while a bar that hides automatically is visible. The slide is an animation that Windows' compositor plays by itself; no redraws are needed. Hidden bars are not drawn.

**Panels.** A `PanelType` lists the items of a pop-up and handles clicks on them, so it can be tested without a window. `app/popup` owns the only pop-up window, lays the items out in proportion to the font size, and draws them. A panel described in Lua (`panels/lua`) hands its rows and columns to Clay, which `panels/layout` hides, and gets items back like any other panel. Clay needs about 1,034 KB, only while such a panel is open. The window exists only while it is open, or fades. It takes the focus, unlike the bar, because losing it is how it notices a click elsewhere.

**Keyboard.** The bar never takes the focus by itself, because a click on it must not leave the window the user works in. Only `brimc focus` and screen readers give it the focus.

**Controls.** Each kind of item is a `PanelRole`; `app/control` draws them all, so built-in panels and those in Lua look the same. A panel only says what is there now. What the user has typed and scrolled is in a `PanelSession`, which belongs to the window and survives a rebuild, because items keep their numbers: Lua items by their `id` or their place. The options of a choice appear in the panel itself, so there is still only one pop-up window.

**Text input.** We write our own. The text box of Windows (`msftedit.dll`) took 0.7 MB in a test, and 0.5 MB of it stayed after closing. `base/edit` changes the text and knows nothing about windows, `app/field` translates keys, the clipboard and input methods for it. Input methods draw their own window at our caret. A panel with an input takes about 0.6 MB more than one without.

**Screen readers.** `platform/accessible` is the only module that knows UI Automation. A window gives it a flat list of parts with names; it answers questions from its copy of the last list and reports what differs from the one before. Windows' library and the lists, about 0.5 MB, are loaded when something asks for the first time. What a screen reader wants done is posted to the window, so it never waits for Lua. `widget_describe` and `panel_describe` decide what is said.

**Colors.** `app/style` picks between the configuration and the contrast theme of Windows. Nothing else in `app` may read colors from the configuration.

**Themes.** `config_load` applies the layers `themes/default.toml`, `examples/brim.lua`, the theme and the user's file, then `settings.toml`. It reads the `colors` of the first four at the start, so a later layer can change a color that an earlier one uses. `script/toml` turns a TOML file into a Lua table, so `read_look` checks the settings of every layer with the same names and messages. Before that, `script/theme` merges the theme with the one it inherits and with its variant for a light or dark Windows. A theme may come from a stranger: it is only data, and sets only what `read_look` reads. Therefore it cannot set an `image`, whose file could be on another computer.

**Styles.** The styles of a type and of `all` are applied to each `WidgetConfig` while it is read, so nothing looks them up later. Only the widget type knows its statuses, so `widget_init` checks their names; those from `all` may be unknown. A widget with a look per status is drawn again when its status changes, even if its text does not.

**Icons.** Panels and widget types name their icons, such as `volume.muted`; `script/icons` lists the names with their codes in the fonts of Windows. Only when a text is laid out does `icons_find` turn a name into a character and its font: that of the theme, or that of Windows. So a font that lacks an icon never shows a hollow rectangle, and an icon that a user gives as a code is left alone. Only the renderer knows which fonts there are, so the app checks that of the theme before it draws.

In a configuration `icons` can be the name of a theme. `config_load` then reads that theme as well, but takes nothing else from it. The word `theme` stands for the icons of the theme in use, so that the settings panel can go back to them when `brim.lua` has others.

A theme can name SVG files instead. Then `icons_find` gives a number, the text only keeps room for the icon, and `pictures_text` draws both. Their lines are one pixel wide, so `icons_size` picks the drawing and the multiple nearest to the size of the text instead of stretching one. The files lie beside the program instead of in it: Oxygen's license lets users replace them, and the program stays small. A theme may come from a stranger, so folders and files are plain names, looked up only in `icons` beside `brim.lua` and beside `brim.exe`.

**Fonts.** Fonts for the built-in themes lie in `fonts` beside the program. The renderer looks for a family among the installed ones first, and reads that folder only for one that is missing there, so the default look costs nothing. It loads them into a collection of its own: installing them would change the PC, and adding them for the session would show them to other programs. Noto Color Emoji is the file with vectors (COLRv1), not the one with bitmaps: it is 5 instead of 10 MB and keeps details at the size of the bar, for 1 MB more memory.

**Backdrops.** `platform/backdrop` asks Windows to draw them; Brim never reads the screen. Windows only starts after the corners of the window have changed once more, and shows a plain color until then. `glass` needs `SetWindowCompositionAttribute`, which is undocumented, so acrylic takes its place where that fails.

**Drawing.** The whole bar is drawn each time: with 20 more texts a redraw takes 0.07 ms longer, so tracking changed parts isn't worth it. Presenting doesn't wait for the screen, because that would hold up the main thread.

**Taskbar.** `platform/taskbar` sets Windows' own auto-hide through `ABM_SETSTATE`, which is supported. `hidden` also calls `ShowWindow(SW_HIDE)` on the windows of Explorer's taskbars, which is not, so an event hook on Explorer's process hides them again when they show; no timer is needed. Only windows of that process count, because other bars use the same classes, and ours too. The user's setting is written to `HKCU\Software\Brim` before it is changed and deleted when it is given back, so a start after a crash can restore it. Only the arithmetic has an automatic test, because applying a mode would change the taskbar of the PC.

**Pictures.** `platform/picture` reads and decodes files on a thread of its own, one after the other, which ends when nothing is left. WIC decodes them, already in the size that is shown, and Direct2D draws SVG, so no library is needed. From a small file it can draw for hours, on the main thread, and cannot be stopped: groups that `use` each other, clips inside of clips, a dashed line without an end. So `image_create_svg` first goes through a drawing as Direct2D will, counts, and refuses what is over the limit. `tests/drawings.c` has such files. `app/pictures` keeps the results: a bitmap for each name, size and, for SVG, colors, so a redraw only copies it. Until the right one is there, a similar one is shown. What was not drawn lately goes once there are more than 2 MB or 64 of them. The first picture costs 2 to 3 MB, most of it for Windows' decoders. A reload looks at the files again, and loads only those that have changed.

**Covers.** The thread for media reads the cover only after something has asked for it, and gives every new one a number. The number is part of the name of the picture, so a new cover is a new picture.

**Animations.** Windows' compositor plays those of whole windows by itself. Fading from one text to the next takes about ten redraws, so only widget types that are `animated` do it, and only if their last change was two seconds ago or more. Both use `ease_out`.

**Notifications.** Windows refuses its change event to programs that are not packaged, so a thread waits for an undocumented state of the shell and then asks for the number. If a later Windows drops that state, the number is up to five minutes late. Asking in short intervals instead is no option: it takes about 3 ms each time and Windows loses about 250 bytes.

**Tray.** Windows has no function that lists the icons of its tray. Programs send theirs to the first window of the class `Shell_TrayWnd`, so `platform/tray` puts an invisible one in front of it. A thread of its own reads each message there and passes it on to the real tray, whose answer the program gets, so nothing is missing there when Brim ends or crashes. At the start it sends `TaskbarCreated`, after which programs announce their icons again. The real tray refuses an icon it has already, so a refused one is passed on again as a change; one that is refused then too is not shown. Programs are asked for their icons only when the taskbar has stopped coming to the front, which it does while bars reserve their space. Our own bars reserve their space through the same window, in memory that Windows shares only as a pointer within a process, so that request is translated. When Explorer puts its window in front, an event hook notices and ours takes the place back; no timer is needed. When Explorer ends, ours goes too until the new taskbar is there. Pictures are copied as they arrive, and one that a program sends again unchanged is no news. `platform/tray_table` reads the messages and knows no windows, so damaged ones can be tested. The rest has no automatic test, because it would change the tray of the PC.

**Strips.** Such a widget has a `TrayStrip` instead of a text to draw. The app says which part was used: an icon, whose program gets the click, or the arrow, which opens the panel. It does so when the button comes up, not down, because the menu that a program opens would take the release for a choice. The names appear in a tooltip of Windows, whose library is loaded at the first one.

**Reload.** A `Profile` owns everything that came from one version of the configuration: arena, Lua state and widgets. A reload fills a second one and switches over only if that worked. Windows and the renderer stay unless a setting they depend on changed. The main loop also waits for changes in the folder of the configuration, so watching it needs no thread or timer. If the file has a mistake at startup, the bar starts with the built-in configuration and shows the mistake.

**Scripts.** `script/runtime` adds to a Lua state what `script_open` does not have: modules, widget types and panels, timers, events, services and tasks. It belongs to the `Profile`. Its messages carry its number, never a pointer, so one that arrives after a reload is ignored. Widget types of scripts are ordinary `WidgetType`s: `config_load` reads them into `OwnType`, and `widgets/lua` serves them all. A script asks for a refresh by name; the app does that afterwards, so Lua is never called while it runs.

**Services.** Each source of Windows runs once in C, in `platform/service`, however many widgets, panels and scripts use it. It starts with the first use and ends with the last; a reload opens the new uses before it closes the old ones. Weather has no source there: scripts see the last answer to a `weather` widget, so they cause no requests.

**Waiting.** Lua stays on the main thread. `platform/task` waits for a program or a website on a thread of its own and posts a message; the runtime then calls Lua back with the result, so a second Lua state isn't needed. A program belongs to a Windows job, so what it started ends with it if it takes too long, or if Brim ends.

**Trust.** Modules have the same rights as `brim.lua`, including starting programs, and docs/modules.md says so. Neither may load DLLs. `brim.exec` takes arguments one by one and refuses batch files, whose arguments cannot be quoted safely.

## Layers

| Layer | Decides | Never |
| --- | --- | --- |
| Engine, C23 | How: windows, drawing, input, Windows services, threads, checking settings | Forces a look that can't be changed |
| Logic, Lua (`brim.lua`, `modules/`) | What: widgets and where they are, clicks, panels, overrides | Draws, or holds up the bar |
| Look, TOML (`themes/*.toml`) | Position, transparency, backdrop, colors, fonts, icons | Runs code |

**Order.** Built-in defaults, the theme, `brim.lua`, then `settings.toml`; the later one wins. Only Brim writes `settings.toml`, and only for what the user changed in a panel.

**Settings.** `script/settings` turns `settings.toml` into the last layer. Each entry has what `brim.lua` said when it was made; once that differs, the entry is dropped, so the file the user edits never seems to be ignored for good. Widgets of `brim.lua` can contain functions, so only their names and order are saved; those added in a panel are saved with their settings.

**Saving.** `brim.settings.set` only notes a change. The app then tries a reload with it, and writes the file if that worked, by replacing it as a whole. The window of the open panel stays: `popup_detach` ends the panel of the old script, `popup_attach` shows that of the new one. What the user selected, typed and scrolled is found again because the numbers of Lua items depend only on their names. While a slider is held, changes wait for a pause of 120 ms.

**Settings panel.** It is a module like any other, embedded from `examples/modules/settings.lua`, and can do nothing that others can't.
## Design rules

### One home for everything

- Search before writing, and extend what almost fits. The second use of some logic is the moment to share it.
- `examples/brim.lua`, `examples/modules/settings.lua` and `themes/*.toml` are embedded as the built-in configuration, settings panel and themes, so examples and defaults can't differ. Budgets live only in `budgets.json`, build flags only in `mate.c`.
- Use base.h before writing a helper. Add to `src/base` only what it lacks.
- The pipe code serves both our server and clients. A widget that talks to another program uses it too.

### Clean interfaces

- One header per module, with only what callers need. Everything else is `static`.
- Hide foreign types: no Direct2D or DirectWrite outside `render`, no Lua API outside `script`, `widgets` and `panels/lua.c`, no Clay outside `panels/layout.c`, no TOML parser outside `script/toml.c`, no WIC outside `platform/picture.c`, no UI Automation outside `platform/accessible.c`.
- Report failure through the return value. If the user can fix it, fill an `error` buffer with a sentence that names the setting.
- Whoever creates an object destroys it. Comments mark pointers that are not owned.

### IPC when another process needs it

- Inside the process, call functions. IPC is for other programs, including `brim msg`.
- One command per line, one JSON reply per line with `ok` first. Fields may be added, but not renamed or removed.
- Only the current user may connect. Every wait has a time limit, and input longer than its buffer is refused.

### Zero-copy

- Pass text as `String` views into the buffer it arrived in. Copy only when it has to outlive that buffer, once, into the arena of its new owner.
- Write replies directly into the buffer that is sent.
- Read JSON in place with `json_parse`: values are views, and only decoded text is copied, straight into the widget.
- Keep laid-out text (`Text`) until it changes; monitors share it.
- Views are read-only and not null-terminated. base.h functions that change their argument (`StrTrim`, `StrToUpper`, `StrToLower`) or copy (`StrSlice`, `StrSplit`) are not for views.

### Arenas

- Data that dies together lives in one arena: the profile arena until the next reload, the scratch arena until the end of the current step.
- Create and clear arenas with `arena_create` and `arena_clear`. In the asan build these give every allocation a block of its own; plain base.h arenas would hide small overflows.
- An arena ends the program when memory runs out, so check the size of anything that comes from outside first.
- `malloc` is for the exceptions: the Lua allocator, which has a cap, the TOML parser while it reads a file, objects in `render`, the entries of `app/pictures`, what exists only while a panel is open (`Layout`, `LuaPanel`), and what other threads or Windows hold on to: `Feed`, `Audio`, `Media`, `Notifications`, `Tray` and its pictures, the `TrayStrip` of a widget, `Weather`, `Picture`, `NetworkWatch`, `ForegroundWatch`, `Subscriber`, `Accessible`, `Service`, `Task`, `Runtime` and the requests of `launch` and `pipe_post`.

### Memory safety

- `test` runs with Zig's undefined-behavior checks. Zig has no AddressSanitizer runtime for Windows, so `asan` builds the same tests with LLVM Clang.
- Input from outside (configuration, IPC, files, other programs) needs a test with damaged data.
- Warnings are errors. Sizes are `size_t`, and lengths from outside are checked before arithmetic.
- Lua runs with a memory cap and a time limit on every call. Catching the error does not lift the limit, and `script_open` removes what could, or could end Brim or load a DLL. A function of C cannot be interrupted, so those that wait for other programs are missing too.

## Vendored code

| Library | Version | Used for |
| --- | --- | --- |
| [mate.h](https://github.com/TomasBorquez/mate.h) | 0.4.0 (`d4af359`) | Building only. Contains its own copy of base.h |
| [base.h](https://github.com/TomasBorquez/base.h) | 0.2.10 (`2f5da73`) | `String`, `S`, `StrEq`, `StrNewSize`, `Arena` |
| [Lua](https://www.lua.org) | 5.4.7 | Configuration, Lua widgets and panels |
| [Clay](https://github.com/nicbarker/clay) | 0.14 | Rows and columns of panels described in Lua. One header, no dependencies; writing our own layout with wrapping text would be more code to maintain |
| [tomlc17](https://github.com/cktan/tomlc17) | R261116 | Themes. Two files, no dependencies, passes the tests of the TOML project, and limits how deep a document may nest |
| [Oxygen Icons](https://invent.kde.org/frameworks/oxygen-icons) | `b99bfc9` | Icons of the theme `oxygen`: files beside the program, in `icons/oxygen`. No code |
| [Inter](https://github.com/rsms/inter), [Noto Emoji](https://github.com/googlefonts/noto-emoji), [Nerd Fonts](https://github.com/ryanoasis/nerd-fonts) | [NOTICE.md](fonts/NOTICE.md) | Fonts of the built-in themes, and one for text: files beside the program, in `fonts`, so that nobody has to install them. No code |

base.h calls itself experimental: read a function before using it for the first time. Known limits in this version:

- `Assert` works only in the file that defines `BASE_IMPLEMENTATION` (`src/base/text.c`).
- Its arenas don't guarantee alignment above 16 bytes.

Known limits of Clay 0.14, all handled in `panels/layout.c`:

- It reads one byte before a text that starts with a line break, so it never gets line breaks.
- It drops elements above its limit, and words that did not fit stay in its cache.
- It has one global context, so there can be only one `Layout`.
- With floats, its loops that share out room can run forever: a share too small to change a large size changes nothing, and they stop only when the rest is below 0.01. `build-support/clay/clay_double.h` compiles it with doubles instead, without changing it.

Don't edit vendored files. To update one, replace it, change this table and run `build.ps1 check`.
