#ifndef BRIM_RENDER_H
#define BRIM_RENDER_H

#include <stddef.h>
#include <stdint.h>
#include <windows.h>

// The only door to Direct2D, DirectWrite and DirectComposition. Sizes and positions are in
// device-independent pixels (1/96 inch) unless a name ends in _px. Colors are 0xAARRGGBB.
// Use it from one thread. Destroy texts and surfaces before their renderer.

#ifdef __cplusplus
extern "C" {
#endif

typedef struct Renderer Renderer; // The device and the font, shared by all windows
typedef struct Surface  Surface;  // What one window shows
typedef struct Text     Text;     // Text that is already laid out, so a redraw does not repeat that

typedef struct {
    const wchar_t *font_family;
    float          font_size;
    const wchar_t *icon_font; // Replaced with the one of Windows 10 if it is not installed
    bool           gpu;
} RendererOptions;

Renderer *renderer_create(const RendererOptions *options);
void      renderer_destroy(Renderer *renderer);

// `icon` has characters of the icon font to show before the text; empty for none.
// Text that is wider than `max_width` ends in "…".
Text *text_create(Renderer *renderer, const wchar_t *icon, const wchar_t *text, float max_width);
void  text_destroy(Text *text);
float text_width(const Text *text);                       // With the icon
bool  text_hit(const Text *text, float x, size_t *index); // The UTF-16 position at `x`. False on the icon or outside

// The window needs WS_EX_NOREDIRECTIONBITMAP
Surface *surface_create(Renderer *renderer, HWND window, uint32_t width_px, uint32_t height_px, float dpi);
void     surface_destroy(Surface *surface);

void surface_begin(Surface *surface, uint32_t background);
// A filled rectangle with rounded corners
void surface_fill(Surface *surface, float x, float y, float width, float height, float radius, uint32_t color);
// Centered vertically between `y` and `y + height`
void surface_text(Surface *surface, const Text *text, float x, float y, float height, uint32_t color);
// Moves everything that is shown up or down from where it is now to `offset_px` from its normal place.
// What leaves the window is cut off. Windows animates it without any help.
void surface_slide(Surface *surface, float offset_px, float seconds);
bool surface_end(Surface *surface); // False when the device is lost: recreate the renderer

#ifdef __cplusplus
}
#endif

#endif
