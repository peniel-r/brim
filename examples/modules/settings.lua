-- The panel `settings`. Brim has it built in: a right click on a free part of the bar opens it, and so does a widget
-- with panel = "settings". What it changes is saved in settings.toml, never in brim.lua.
--
-- It is an ordinary module. To change it, copy it to %APPDATA%\brim\modules\settings.lua, which replaces this one.
local brim = require("brim")
local settings = brim.settings

local SIDES = { "left", "center", "right" }
local TITLES = { left = "Left", center = "Center", right = "Right" }
local BACKDROPS = { none = "None", acrylic = "Acrylic", glass = "Glass", mica = "Mica", mica_alt = "Mica, stronger" }
local UP, DOWN, REMOVE, UNDO = "\u{E70E}", "\u{E70D}", "\u{E711}", "\u{E7A7}"
local SEE_THROUGH = 0.8 -- Above it, a backdrop can hardly be seen

local function choose(key, title, names)
  local options = {}
  for i, value in ipairs(settings.choices(key)) do
    options[i] = { value = value, text = names and names[value] or value }
  end
  return { row = true, gap = 8,
    { text = title, width = 110, align = "left" },
    { id = key, width = "grow", label = title, options = options, choice = settings.get(key),
      on_change = function(value) settings.set(key, value) end } }
end

-- 0 to 1. The background is a percentage, "#AARRGGBB", or a color with a percentage after a slash.
local function opacity()
  local value = settings.get("background")
  if type(value) == "number" then return value / 100 end
  local text = tostring(value)
  local alpha, percent = text:match("^#(%x%x)%x%x%x%x%x%x$"), text:match("/(%d+)$")
  return percent and tonumber(percent) / 100 or alpha and tonumber(alpha, 16) / 255 or 1
end

-- Widgets

local function find(widgets, name)
  for s, side in ipairs(SIDES) do
    for i, other in ipairs(widgets[side]) do
      if other == name then return s, i end
    end
  end
end

-- Beyond the end of a side comes the next side
local function move(name, step)
  local widgets = settings.get("widgets")
  local s, i = find(widgets, name)
  local list = widgets[SIDES[s]]
  local to = i + step
  if to >= 1 and to <= #list then
    list[i], list[to] = list[to], list[i]
  else
    local next_list = widgets[SIDES[s + step]]
    if not next_list then return end
    table.remove(list, i)
    table.insert(next_list, step > 0 and 1 or #next_list + 1, name)
  end
  settings.set("widgets", widgets)
end

local function remove(name)
  local widgets = settings.get("widgets")
  local s, i = find(widgets, name)
  table.remove(widgets[SIDES[s]], i)
  settings.set("widgets", widgets)
end

local function add(side, name)
  local widgets = settings.get("widgets")
  table.insert(widgets[side], name)
  settings.set("widgets", widgets)
end

local function widget_row(name, title)
  local function button(id, icon, label, action)
    return { id = id .. " " .. name, icon = icon, label = label .. " " .. title, on_click = action }
  end
  return { row = true, gap = 2,
    { text = title, width = "grow", align = "left" },
    button("up", UP, "Move up", function() move(name, -1) end),
    button("down", DOWN, "Move down", function() move(name, 1) end),
    button("remove", REMOVE, "Remove", function() remove(name) end) }
end

local function add_widgets(items)
  local widgets, titles, unused = settings.get("widgets"), {}, {}
  for _, choice in ipairs(settings.choices("widgets")) do
    titles[choice.value] = choice.text
    if not find(widgets, choice.value) then unused[#unused + 1] = choice end
  end
  for _, side in ipairs(SIDES) do
    items[#items + 1] = { text = TITLES[side], style = "dim" }
    for _, name in ipairs(widgets[side]) do items[#items + 1] = widget_row(name, titles[name] or name) end
    if #unused > 0 then
      items[#items + 1] = { id = "add " .. side, options = unused, placeholder = "Add a widget",
                            label = "Add a widget: " .. TITLES[side],
                            on_change = function(name) add(side, name) end }
    end
  end
end

local function undo()
  for _, key in ipairs(settings.changed()) do settings.set(key, nil) end
end

brim.panel("settings", {
  width = 320,
  build = function()
    local level = opacity()
    local items = {
      id = "all", scroll = 460, gap = 6,
      { text = "Look", style = "dim" },
      choose("theme", "Theme"),
      choose("position", "Position", { top = "Top", bottom = "Bottom" }),
      choose("backdrop", "Backdrop", BACKDROPS),
      { row = true, gap = 8,
        { text = "Opacity", width = 110, align = "left" },
        { id = "opacity", width = "grow", slider = level, label = "Opacity",
          on_change = function(value) settings.set("background", math.floor(value * 100 + 0.5)) end },
        { text = ("%d%%"):format(math.floor(level * 100 + 0.5)), width = 44, align = "right" } },
    }
    if settings.get("backdrop") ~= "none" and level > SEE_THROUGH then
      items[#items + 1] = { text = "Lower the opacity to see the backdrop", style = "dim" }
    end
    items[#items + 1] = { row = true, gap = 8,
      { text = "Hide automatically", width = "grow", align = "left" },
      { id = "auto_hide", toggle = settings.get("auto_hide"), label = "Hide automatically",
        on_change = function(on) settings.set("auto_hide", on) end } }
    add_widgets(items)
    if #settings.changed() > 0 then
      items[#items + 1] = { id = "undo", icon = UNDO, text = "Undo all changes", on_click = undo }
    end
    return items
  end,
})
