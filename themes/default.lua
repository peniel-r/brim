-- The look of Brim without another theme. Every theme starts from it, so a theme only has what differs.
return {
  -- Every built-in theme has these names, so a configuration that uses them suits all of them
  colors = {
    base = "#141A24", surface = "#263041", text = "#E6EDF3", muted = "#8B98A9", accent = "#7DD3FC",
    red = "#F87171", orange = "#FB923C", yellow = "#FBBF24", green = "#4ADE80", blue = "#60A5FA", purple = "#C084FC",
  },
  height     = 32,
  margin     = 0,
  padding    = 12,
  spacing    = 16,
  radius     = 0,
  blur       = false,
  background = "#E6141A24",
  foreground = "text",
  hover      = "#26FFFFFF",
  border_width = 1,
  panel      = { radius = 8, border_width = 1 },  -- its colors follow from those above
  font       = { family = "Segoe UI", size = 13, icons = "Segoe Fluent Icons" },
}
