-- An exchange rate, and a converter. Shows: an answer from the web as JSON, what to do without one, and an input that
-- changes the rest of the panel as you type.
--
--   require("currency")
--   return { right = { { type = "currency", from = "EUR", to = "USD", clickable = true } } }
--
-- The rates are those of the European Central Bank, once per working day, from https://frankfurter.dev.
local brim = require("brim")

local EVERY, RETRY = 6 * 3600, 300 -- Seconds
local COMMON = { "AUD", "BRL", "CAD", "CHF", "CNY", "CZK", "DKK", "EUR", "GBP", "HUF", "INR", "JPY", "KRW", "MXN", "NOK",
                 "NZD", "PLN", "SEK", "SGD", "TRY", "USD", "ZAR" }
local tables = {}                 -- What is known for each currency: `rates`, `date`, `failed` and `due`
local amount, from, to = "1", nil, nil

local function ask(base)
  local known = tables[base] or { due = 0 }
  tables[base] = known
  if os.time() < known.due then return known end
  known.due = os.time() + EVERY - 5
  brim.fetch("https://api.frankfurter.dev/v1/latest?base=" .. base, function(result)
    local data = result.ok and brim.json(result.text)
    if type(data) == "table" and type(data.rates) == "table" then
      known.rates, known.date, known.failed = data.rates, data.date, false
      known.rates[base] = 1
    else
      brim.log("currency:", base, result.error or "no usable answer")
      known.failed, known.due = true, os.time() + RETRY
      brim.after(RETRY, function() brim.refresh("currency") end)
    end
    brim.refresh("currency")
  end)
  return known
end

local function rate(base, target)
  local known = tables[base]
  return known and known.rates and known.rates[target]
end

brim.widget("currency", {
  label = "Exchange rate",
  panel = "currency",
  interval = EVERY,
  settings = { from = "EUR", to = "USD" },
  statuses = { { name = "known", icon = "\u{E8AB}" }, { name = "offline", icon = "\u{E783}", alert = true } },
  update = function(settings)
    from, to = from or settings.from, to or settings.to
    local known, value = ask(settings.from), rate(settings.from, settings.to)
    if not value then return { text = known.failed and "no rate" or "…", status = known.failed and "offline" or "known" } end
    return { text = ("%s/%s %.4g"):format(settings.from, settings.to, value), status = "known" }
  end,
})

brim.panel("currency", {
  width = 260,
  build = function()
    from, to = from or "EUR", to or "USD"
    local known, value = tables[from], rate(from, to)
    local number = tonumber((amount:gsub(",", ".")))
    local result = not number and "Not a number" or value and ("%.2f %s"):format(number * value, to)
      or known and known.failed and "No answer" or "…"
    return {
      gap = 8,
      { row = true, gap = 6,
        { id = "amount", input = amount, width = "grow", label = "Amount", on_change = function(text) amount = text end },
        { id = "from", choice = from, options = COMMON, width = 84, label = "From",
          on_change = function(code) from = code; ask(code) end } },
      { row = true, gap = 6,
        { text = result, width = "grow", align = "left" },
        { id = "to", choice = to, options = COMMON, width = 84, label = "To", on_change = function(code) to = code end } },
      { id = "swap", icon = "\u{E8AB}", text = "Swap", on_click = function() from, to = to, from; ask(from) end },
      { text = known and known.date and "European Central Bank, " .. known.date or "European Central Bank", style = "dim" },
    }
  end,
})
