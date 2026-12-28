#ifndef BRIM_RENDER_H
#define BRIM_RENDER_H

#include <stddef.h>
#include <stdint.h>
#include <windows.h>

// The only door to Direct2D, DirectWrite and DirectComposition. Sizes and positions are in
// device-independent pixels (1/96 inch) unless a name ends in _px. Colors are 0xAARRGGBB.
// Use it from one thread. Destroy texts, images and surfaces before their renderer.

#ifdef __cplusplus
extern "C" {
#endif

static inline uint32_t color_with_opacity(uint32_t color, float opacity) {
    return (color & 0xFFFFFF) | (uint32_t)((float)(color >> 24) * opacity) << 24;
}

// The course of every animation: starts fast and slows down. `t` and the result go from 0 to 1.
static inline float ease_out(float t) {
    float left = t < 0 ? 1 : t < 1 ? 1 - t : 0;
    return 1 - left * left * left;
}

typedef struct Renderer Renderer; // The device and the font, shared by all windows
typedef struct Surface  Surface;  // What one window shows
typedef struct Text     Text;     // Text that is already laid out, so a redraw does not repeat that
typedef struct Image    Image;    // A picture in the size it is shown in

typedef struct {
    const wchar_t *font_family;
    float          font_size;
    const wchar_t *icon_font; // Replaced with the one of Windows 10 if it is not installed
    bool           gpu;
    const wchar_t *fonts; // A folder with .ttf files for families that are not installed, or nullptr
} RendererOptions;

Renderer *renderer_create(const RendererOptions *options);
void      renderer_destroy(Renderer *renderer);
// Whether a font family with this name is installed or in the folder of the options. Text in one that is missing is
// drawn in another font.
bool renderer_has_font(Renderer *renderer, const wchar_t *family);

// `icon` has characters of the icon font to show before the text; empty for none.
// `icon_font` is used instead of the renderer's, unless it is empty. Text that is wider than `max_width` ends in "…".
Text *text_create(Renderer *renderer, const wchar_t *icon, const wchar_t *icon_font, const wchar_t *text,
                  float max_width);
// Leaves room for a picture instead of an icon in front of the text. The caller draws it; `picture` is its number.
void   text_set_picture(Text *text, size_t picture, float width);
size_t text_picture(const Text *text, float *width); // 0 without one
void   text_destroy(Text *text);
float  text_width(const Text *text);                       // With the icon
bool   text_hit(const Text *text, float x, size_t *index); // The UTF-16 position at `x`. False on the icon or outside

// For a text without an icon that may be edited. Positions are in UTF-16 units. Both accept nullptr, for no text.
float  text_caret(const Text *text, size_t index); // Where the caret is before this position
size_t text_nearest(const Text *text, float x);    // The position whose caret is the nearest

// Pixels are as in a PICTURE_PIXELS, and are copied. An SVG fills as much of the size as its proportions allow. Its
// text cannot have <text>, <style> or filters, which Direct2D ignores. nullptr on failure, also if it would take long
// to draw. Not between surface_begin and surface_end.
Image *image_create(Renderer *renderer, const void *pixels, uint32_t width_px, uint32_t height_px);
Image *image_create_svg(Renderer *renderer, const char *svg, size_t length, uint32_t width_px, uint32_t height_px);
void   image_destroy(Image *image);
size_t image_bytes(const Image *image); // The memory it takes

// The window needs WS_EX_NOREDIRECTIONBITMAP
Surface *surface_create(Renderer *renderer, HWND window, uint32_t width_px, uint32_t height_px, float dpi);
void     surface_destroy(Surface *surface);
float    surface_scale(const Surface *surface); // Physical pixels per device-independent one

void surface_begin(Surface *surface, uint32_t background);
// A filled rectangle with rounded corners
void surface_fill(Surface *surface, float x, float y, float width, float height, float radius, uint32_t color);
// Its frame, `thickness` wide, inside the same rectangle
void surface_outline(Surface *surface, float x, float y, float width, float height, float radius, float thickness,
                     uint32_t color);
// Centered vertically between `y` and `y + height`
void surface_text(Surface *surface, const Text *text, float x, float y, float height, uint32_t color);
// In the middle of the rectangle, as large as its proportions allow. `radius` is of its own corners.
void surface_image(Surface *surface, const Image *image, float x, float y, float width, float height, float radius,
                   float opacity);
// Between these two, nothing is drawn outside the rectangle
void surface_clip(Surface *surface, float x, float y, float width, float height);
void surface_unclip(Surface *surface);
// Moves everything that is shown up or down from where it is now to `offset_px` from its normal place.
// What leaves the window is cut off. Windows animates it without any help.
void surface_slide(Surface *surface, float offset_px, float seconds);
void surface_fade(Surface *surface, float from, float to, float seconds); // Opacity, 0 to 1
bool surface_end(Surface *surface); // False when the device is lost: recreate the renderer

#ifdef __cplusplus
}
#endif

#endif
