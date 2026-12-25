-- A list of tasks. Shows: an input, check boxes, an area that scrolls, and a file that keeps the tasks.
--
--   require("todo")
--   return { right = { { type = "todo", display = "extended", clickable = true } } }
--
-- The tasks are in %APPDATA%\brim\todo.md, which other programs may change as well. `brimc panel todo` opens the panel
-- from a hotkey.
local brim = require("brim")

local FILE = (os.getenv("APPDATA") or ".") .. "\\brim\\todo.md"
local tasks = {}

local function load()
  tasks = {}
  local file = io.open(FILE, "r")
  if not file then return end -- Nothing was saved yet
  for line in file:lines() do
    local mark, text = line:match("^%- %[(.)%] (.+)$")
    if mark then tasks[#tasks + 1] = { text = text, done = mark ~= " " } end
  end
  file:close()
end

local function save()
  local file, problem = io.open(FILE, "w")
  if not file then return brim.log("todo:", problem) end
  for _, task in ipairs(tasks) do file:write("- [", task.done and "x" or " ", "] ", task.text, "\n") end
  file:close()
  brim.refresh("todo")
end

-- The file is read again first, because it may have changed since the panel was built
local function mark(index, text, done)
  load()
  if tasks[index] and tasks[index].text == text then tasks[index].done = done end
  save()
end

local function open_tasks()
  local count = 0
  for _, task in ipairs(tasks) do count = count + (task.done and 0 or 1) end
  return count
end

brim.widget("todo", {
  label = "Tasks",
  panel = "todo",
  interval = 60, -- For changes by other programs
  statuses = { { name = "done", icon = "\u{E73E}" }, { name = "open", icon = "\u{E9D5}" } },
  update = function()
    load()
    local count = open_tasks()
    return { text = count == 1 and "1 task" or count .. " tasks", extended = tostring(count),
             status = count > 0 and "open" or "done" }
  end,
})

brim.panel("todo", {
  width = 280,
  build = function()
    local list = { scroll = 260, gap = 2 }
    for i, task in ipairs(tasks) do
      list[i] = { id = "task " .. i, check = task.done, text = task.text, style = task.done and "dim" or "normal",
                  on_change = function(done) mark(i, task.text, done) end }
    end
    local items = {
      gap = 8,
      { id = "new", input = "", placeholder = "New task", label = "New task", on_submit = function(text)
        text = text:match("^%s*(.-)%s*$")
        if text ~= "" then
          load() -- It may have changed since
          table.insert(tasks, 1, { text = text, done = false })
          save()
        end
      end },
      #tasks > 0 and list or { text = "Nothing to do", style = "dim" },
    }
    if open_tasks() < #tasks then
      items[#items + 1] = { id = "clear", icon = "\u{E74D}", text = "Remove what is done", on_click = function()
        for i = #tasks, 1, -1 do
          if tasks[i].done then table.remove(tasks, i) end
        end
        save()
      end }
    end
    return items
  end,
})
