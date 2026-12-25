-- How long you have used each program since the bar was loaded. Shows: following the active window, and a panel that
-- draws bars and is built again while it is open. It stays in memory: nothing is written or sent.
--
--   require("screentime")
--   return { right = { { type = "screentime", display = "extended", clickable = true } } }
local brim = require("brim")

local CHECK = 60                       -- Seconds
local IGNORED = { LockApp = true, LogonUI = true }
local used, app, since = {}, nil, os.time()

local function count()
  local now = os.time()
  local passed = now - since
  -- `count` runs every minute, so a longer time was sleep. A clock that was set back counts for nothing.
  if app and passed > 0 and passed < 2 * CHECK then used[app] = (used[app] or 0) + passed end
  since = now
end

local function look()
  count()
  local window = brim.windows.get()
  app = window and not IGNORED[window.app] and window.app ~= "" and window.app or nil
end

local function total()
  local sum = 0
  for _, seconds in pairs(used) do sum = sum + seconds end
  return sum
end

local function duration(seconds)
  local minutes = seconds // 60
  return minutes < 60 and minutes .. " min" or ("%d h %02d"):format(minutes // 60, minutes % 60)
end

brim.on("windows", look)
brim.every(CHECK, function() look(); brim.refresh("screentime") end)
brim.after(1, look) -- The window that is active already

brim.widget("screentime", {
  label = "Screen time",
  panel = "screentime",
  interval = 3600, -- The timer refreshes it
  statuses = { { name = "counting", icon = "\u{E823}" } },
  update = function() return { text = duration(total()), widest = "00 h 00" } end,
})

brim.panel("screentime", {
  width = 260,
  interval = 5,
  build = function()
    look()
    local names, all = {}, total()
    for name in pairs(used) do names[#names + 1] = name end
    table.sort(names, function(a, b) return used[a] == used[b] and a < b or used[a] > used[b] end)
    local items = { gap = 6, { row = true, { text = "Screen time", style = "dim" }, { width = "grow" }, { text = duration(all) } } }
    for i = 1, math.min(#names, 8) do
      local name = names[i]
      items[#items + 1] = { gap = 2,
        { row = true, { text = name, align = "left" }, { width = "grow" }, { text = duration(used[name]), style = "dim" } },
        { progress = used[name] / all, label = name } }
    end
    if #names == 0 then items[2] = { text = "Nothing yet", style = "dim" } end
    items[#items + 1] = { id = "reset", icon = "\u{E72C}", text = "Start again", on_click = function()
      used, since = {}, os.time()
      brim.refresh("screentime")
    end }
    return items
  end,
})
