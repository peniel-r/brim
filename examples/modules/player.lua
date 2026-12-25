-- What is playing, with its cover and volume. Shows: news from Windows instead of asking again and again, pictures, and
-- a panel that follows the song while it is open.
--
--   require("player")
--   return { center = { { type = "player", display = "extended", clickable = true, max_width = 300 } } }
--
-- With `cover = true`, the bar shows the cover too, instead of whether it plays.
--
-- A left click opens the panel, a right click plays or pauses, and the mouse wheel changes the volume.
local brim = require("brim")

local function volume(level)
  brim.audio.set({ level = math.max(0, math.min(1, level)), muted = false })
end

brim.widget("player", {
  label = "Now playing",
  panel = "player",
  interval = 3600, -- `brim.on` refreshes it
  animated = true,
  settings = { cover = false },
  statuses = { { name = "paused", icon = "\u{E769}" }, { name = "playing", icon = "\u{E768}" } },
  update = function(settings)
    local song = brim.media.get()
    if not song then return "" end -- Hidden
    local text = song.title
    if (song.artist or "") ~= "" then text = text .. "  ·  " .. song.artist end
    return { text = song.title, extended = text, status = song.playing and "playing" or "paused",
      image = settings.cover and brim.media.cover() or nil }
  end,
  on_click = function() brim.media.send("toggle") end,
  on_scroll = function(steps)
    local audio = brim.audio.get()
    if audio then volume(audio.level + steps * 0.02) end
  end,
})

local function news() brim.refresh("player") end
brim.on("media", news)
brim.on("audio", news)

local function button(icon, label, command, style)
  return { width = "grow", icon = icon, label = label, style = style, on_click = function() brim.media.send(command) end }
end

brim.panel("player", {
  width = 280,
  build = function()
    local song, audio = brim.media.get(), brim.audio.get()
    local items = { gap = 8 }
    if song then
      local about = { width = "grow", { text = song.title, align = "left" },
        { text = song.artist, style = "dim", align = "left" } }
      local cover = brim.media.cover() -- Not every program has one
      items[#items + 1] = cover and { row = true, gap = 12,
        { image = cover, image_size = 80, image_radius = 6, label = "Cover" }, about } or about
      items[#items + 1] = { row = true, gap = 6,
        button("\u{E892}", "Previous", "previous"),
        button(song.playing and "\u{E769}" or "\u{E768}", song.playing and "Pause" or "Play", "toggle", "accent"),
        button("\u{E893}", "Next", "next") }
    else
      items[#items + 1] = { text = "Nothing is playing", style = "dim" }
    end
    if audio then
      items[#items + 1] = { row = true, gap = 8,
        { icon = audio.muted and "\u{E74F}" or "\u{E767}", label = audio.muted and "Unmute" or "Mute",
          on_click = function() brim.audio.set({ muted = not audio.muted }) end },
        { slider = audio.level, width = "grow", label = "Volume", on_change = volume },
        { text = ("%d%%"):format(math.floor(audio.level * 100 + 0.5)), width = 40, align = "right" } }
    end
    return items
  end,
})
