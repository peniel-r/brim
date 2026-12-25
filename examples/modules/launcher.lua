-- Starts programs: type a part of the name and press Enter. Shows: a panel without a widget, which a hotkey can open, and
-- a module that brim.lua sets up.
--
--   local launcher = require("launcher")
--   launcher.add("Projects", "C:\\code", "\u{E8B7}")        -- a program, file, folder or address
--   return { left = { { type = "button", icon = "\u{E721}", panel = "launcher", label = "Start a program" } } }
--
-- For a hotkey, make a shortcut to `brimc.exe panel launcher`.
local brim = require("brim")

local SEARCH = "https://duckduckgo.com/?q=" -- For what is not in the list
local SHOWN = 8
local entries, typed = {}, ""
local launcher = {}

function launcher.add(name, target, icon, arguments)
  entries[#entries + 1] = { name = name, target = target, icon = icon or "\u{E756}", arguments = arguments }
end

function launcher.clear() entries = {} end -- To begin with an empty list

launcher.add("Terminal", "wt.exe", "\u{E756}")
launcher.add("Files", "explorer.exe", "\u{E8B7}")
launcher.add("Notepad", "notepad.exe", "\u{E70F}")
launcher.add("Calculator", "calc.exe", "\u{E8EF}")
launcher.add("Task Manager", "taskmgr.exe", "\u{E9D9}")
launcher.add("Settings", "ms-settings:", "\u{E713}")
launcher.add("Snipping Tool", "ms-screenclip:", "\u{E8C6}")
launcher.add("Downloads", "shell:Downloads", "\u{E896}")

-- Names that begin with the text come first, then those that have it elsewhere
local function matches()
  local text, first, later = typed:lower():match("^%s*(.-)%s*$"), {}, {}
  for _, entry in ipairs(entries) do
    local at = entry.name:lower():find(text, 1, true)
    if at then table.insert(at == 1 and first or later, entry) end
  end
  return table.move(later, 1, #later, #first + 1, first)
end

local function start(entry)
  if entry then
    brim.run(entry.target, entry.arguments)
  elseif typed:find("%S") then
    brim.run(SEARCH .. typed:gsub("[^%w]", function(c) return ("%%%02X"):format(c:byte()) end))
  end
  typed = ""
  return false -- Closes the panel
end

brim.panel("launcher", {
  width = 280,
  build = function()
    local found = matches()
    local items = {
      gap = 4,
      { id = "search", input = typed, placeholder = "Start…", label = "Name of a program",
        on_change = function(text) typed = text end, on_submit = function() return start(found[1]) end },
    }
    for i = 1, math.min(#found, SHOWN) do
      items[#items + 1] = { id = found[i].name, icon = found[i].icon, text = found[i].name,
                            style = i == 1 and typed ~= "" and "accent" or "normal",
                            on_click = function() return start(found[i]) end }
    end
    if #found == 0 then
      items[#items + 1] = { id = "web", icon = "\u{E774}", text = "Search the web", style = "accent",
                            on_click = function() return start() end }
    end
    return items
  end,
})

return launcher
