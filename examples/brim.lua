-- Brim configuration. Brim reads it from %APPDATA%\brim\brim.lua; a change applies when you save it.
-- These are also the built-in defaults: anything you leave out keeps the value shown here.
-- A right click on a free part of the bar opens a panel for the most important ones. What you change there is saved in
-- settings.toml and wins, until you change the same setting here.
return {
  theme         = "default",    -- the look: "light", "system" (follows Windows), "nord", "catppuccin-latte",
                                -- "catppuccin-frappe", "catppuccin-macchiato", "catppuccin-mocha"; with other icons:
                                -- "fluent", "noto-emoji", "noto-color-emoji", "nerd-font", "oxygen"; or your own
                                -- file in the folder `themes` next to this one
  reserve_space = true,         -- maximized windows leave room for the bar
  auto_hide     = false,        -- true hides the bar until the pointer touches the edge; reserves no space
  taskbar       = "show",      -- "auto_hide" or "hidden" hides the taskbar of Windows while Brim runs
  gpu           = false,        -- true draws on the GPU, which takes over 40 MB more memory

  -- These come from the theme. Remove the dashes from a line to choose the value yourself:
  -- position   = "top",        -- or "bottom"
  -- height     = 32,           -- 16..200
  -- margin     = 0,            -- space around the bar: 0..100, or { left = 8, top = 8, right = 8, bottom = 0 },
                                -- where left and right may be up to 500
  -- padding    = 12,           -- space inside the bar, at both ends (0..100)
  -- spacing    = 16,           -- space between widgets
  -- radius     = 0,            -- rounds the corners of the bar (0..100); looks best with a margin
  -- backdrop   = "none",       -- what shows through the bar and its panels: "acrylic" and "glass" blur what is behind
                                -- them, with and without a tint; "mica" and "mica_alt" have the colors of the wallpaper.
                                -- Needs a background such as 60, and Windows 11. The corners are then 0, 4 or 8
  -- background = 90,           -- how opaque in percent, 0..100, in the color `base` of the theme. For another color:
                                -- a name, "#RRGGBB" or "#AARRGGBB"; "surface/90" makes it 90% opaque
  -- foreground = "text",       -- text and icons: "text" is from the theme. "#1A1A1A" is dark and "#FFFFFF" light, for a
                                -- transparent bar; then add panel = { foreground = "text" }, as panels are not
  -- hover      = "#26FFFFFF",  -- behind a widget that reacts to the mouse
  -- font       = { family = "Segoe UI", size = 13 }, -- "Inter" comes with Brim
  -- icons      = "theme",      -- those of the theme; or of another one: "fluent" (Windows), "noto-emoji",
                                -- "noto-color-emoji", "nerd-font", "oxygen". Or your own, as in a theme:
                                -- { font = "Symbols Nerd Font", power = "\u{F0425}", volume = { muted = "\u{F0581}" } }

  -- border     = "muted/40",   -- a frame around the bar; border_width = 1 is its thickness (0.5..10)
  -- panel      = { background = "base", foreground = "text", hover = "#26FFFFFF", accent = "accent",
  --                border = "muted/40", border_width = 1, radius = 8, control = "surface", focus = "accent" },
  -- For all widgets, or for those of one type; what a widget sets itself wins:
  -- styles     = { all = { padding = 8, radius = 5 }, cpu = { background = "surface" },
  --                volume = { muted = { foreground = "muted" } } },  -- while that is its status; see docs/themes.md

  -- Names for colors. Every theme has base, surface, text, muted, accent, red, orange, yellow, green,
  -- blue and purple; add your own or replace some:
  colors = {},

  -- Widget types:
  --   clock   format = strftime text, such as "%H:%M:%S"
  --   cpu     processor use: {percent}
  --   memory  {percent}, {used} and {total} in GB
  --   battery {percent}, {state}, {time} left; hidden without a battery
  --   volume  {level} is the percentage or "muted", {percent}. Click to mute, scroll to change it
  --   network {name} of the connection, {down} and {up} speed
  --   weather needs location = "Berlin", or latitude and longitude; units = "metric" or "imperial". {temperature},
  --           {feels}, {high}, {low}, {condition}, {rain}, {humidity}, {wind}, {place}.
  --           provider = "open-meteo" or "wttr.in", which needs no place
  --   title   {title} and {app} of the active window
  --   keyboard {code} such as "EN", or {name} of the layout. Click for the next one
  --   media   {title}, {artist}, {state}. Click: left plays or pauses, right next, middle previous
  --   notifications {count} of those that wait. Click to see them; hidden without any
  --   systray icons of the Windows tray, which you can click as there. show = "pinned" (those that Windows shows beside
  --           the clock; an arrow opens the others), "all" or "none"
  --   wmstack icon of the layout, and zones of WMStack; hidden while that is not running. format = text with
  --           {layout} (its name), {zones}, {title} and {mode}, such as "{zones}" (the default)
  --   button  only its icon and format; for on_click or a panel
  --   text    what `brimc set <name> <text>` sends; needs a name, and format is the first text
  --   lua     update = function that returns the text to show
  -- Every widget also takes:
  --   format      text with the fields in braces above, such as "CPU {percent}%"
  --   interval    time between updates in seconds (0.1 or more)
  --   monitor     "primary", "secondary" or a number such as 2; on all monitors without it
  --   name        for `brimc set` and `brimc subscribe`; without spaces
  --   icon        a name such as "power", which docs/themes.md lists, or characters of the icon font, such as "\u{E767}"
  --   image       a picture instead of the icon, such as "logo.svg" or "C:\\pictures\\cat.png"; image_size (8..200) and
  --               image_radius. "media:cover" is the cover of what is playing, for the type media
  --   label       what a screen reader says instead of the icon
  --   display     "telltale" shows only an icon that follows the status, "extended" that icon and more text
  --   clickable   true: a click opens the panel of the widget, such as a graph for cpu, memory and network
  --   icons       your own icons for the statuses, such as { offline = "\u{F384}" }; docs/widgets.md lists the statuses
  --   icon_font   the font of the icons, if it is not the one in `icons`
  --   alert       color of a status that needs attention, such as "offline"; "red" unless you set it
  --   foreground, background, border, border_width, padding (0..50), radius (of the corners)
  --   max_width   longer text ends in "…" (400)
  --   panel       opened by a left click: "calendar", "volume", "cpu", "memory", "network", "battery", "weather", "systray", "power",
  --               "settings" or one of your own
  --   on_click    function(button): "left", "right" or "middle"
  --   on_scroll   function(steps): above 0 for up
  -- brim.run(target, arguments) opens a program, file or address:
  --   on_click = function() brim.run("taskmgr.exe") end
  -- Files in the folder `modules` next to this one can add widget types: require("focus"). See docs/modules.md
  -- Panels of your own; docs/panels.md lists what an item can have:
  --   panels = { tools = { width = 200, build = function()
  --     return { { text = "Tools", style = "dim" },
  --              { icon = "calculator", text = "Calculator", on_click = function() brim.run("calc.exe") end } }
  --   end } },
  left = {
    { type = "lua", interval = 3600, update = function() return os.getenv("COMPUTERNAME") end },
    { type = "wmstack", format = "{zones}  {title}" },
  },
  center = {
    { type = "clock", format = "%a %d %b  %H:%M", panel = "calendar" },
  },
  right = {
    { type = "cpu", interval = 2 },
    { type = "button", icon = "settings", panel = "settings", label = "Settings" },
  },
}
