-- A timer for work and breaks. Shows: timers that run only while they are needed, statuses with a warning, and a panel
-- with a progress bar, choices and a switch.
--
--   require("pomodoro")
--   return { right = { { type = "pomodoro", display = "extended", clickable = true, focus = 25, rest = 5 } } }
--
-- A left click opens the panel, a right click starts and pauses.
local brim = require("brim")

local minutes = { focus = 25, rest = 5 }
local chosen = {}              -- What the panel has changed; wins over the settings of the widget
local phase = "idle"           -- or "focus", "rest" and "over"
local after                    -- What comes when the time is over
local ends, paused = 0, nil    -- When the time is over, and the seconds that were left at a pause
local rounds, onward = 0, false
local timer

local function left() return paused or math.max(0, ends - os.time()) end
local function running() return (phase == "focus" or phase == "rest") and not paused end
local function clock(seconds) return ("%d:%02d"):format(seconds // 60, seconds % 60) end

local begin
local function tick()
  if running() and left() == 0 then
    if phase == "focus" then rounds = rounds + 1 end
    after = phase == "focus" and "rest" or "focus"
    if onward then begin(after) else phase = "over" end
  end
  if not running() and timer then -- Nothing to count, so nothing wakes the computer
    brim.cancel(timer)
    timer = nil
  end
  brim.refresh("pomodoro")
end

function begin(next_phase, seconds)
  phase, paused, ends = next_phase, nil, os.time() + (seconds or minutes[next_phase] * 60)
  timer = timer or brim.every(1, tick)
end

local function toggle()
  if running() then paused = left()
  elseif paused then begin(phase, paused)
  else begin(phase == "over" and after or "focus") end
  tick()
end

local function stop()
  phase, paused = "idle", nil
  tick()
end

local NAMES = { idle = "Ready", focus = "Focus", rest = "Break", over = "Time is over" }

brim.widget("pomodoro", {
  label = "Pomodoro",
  panel = "pomodoro",
  interval = 3600, -- `tick` refreshes it
  settings = { focus = 25, rest = 5 },
  statuses = {
    { name = "idle", icon = "\u{E768}" }, { name = "focus", icon = "\u{E916}" }, { name = "rest", icon = "\u{EC32}" },
    { name = "paused", icon = "\u{E769}" }, { name = "over", icon = "\u{EA8F}", alert = true },
  },
  update = function(settings)
    minutes.focus, minutes.rest = chosen.focus or settings.focus, chosen.rest or settings.rest
    if phase == "idle" then return { text = "Pomodoro", extended = minutes.focus .. " min", status = "idle" } end
    if phase == "over" then return { text = NAMES[after] .. "?", status = "over" } end
    return { text = clock(left()), status = paused and "paused" or phase, widest = "00:00" }
  end,
  on_click = toggle,
})

local function length(title, key)
  return { row = true, gap = 8, { text = title, width = 60, align = "left" },
    { choice = minutes[key], options = { 1, 5, 10, 15, 20, 25, 30, 45, 50, 60, 90 }, label = title .. " in minutes",
      width = "grow", on_change = function(value) chosen[key], minutes[key] = value, value; brim.refresh("pomodoro") end } }
end

brim.panel("pomodoro", {
  width = 240,
  build = function()
    local counting = phase == "focus" or phase == "rest"
    return {
      gap = 8,
      { row = true, { text = NAMES[phase] .. (paused and ", paused" or "") }, { width = "grow" },
        { text = counting and clock(left()) or "", style = "dim" } },
      { progress = counting and 1 - math.min(1, left() / (minutes[phase] * 60)) or 0, label = "Time that has passed" },
      { row = true, gap = 6,
        { id = "toggle", width = "grow", style = "accent", icon = running() and "\u{E769}" or "\u{E768}",
          text = running() and "Pause" or paused and "Go on" or "Start", on_click = toggle },
        { id = "stop", width = "grow", icon = "\u{E71A}", text = "Stop", on_click = stop } },
      length("Focus", "focus"),
      length("Break", "rest"),
      { toggle = onward, text = "Go on by itself", on_change = function(on) onward = on end },
      { text = rounds == 1 and "1 round so far" or rounds .. " rounds so far", style = "dim" },
    }
  end,
})
