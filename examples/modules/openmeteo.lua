-- The weather from Open-Meteo, made only of what every module can use. Brim has a widget `weather` that does more;
-- this one shows how to write your own. Copy it to %APPDATA%\brim\modules\openmeteo.lua, then in brim.lua:
--
--   require("openmeteo")
--   return { right = { { type = "openmeteo", place = "Berlin", display = "extended", clickable = true } } }
local brim = require("brim")

local KINDS = { -- The last code of each kind, as Open-Meteo numbers them
  { 1, "clear", "Clear" }, { 2, "partly", "Partly cloudy" }, { 3, "cloudy", "Overcast" }, { 48, "fog", "Fog" },
  { 67, "rain", "Rain" }, { 77, "snow", "Snow" }, { 82, "rain", "Showers" }, { 86, "snow", "Snow showers" },
  { 99, "thunder", "Thunderstorm" },
}
local ICONS = {
  waiting = "weather.unknown", clear = "weather.clear_day", partly = "weather.partly_day", cloudy = "weather.cloudy", fog = "weather.fog",
  rain = "weather.rain", snow = "weather.snow", thunder = "weather.thunder", offline = "error",
}

local EVERY, RETRY = 15 * 60, 60 -- Seconds
local reports = {}               -- What is known about each place
local latest                     -- The one that the panel shows

local function kind_of(code)
  for _, kind in ipairs(KINDS) do
    if code <= kind[1] then return kind[2], kind[3] end
  end
  return "cloudy", "Unknown"
end

local function round(number) return math.floor(number + 0.5) end

local function escape(text)
  return (text:gsub("[^%w%-%._~]", function(c) return ("%%%02X"):format(c:byte()) end))
end

-- Hands the answer to `use`. Everything that goes wrong ends in `report.failed`, and is tried again later.
local function ask(report, url, use)
  brim.fetch(url, function(result)
    local data = result.ok and brim.json(result.text)
    if not (data and use(data)) then
      brim.log("openmeteo:", report.place, result.error or "no usable answer")
      report.failed, report.due = true, os.time() + RETRY
      brim.after(RETRY, function() brim.refresh("openmeteo") end)
    end
    brim.refresh("openmeteo")
  end)
end

local function ask_forecast(report)
  ask(report, ("https://api.open-meteo.com/v1/forecast?latitude=%.2f&longitude=%.2f&timezone=auto&forecast_days=5"
    .. "&current=temperature_2m,weather_code&daily=weather_code,temperature_2m_max,temperature_2m_min")
    :format(report.latitude, report.longitude), function(data)
      if not (data.current and data.daily) then return false end
      report.temperature = round(data.current.temperature_2m)
      report.kind, report.condition = kind_of(data.current.weather_code)
      report.days = {}
      for i, date in ipairs(data.daily.time) do
        report.days[i] = { date = date, kind = kind_of(data.daily.weather_code[i]),
                           high = round(data.daily.temperature_2m_max[i]), low = round(data.daily.temperature_2m_min[i]) }
      end
      report.failed = false
      return true
    end)
end

local function ask_place(report)
  ask(report, "https://geocoding-api.open-meteo.com/v1/search?count=1&name=" .. escape(report.place), function(data)
    local town = data.results and data.results[1]
    if not town then return false end
    report.latitude, report.longitude, report.name = town.latitude, town.longitude, town.name
    ask_forecast(report)
    return true
  end)
end

brim.widget("openmeteo", {
  label = "Weather",
  panel = "openmeteo",
  interval = EVERY,
  settings = { place = "Berlin" },
  statuses = {
    { name = "waiting", icon = ICONS.waiting }, { name = "clear", icon = ICONS.clear },
    { name = "partly", icon = ICONS.partly }, { name = "cloudy", icon = ICONS.cloudy },
    { name = "fog", icon = ICONS.fog }, { name = "rain", icon = ICONS.rain }, { name = "snow", icon = ICONS.snow },
    { name = "thunder", icon = ICONS.thunder }, { name = "offline", icon = ICONS.offline, alert = true },
  },
  update = function(settings)
    local report = reports[settings.place] or { place = settings.place, due = 0 }
    reports[settings.place], latest = report, report
    if os.time() >= report.due then
      report.due = os.time() + EVERY - 5 -- Before the next update
      if report.latitude then ask_forecast(report) else ask_place(report) end
    end
    if not report.temperature then
      return { text = report.failed and "no weather" or "…", status = report.failed and "offline" or "waiting" }
    end
    local text = report.temperature .. "°"
    return { text = text, extended = text .. "  " .. report.condition, status = report.kind }
  end,
})

brim.panel("openmeteo", {
  width = 230,
  build = function()
    local items = { gap = 4, { text = latest and latest.name or "The weather is not known yet", style = "dim" } }
    for _, day in ipairs(latest and latest.days or {}) do
      items[#items + 1] = { row = true, gap = 10, label = ("%s: %s, %d to %d degrees"):format(day.date, day.kind, day.low, day.high),
        { text = day.date:sub(6), style = "dim", width = 50 }, { icon = ICONS[day.kind] },
        { width = "grow" }, { text = ("%d° / %d°"):format(day.high, day.low) } }
    end
    items[#items + 1] = { text = "Open-Meteo.com", icon = "globe",
                          on_click = function() brim.run("https://open-meteo.com"); return false end }
    return items
  end,
})
