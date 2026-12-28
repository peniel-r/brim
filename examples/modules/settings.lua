-- The panel `settings`. Brim has it built in: a right click on a free part of the bar opens it, and so does a widget
-- with panel = "settings". What it changes is saved in settings.toml, never in brim.lua.
--
-- It is an ordinary module. To change it, copy it to %APPDATA%\brim\modules\settings.lua, which replaces this one.
local brim = require("brim")
local settings = brim.settings

local SIDES = { "left", "center", "right" }
local TITLES = { left = "Left", center = "Center", right = "Right" }
local BACKDROPS = { none = "None", acrylic = "Acrylic", glass = "Glass", mica = "Mica", mica_alt = "Mica, stronger" }
local ICON_SETS = { theme = "From the theme", fluent = "Windows", ["noto-emoji"] = "Noto Emoji",
                    ["noto-color-emoji"] = "Noto Emoji, colored", ["nerd-font"] = "Nerd Font", oxygen = "Oxygen" }
local TEXT_COLORS = { text = "From the theme", ["#FFFFFF"] = "Light", ["#1A1A1A"] = "Dark" }
local UP, DOWN, REMOVE, UNDO = "up", "down", "close", "undo"
local SEE_THROUGH = 0.8 -- Above it, a backdrop can hardly be seen

local function choose(key, title, names, on_change)
  local options, current = {}, settings.get(key)
  for i, value in ipairs(settings.choices(key)) do
    local own = type(value) == "table" -- Icons that brim.lua lists one by one
    options[i] = { value = value, text = own and "Those in brim.lua" or names and names[value] or value }
    if own and type(current) == "table" then current = value end -- Tables are the same only if they are one
  end
  return { row = true, gap = 8,
    { text = title, width = 110, align = "left" },
    { id = key, width = "grow", label = title, options = options, choice = current,
      on_change = on_change or function(value) settings.set(key, value) end } }
end

-- The color of the text on the bar must suit the wallpaper if the bar is transparent. Panels have the background of the
-- theme, so they keep its text.
local function set_text_color(color)
  settings.set("foreground", color)
  settings.set("panel.foreground", nil)
  if color == "text" or settings.get("panel.foreground") then return end
  for _, key in ipairs(settings.changed()) do
    if key == "foreground" then settings.set("panel.foreground", "text") end
  end
end

-- 0 to 1. The background is a percentage, "#AARRGGBB", or a color with a percentage after a slash.
local function opacity()
  local value = settings.get("background")
  if type(value) == "number" then return value / 100 end
  local text = tostring(value)
  local alpha, percent = text:match("^#(%x%x)%x%x%x%x%x%x$"), text:match("/(%d+)$")
  return percent and tonumber(percent) / 100 or alpha and tonumber(alpha, 16) / 255 or 1
end

-- Widgets. Those of brim.lua are texts with their names; those added here are tables with their settings.

-- The panels that a new button can open, and its icon
local PANELS = {
  { value = "calendar", text = "Calendar" }, { value = "volume", text = "Volume" },
  { value = "network", text = "Network" }, { value = "weather", text = "Weather" },
  { value = "settings", text = "Settings" }, { value = "power", text = "Power" },
}
local ICONS = { calendar = "calendar", volume = "speaker", network = "network.ethernet", weather = "weather.cloudy",
                settings = "settings", power = "power" }
-- What to ask for before a widget can be added. `make` returns it, or nil and what is missing.
local FORMS = {
  weather = {
    { key = "location", title = "Town", placeholder = "By your IP address" },
    { key = "units", title = "Units", value = "metric",
      options = { { value = "metric", text = "°C" }, { value = "imperial", text = "°F" } } },
    make = function(values)
      local named = values.location:find("%S") ~= nil
      return { type = "weather", location = named and values.location or nil, provider = not named and "wttr.in" or nil,
               units = values.units, display = "extended", clickable = true }
    end,
  },
  button = {
    { key = "panel", title = "Opens", value = "power", options = PANELS },
    { key = "format", title = "Text", placeholder = "Only an icon" },
    make = function(values)
      return { type = "button", panel = values.panel, icon = ICONS[values.panel],
               format = values.format ~= "" and values.format or nil }
    end,
  },
  text = {
    { key = "name", title = "Name", placeholder = "For brimc set" },
    { key = "format", title = "First text", value = "…" },
    make = function(values)
      if not values.name:find("^%S+$") then return nil, "The name must be one word" end
      return { type = "text", name = values.name, format = values.format }
    end,
  },
}
local form -- The one that is open: `side`, `type`, `values` and perhaps `problem`

local function insert(side, widget)
  local widgets = settings.get("widgets")
  table.insert(widgets[side], widget)
  settings.set("widgets", widgets)
  form = nil
end

-- Beyond the end of a side comes the next side
local function move(s, i, step)
  local widgets = settings.get("widgets")
  local list = widgets[SIDES[s]]
  local to = i + step
  if to >= 1 and to <= #list then
    list[i], list[to] = list[to], list[i]
  else
    local next_list = widgets[SIDES[s + step]]
    if not next_list then return end
    table.insert(next_list, step > 0 and 1 or #next_list + 1, table.remove(list, i))
  end
  settings.set("widgets", widgets)
end

local function remove(s, i)
  local widgets = settings.get("widgets")
  table.remove(widgets[SIDES[s]], i)
  settings.set("widgets", widgets)
end

local function title_of(widget, titles)
  if type(widget) == "string" then return titles[widget] or widget end
  local detail = widget.location or widget.name or widget.panel
  return detail and ("%s (%s)"):format(widget.type, detail) or widget.type
end

-- `id` follows the widget when it moves, so the keyboard stays on the button
local function widget_row(s, i, id, title)
  local function button(name, icon, label, action)
    return { id = name .. " " .. id, icon = icon, label = label .. " " .. title, on_click = action }
  end
  return { row = true, gap = 2,
    { text = title, width = "grow", align = "left" },
    button("up", UP, "Move up", function() move(s, i, -1) end),
    button("down", DOWN, "Move down", function() move(s, i, 1) end),
    button("remove", REMOVE, "Remove", function() remove(s, i) end) }
end

local function open_form(side, kind)
  form = { side = side, type = kind, values = {} }
  for _, field in ipairs(FORMS[kind]) do form.values[field.key] = field.value or "" end
end

local function add_form(items)
  local values = form.values
  local function finish()
    local widget, problem = FORMS[form.type].make(values)
    if widget then insert(form.side, widget) else form.problem = problem end
  end
  for _, field in ipairs(FORMS[form.type]) do
    local control = { id = "form " .. form.type .. field.key, width = "grow", label = field.title,
                      placeholder = field.placeholder, on_change = function(value) values[field.key] = value end }
    if field.options then
      control.options, control.choice = field.options, values[field.key]
    else
      control.input = values[field.key]
      control.on_submit = function(text) values[field.key] = text; finish() end
    end
    items[#items + 1] = { row = true, gap = 8, { text = field.title, width = 110, align = "left" }, control }
  end
  if form.problem then items[#items + 1] = { text = form.problem, foreground = "red" } end
  items[#items + 1] = { row = true, gap = 8,
    { id = "form add", text = "Add " .. form.type, width = "grow", style = "accent", on_click = finish },
    { id = "form cancel", text = "Cancel", width = "grow", on_click = function() form = nil end } }
end

local function add_widgets(items)
  local widgets, titles, used, seen, choices = settings.get("widgets"), {}, {}, {}, {}
  for _, side in ipairs(SIDES) do
    for _, widget in ipairs(widgets[side]) do
      if type(widget) == "string" then used[widget] = true end
    end
  end
  for _, choice in ipairs(settings.choices("widgets")) do
    if choice.needs_more then
      if FORMS[choice.value] then choices[#choices + 1] = { value = { choice.value }, text = "New " .. choice.text } end
    else
      titles[choice.value] = choice.text
      if not used[choice.value] then choices[#choices + 1] = choice end
    end
  end
  for s, side in ipairs(SIDES) do
    items[#items + 1] = { text = TITLES[side], style = "dim" }
    for i, widget in ipairs(widgets[side]) do
      local title = title_of(widget, titles)
      local id = type(widget) == "string" and widget or "new " .. title
      seen[id] = (seen[id] or 0) + 1
      if seen[id] > 1 then id = id .. " " .. seen[id] end
      items[#items + 1] = widget_row(s, i, id, title)
    end
    if form and form.side == side then
      add_form(items)
    else
      items[#items + 1] = { id = "add " .. side, options = choices, placeholder = "Add a widget",
                            label = "Add a widget: " .. TITLES[side],
                            on_change = function(value)
                              if type(value) == "table" then open_form(side, value[1]) else insert(side, value) end
                            end }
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
      choose("icons", "Icons", ICON_SETS),
      choose("foreground", "Text and icons", TEXT_COLORS, set_text_color),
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
