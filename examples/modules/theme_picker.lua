-- Tries themes with a click or the mouse wheel, and changes between two of them by day and night. Shows: a module that
-- changes the settings of the bar. They are saved in settings.toml, as from the panel `settings`.
--
--   local picker = require("theme_picker")
--   picker.schedule({ day = "parchment", night = "aurora", from = 7, to = 19 })    -- optional; hours
--   return { right = { { type = "theme_picker", display = "telltale", clickable = true } } }
--
-- With a schedule, the time decides: another theme that you choose stays only until the next check, within a minute.
local brim = require("brim")

local picker = {}

local function current() return brim.settings.get("theme") or "default" end

local function step(by)
  local names, at = brim.settings.choices("theme"), 1
  for i, name in ipairs(names) do
    if name == current() then at = i end
  end
  brim.settings.set("theme", names[(at - 1 + by) % #names + 1])
end

function picker.schedule(plan)
  local function check()
    local hour = os.date("*t").hour
    local day = hour >= plan.from and hour < plan.to
    if plan.to < plan.from then day = hour >= plan.from or hour < plan.to end
    local wanted = day and plan.day or plan.night
    if current() ~= wanted then brim.settings.set("theme", wanted) end
  end
  brim.after(1, check) -- The settings are known only after the configuration was read
  brim.every(60, check)
end

brim.widget("theme_picker", {
  label = "Theme",
  panel = "theme_picker",
  interval = 3600, -- A new theme loads the bar again anyway
  statuses = { { name = "theme", icon = "\u{E790}" } },
  update = current,
  on_click = function() step(1) end,
  on_scroll = function(steps) step(steps > 0 and -1 or 1) end,
})

brim.panel("theme_picker", {
  width = 220,
  build = function()
    local list = { scroll = 320, gap = 2 }
    for i, name in ipairs(brim.settings.choices("theme")) do
      list[i] = { id = name, text = name, align = "left", style = name == current() and "accent" or "normal",
                  on_click = function() brim.settings.set("theme", name) end }
    end
    return {
      gap = 8,
      { text = "Theme", style = "dim" },
      list,
      { id = "undo", icon = "\u{E7A7}", text = "As in brim.lua", on_click = function() brim.settings.set("theme", nil) end },
    }
  end,
})

return picker
