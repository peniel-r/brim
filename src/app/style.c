#include "app/style.h"

constexpr float FRAME = 2;

static uint32_t either(uint32_t color, uint32_t otherwise) {
    return color != 0 ? color : otherwise;
}

static uint32_t system_color(int index) {
    COLORREF color = GetSysColor(index);
    return 0xFF000000 | (uint32_t)GetRValue(color) << 16 | (uint32_t)GetGValue(color) << 8 | GetBValue(color);
}

static bool contrast_is_on(void) {
    HIGHCONTRASTW contrast = { .cbSize = sizeof(contrast) };
    return SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(contrast), &contrast, 0) &&
           (contrast.dwFlags & HCF_HIGHCONTRASTON) != 0;
}

// Adapts it to what Windows wants and is able to do
static Style finish(Style style) {
    if (contrast_is_on()) {
        style.backdrop   = BACKDROP_NONE;
        style.contrast   = true;
        style.background = system_color(COLOR_WINDOW);
        style.foreground = system_color(COLOR_WINDOWTEXT);
        style.highlight  = system_color(COLOR_HIGHLIGHT);
        style.accent     = style.foreground;
        style.control    = style.background;
        style.focus      = style.highlight;
        style.border     = style.border != 0 ? style.foreground : 0;
    }
    style.backdrop = backdrop_available() ? style.backdrop : BACKDROP_NONE;
    style.radius   = style.backdrop != BACKDROP_NONE ? backdrop_radius(style.radius) : style.radius;
    return style;
}

Style style_bar(const Config *config) {
    return finish((Style){ .background   = config->background,
                           .foreground   = config->foreground,
                           .highlight    = config->hover,
                           .accent       = either(config->panel.accent, config->foreground),
                           .border       = config->border,
                           .border_width = config->border_width,
                           .radius       = config->radius,
                           .backdrop     = config->backdrop });
}

Style style_panel(const Config *config) {
    const PanelLook *look       = &config->panel;
    uint32_t         foreground = either(look->foreground, config->foreground);
    uint32_t         accent     = either(look->accent, foreground);
    Style            style = finish((Style){ .background = either(look->background, config->background),
                                             .foreground = foreground,
                                             .highlight  = either(look->hover, config->hover),
                                             .accent     = accent,
                                             .control    = either(look->control, color_with_opacity(foreground, 0.1f)),
                                             .focus      = either(look->focus, accent),
                                             .border     = either(look->border, color_with_opacity(foreground, 0.2f)),
                                             .border_width = look->border_width,
                                             .radius       = look->radius,
                                             .backdrop     = config->backdrop });
    style.background |= style.backdrop != BACKDROP_NONE ? 0 : 0xFF000000;
    return style;
}

Backdrop style_backdrop(const Style *style) {
    uint32_t color = style->background;
    uint32_t light = (color >> 16 & 0xFF) * 3 + (color >> 8 & 0xFF) * 6 + (color & 0xFF); // Ten times the brightness
    return (Backdrop){ .kind = style->backdrop, .dark = light < 1280, .radius = style->radius };
}
uint32_t style_own(const Style *style, uint32_t own, uint32_t otherwise) {
    return own == 0 || style->contrast ? otherwise : own;
}

uint32_t style_faded(const Style *style, uint32_t color, float opacity) {
    return style->contrast ? color : color_with_opacity(color, opacity);
}

void style_highlight(const Style *style, Surface *surface, float x, float y, float width, float height, float radius,
                     uint32_t under) {
    surface_fill(surface, x, y, width, height, radius, style->highlight);
    if (style->contrast) {
        surface_fill(surface, x + FRAME, y + FRAME, width - 2 * FRAME, height - 2 * FRAME,
                     radius > FRAME ? radius - FRAME : 0, under);
    }
}
