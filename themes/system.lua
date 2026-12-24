-- Follows Windows: light or dark, and the accent color. `windows` is there for every theme.
local dark = windows.dark
local colors = dark and {
  base = "#202020", surface = "#383838", text = "#FFFFFF", muted = "#A0A0A0",
} or {
  base = "#F3F3F3", surface = "#DCDCDC", text = "#1A1A1A", muted = "#616161",
  red = "#B91C1C", orange = "#C2410C", yellow = "#A16207", green = "#15803D", blue = "#1D4ED8", purple = "#7E22CE",
}
colors.accent = windows.accent
return {
  colors     = colors,
  background = "base/92",
  hover      = dark and "#1FFFFFFF" or "#14000000",
  panel      = { accent = "accent", border = "muted/40" },
}
