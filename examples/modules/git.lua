-- The branch of a Git folder and what has changed in it. Shows: a program that runs without holding up the bar, and a
-- list that is made from its output.
--
--   require("git")
--   return { right = { { type = "git", folder = "C:\\code\\project", display = "extended", clickable = true } } }
local brim = require("brim")

local EVERY = 15   -- Seconds
local reports = {} -- What is known about each folder
local latest       -- The one that the panel shows

-- The first line is "## main...origin/main [ahead 1, behind 2]", then one for each file, such as " M src/main.c"
local function read(report, text)
  report.files = {}
  for line in text:gmatch("[^\r\n]+") do
    local head = line:match("^## (.+)$")
    if head then
      report.branch = head:match("^No commits yet on (.+)$") or head:match("^(.-)%.%.%.") or head:match("^HEAD %(") and "detached"
        or head
      report.ahead, report.behind = tonumber(head:match("ahead (%d+)")) or 0, tonumber(head:match("behind (%d+)")) or 0
    else
      report.files[#report.files + 1] = { mark = line:sub(1, 2), name = line:sub(4) }
    end
  end
end

local function ask(report)
  if report.asked then return end
  report.asked = true
  brim.exec({ "git", "--no-optional-locks", "-c", "core.quotepath=off", "status", "--porcelain", "--branch",
              folder = report.folder, timeout = 10 }, function(result)
    report.asked, report.failed, report.due = false, not result.ok, os.time() + EVERY - 1
    if result.ok then read(report, result.text) end
    brim.refresh("git")
  end)
end

brim.widget("git", {
  label = "Git",
  panel = "git",
  interval = EVERY,
  settings = { folder = "" },
  statuses = {
    { name = "clean", icon = "\u{E73E}" }, { name = "changed", icon = "\u{E70F}" },
    { name = "failed", icon = "\u{E783}", alert = true },
  },
  update = function(settings)
    if settings.folder == "" then return { text = "git: set a folder", status = "failed" } end
    local report = reports[settings.folder] or { folder = settings.folder, due = 0 }
    reports[settings.folder], latest = report, report
    if os.time() >= report.due then ask(report) end
    if report.failed then return { text = "no repository", status = "failed" } end
    if not report.branch then return "…" end
    local text = report.branch
    if #report.files > 0 then text = text .. "  " .. #report.files end
    if report.ahead > 0 then text = text .. "  ↑" .. report.ahead end
    if report.behind > 0 then text = text .. "  ↓" .. report.behind end
    return { text = text, status = #report.files > 0 and "changed" or "clean" }
  end,
})

local KINDS = { M = "changed", A = "added", D = "deleted", R = "renamed", C = "copied", U = "conflict", ["?"] = "new" }
local COLORS = { added = "green", new = "green", deleted = "red", conflict = "red", renamed = "blue", changed = "yellow" }

brim.panel("git", {
  width = 320,
  build = function()
    if not (latest and latest.branch) then return { { text = "Nothing is known yet", style = "dim" } } end
    local list = { scroll = 260, gap = 2 }
    for i, file in ipairs(latest.files) do
      if i > 100 then
        list[i] = { text = ("and %d more"):format(#latest.files - 100), style = "dim" }
        break
      end
      local kind = KINDS[file.mark:match("[^ ]") or "M"] or "changed"
      list[i] = { row = true, gap = 8, { text = kind, width = 64, align = "left", foreground = COLORS[kind] },
                  { text = file.name, width = "grow", align = "left" } }
    end
    return {
      gap = 8,
      { icon = "\u{E8B7}", text = (latest.folder:match("[^\\/]+$") or latest.folder) .. ", " .. latest.branch, align = "left" },
      #latest.files > 0 and list or { text = "No changes", style = "dim" },
      { row = true, gap = 6,
        { width = "grow", icon = "\u{E72C}", text = "Look again", on_click = function() ask(latest) end },
        { width = "grow", icon = "\u{E838}", text = "Open folder",
          on_click = function() brim.run(latest.folder); return false end } },
    }
  end,
})
