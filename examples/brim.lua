-- Brim configuration. Brim reads it from %APPDATA%\brim\brim.lua; run `brim msg reload` after a change.
-- These are also the built-in defaults: anything you leave out keeps the value shown here.
return {
  height        = 32,           -- 16..200
  padding       = 12,           -- space at both ends
  spacing       = 16,           -- space between widgets
  reserve_space = true,         -- maximized windows leave room for the bar
  gpu           = false,        -- true draws on the GPU, which takes over 40 MB more memory
  background    = "#E6141A24",  -- "#RRGGBB" or "#AARRGGBB"
  foreground    = "#E6EDF3",
  font          = { family = "Segoe UI", size = 13 },

  -- Widget types:
  --   clock   format = strftime text, such as "%H:%M:%S"
  --   cpu     processor use
  --   wmstack layout and zones of WMStack; hidden while that is not running. format = text with
  --           {layout}, {zones}, {title} and {mode}, such as "{layout}  {zones}" (the default)
  --   lua     update = function that returns the text to show
  -- `interval` is the time between updates in seconds (0.1 or more).
  left = {
    { type = "lua", interval = 3600, update = function() return os.getenv("COMPUTERNAME") end },
    { type = "wmstack", format = "{layout}  {zones}  {title}" },
  },
  center = {
    { type = "clock", format = "%a %d %b  %H:%M" },
  },
  right = {
    { type = "cpu", interval = 2 },
  },
}
