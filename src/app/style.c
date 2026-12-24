#include "app/style.h"

constexpr float FRAME = 2;

static uint32_t system_color(int index) {
    COLORREF color = GetSysColor(index);
    return 0xFF000000 | (uint32_t)GetRValue(color) << 16 | (uint32_t)GetGValue(color) << 8 | GetBValue(color);
}

static bool contrast_is_on(void) {
    HIGHCONTRASTW contrast = { .cbSize = sizeof(contrast) };
    return SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(contrast), &contrast, 0) &&
           (contrast.dwFlags & HCF_HIGHCONTRASTON) != 0;
}

Style style_get(const Config *config) {
    if (contrast_is_on()) {
        return (Style){ .background = system_color(COLOR_WINDOW),
                        .foreground = system_color(COLOR_WINDOWTEXT),
                        .highlight  = system_color(COLOR_HIGHLIGHT),
                        .contrast   = true };
    }
    return (Style){ .background = config->background, .foreground = config->foreground, .highlight = config->hover };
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
