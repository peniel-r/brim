// C++ only because the Direct2D headers are awkward in C: no exceptions, RTTI or standard library.
#include "render/render.h"

#include <d2d1_1.h>
#include <d3d11.h>
#include <dcomp.h>
#include <dwrite.h>
#include <dxgi1_2.h>
#include <stdlib.h>
#include <wchar.h>

namespace {

// Releases a COM object when it goes out of scope or is assigned again
template <class T> struct Com {
    T *ptr                      = nullptr;
    Com()                       = default;
    Com(const Com &)            = delete;
    Com &operator=(const Com &) = delete;
    ~Com() { reset(); }
    void reset() {
        if (ptr != nullptr)
            ptr->Release();
        ptr = nullptr;
    }
    T **out() {
        reset();
        return &ptr;
    }
    T *operator->() const { return ptr; }
};

// The objects start as zeroed memory, which is a valid empty Com
template <class T> T *create() {
    return static_cast<T *>(calloc(1, sizeof(T)));
}
template <class T> void destroy(T *object) {
    if (object != nullptr) {
        object->~T();
        free(object);
    }
}

D2D1_COLOR_F color_from(uint32_t argb) {
    return { ((argb >> 16) & 255) / 255.0f, ((argb >> 8) & 255) / 255.0f, (argb & 255) / 255.0f,
             (argb >> 24) / 255.0f };
}

} // namespace

// Members are released in reverse order
struct Renderer {
    Com<ID3D11Device>         d3d;
    Com<IDXGIDevice1>         dxgi;
    Com<IDXGIFactory2>        factory;
    Com<ID2D1Factory1>        d2d;
    Com<ID2D1Device>          device;
    Com<ID2D1DeviceContext>   context;
    Com<ID2D1SolidColorBrush> brush;
    Com<IDCompositionDevice>  composition;
    Com<IDWriteFactory>       write;
    Com<IDWriteTextFormat>    format;
    Com<IDWriteInlineObject>  ellipsis;
    wchar_t                   icon_font[LF_FACESIZE];
};

struct Line {
    Com<IDWriteTextLayout> layout; // Empty without text
    float                  width, height;
};

struct Text {
    Line  icon, text;
    float text_x; // Where the text starts
};
struct Surface {
    Renderer                *renderer; // Not owned
    Com<IDXGISwapChain1>     swap_chain;
    Com<ID2D1Bitmap1>        target;
    Com<IDCompositionTarget> root;
    Com<IDCompositionVisual> visual;
    float                    slide_from, slide_to, slide_seconds; // The last slide
    double                   slide_start;
};

bool renderer_has_font(const Renderer *renderer, const wchar_t *family) {
    Com<IDWriteFontCollection> fonts;
    UINT32                     index = 0;
    BOOL                       found = FALSE;
    return SUCCEEDED(renderer->write->GetSystemFontCollection(fonts.out())) &&
           SUCCEEDED(fonts->FindFamilyName(family, &index, &found)) && found;
}

static void choose_icon_font(Renderer *r, const wchar_t *wanted) {
    if (!renderer_has_font(r, wanted))
        wanted = L"Segoe MDL2 Assets";
    wcsncpy(r->icon_font, wanted, LF_FACESIZE - 1);
}

static bool init(Renderer *r, const RendererOptions *options) {
    // WARP draws on the CPU, which avoids loading the GPU driver
    D3D_DRIVER_TYPE   driver = options->gpu ? D3D_DRIVER_TYPE_HARDWARE : D3D_DRIVER_TYPE_WARP;
    UINT              flags  = D3D11_CREATE_DEVICE_BGRA_SUPPORT | D3D11_CREATE_DEVICE_SINGLETHREADED;
    Com<IDXGIAdapter> adapter;
    return SUCCEEDED(D3D11CreateDevice(nullptr, driver, nullptr, flags, nullptr, 0, D3D11_SDK_VERSION, r->d3d.out(),
                                       nullptr, nullptr)) &&
           SUCCEEDED(r->d3d->QueryInterface(IID_PPV_ARGS(r->dxgi.out()))) &&
           SUCCEEDED(r->dxgi->GetAdapter(adapter.out())) &&
           SUCCEEDED(adapter->GetParent(IID_PPV_ARGS(r->factory.out()))) &&
           SUCCEEDED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, r->d2d.out())) &&
           SUCCEEDED(r->d2d->CreateDevice(r->dxgi.ptr, r->device.out())) &&
           SUCCEEDED(r->device->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, r->context.out())) &&
           SUCCEEDED(r->context->CreateSolidColorBrush(color_from(0xFFFFFFFF), r->brush.out())) &&
           SUCCEEDED(DCompositionCreateDevice(r->dxgi.ptr, IID_PPV_ARGS(r->composition.out()))) &&
           SUCCEEDED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                         reinterpret_cast<IUnknown **>(r->write.out()))) &&
           SUCCEEDED(r->write->CreateTextFormat(options->font_family, nullptr, DWRITE_FONT_WEIGHT_NORMAL,
                                                DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
                                                options->font_size, L"", r->format.out())) &&
           SUCCEEDED(r->format->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP)) &&
           SUCCEEDED(r->write->CreateEllipsisTrimmingSign(r->format.ptr, r->ellipsis.out()));
}

Renderer *renderer_create(const RendererOptions *options) {
    Renderer *renderer = create<Renderer>();
    if (renderer != nullptr && !init(renderer, options)) {
        destroy(renderer);
        return nullptr;
    }
    if (renderer != nullptr)
        choose_icon_font(renderer, options->icon_font);
    return renderer;
}

void renderer_destroy(Renderer *renderer) {
    destroy(renderer);
}

constexpr float ANY_SIZE = 100000;

static bool init(Line *line, Renderer *r, const wchar_t *text, const wchar_t *font, float max_width) {
    UINT32              length  = static_cast<UINT32>(wcslen(text));
    DWRITE_TEXT_METRICS metrics = {};
    if (length == 0)
        return true;
    if (FAILED(r->write->CreateTextLayout(text, length, r->format.ptr, ANY_SIZE, ANY_SIZE, line->layout.out())) ||
        (font != nullptr && FAILED(line->layout->SetFontFamilyName(font, { 0, length }))) ||
        FAILED(line->layout->GetMetrics(&metrics)))
        return false;
    line->width  = metrics.widthIncludingTrailingWhitespace;
    line->height = metrics.height;
    if (line->width > max_width) {
        DWRITE_TRIMMING trimming = { DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0 };
        line->width              = max_width;
        return SUCCEEDED(line->layout->SetMaxWidth(max_width)) &&
               SUCCEEDED(line->layout->SetTrimming(&trimming, r->ellipsis.ptr));
    }
    return true;
}

Text *text_create(Renderer *renderer, const wchar_t *icon, const wchar_t *icon_font, const wchar_t *text,
                  float max_width) {
    constexpr float GAP = 6;
    icon_font           = icon_font[0] != L'\0' ? icon_font : renderer->icon_font;
    Text *result        = create<Text>();
    if (result != nullptr && (!init(&result->icon, renderer, icon, icon_font, ANY_SIZE) ||
                              !init(&result->text, renderer, text, nullptr, max_width))) {
        destroy(result);
        return nullptr;
    }
    if (result != nullptr)
        result->text_x = result->icon.width + (result->icon.width > 0 && result->text.width > 0 ? GAP : 0);
    return result;
}

void text_destroy(Text *text) {
    destroy(text);
}

float text_width(const Text *text) {
    return text->text_x + text->text.width;
}

bool text_hit(const Text *text, float x, size_t *index) {
    BOOL                    trailing = FALSE, inside = FALSE;
    DWRITE_HIT_TEST_METRICS metrics = {};
    x -= text->text_x;
    if (x < 0 || x >= text->text.width ||
        FAILED(text->text.layout->HitTestPoint(x, text->text.height / 2, &trailing, &inside, &metrics))) {
        return false;
    }
    *index = metrics.textPosition;
    return true;
}

float text_caret(const Text *text, size_t index) {
    FLOAT                   x = 0, y = 0;
    DWRITE_HIT_TEST_METRICS metrics = {};
    if (text == nullptr || text->text.layout.ptr == nullptr ||
        FAILED(text->text.layout->HitTestTextPosition(static_cast<UINT32>(index), FALSE, &x, &y, &metrics)))
        return 0;
    return x;
}

size_t text_nearest(const Text *text, float x) {
    BOOL                    trailing = FALSE, inside = FALSE;
    DWRITE_HIT_TEST_METRICS metrics = {};
    if (text == nullptr || text->text.layout.ptr == nullptr ||
        FAILED(text->text.layout->HitTestPoint(x, text->text.height / 2, &trailing, &inside, &metrics)))
        return 0;
    return metrics.textPosition + (trailing ? metrics.length : 0);
}

static bool init(Surface *s, HWND window, uint32_t width_px, uint32_t height_px, float dpi) {
    Renderer             *r    = s->renderer;
    DXGI_SWAP_CHAIN_DESC1 desc = {};
    desc.Width                 = width_px;
    desc.Height                = height_px;
    desc.Format                = DXGI_FORMAT_B8G8R8A8_UNORM;
    desc.SampleDesc.Count      = 1;
    desc.BufferUsage           = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    desc.BufferCount           = 2;
    desc.SwapEffect            = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
    desc.AlphaMode             = DXGI_ALPHA_MODE_PREMULTIPLIED;

    D2D1_BITMAP_PROPERTIES1 bitmap = {};
    bitmap.pixelFormat             = { DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED };
    bitmap.dpiX                    = dpi;
    bitmap.dpiY                    = dpi;
    bitmap.bitmapOptions           = D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW;

    Com<IDXGISurface> buffer;
    return SUCCEEDED(r->factory->CreateSwapChainForComposition(r->d3d.ptr, &desc, nullptr, s->swap_chain.out())) &&
           SUCCEEDED(s->swap_chain->GetBuffer(0, IID_PPV_ARGS(buffer.out()))) &&
           SUCCEEDED(r->context->CreateBitmapFromDxgiSurface(buffer.ptr, &bitmap, s->target.out())) &&
           SUCCEEDED(r->composition->CreateTargetForHwnd(window, TRUE, s->root.out())) &&
           SUCCEEDED(r->composition->CreateVisual(s->visual.out())) &&
           SUCCEEDED(s->visual->SetContent(s->swap_chain.ptr)) && SUCCEEDED(s->root->SetRoot(s->visual.ptr)) &&
           SUCCEEDED(r->composition->Commit());
}

Surface *surface_create(Renderer *renderer, HWND window, uint32_t width_px, uint32_t height_px, float dpi) {
    Surface *surface = create<Surface>();
    if (surface == nullptr) {
        return nullptr;
    }
    surface->renderer = renderer;
    if (!init(surface, window, width_px, height_px, dpi)) {
        destroy(surface);
        return nullptr;
    }
    return surface;
}

void surface_destroy(Surface *surface) {
    destroy(surface);
}

void surface_begin(Surface *surface, uint32_t background) {
    ID2D1DeviceContext *context = surface->renderer->context.ptr;
    float               dpi_x = 96, dpi_y = 96;
    surface->target->GetDpi(&dpi_x, &dpi_y);
    context->SetTarget(surface->target.ptr);
    context->SetDpi(dpi_x, dpi_y);
    // ClearType needs an opaque background
    context->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
    context->BeginDraw();
    context->Clear(color_from(background));
}

// Beyond half the size, Direct2D would stretch the corners
static D2D1_ROUNDED_RECT rounded(float x, float y, float width, float height, float radius) {
    float most = (width < height ? width : height) / 2;
    radius     = radius < most ? radius : most;
    return { { x, y, x + width, y + height }, radius, radius };
}

void surface_fill(Surface *surface, float x, float y, float width, float height, float radius, uint32_t color) {
    Renderer *r = surface->renderer;
    r->brush->SetColor(color_from(color));
    r->context->FillRoundedRectangle(rounded(x, y, width, height, radius), r->brush.ptr);
}

void surface_outline(Surface *surface, float x, float y, float width, float height, float radius, float thickness,
                     uint32_t color) {
    Renderer *r    = surface->renderer;
    float     half = thickness / 2; // Direct2D draws on both sides of the line
    r->brush->SetColor(color_from(color));
    r->context->DrawRoundedRectangle(
        rounded(x + half, y + half, width - thickness, height - thickness, radius > half ? radius - half : 0),
        r->brush.ptr, thickness);
}
static void draw(Renderer *r, const Line *line, float x, float y, float height) {
    if (line->width > 0)
        r->context->DrawTextLayout({ x, y + (height - line->height) / 2 }, line->layout.ptr, r->brush.ptr,
                                   D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT);
}

void surface_text(Surface *surface, const Text *text, float x, float y, float height, uint32_t color) {
    surface->renderer->brush->SetColor(color_from(color));
    draw(surface->renderer, &text->icon, x, y, height);
    draw(surface->renderer, &text->text, x + text->text_x, y, height);
}

void surface_clip(Surface *surface, float x, float y, float width, float height) {
    surface->renderer->context->PushAxisAlignedClip({ x, y, x + width, y + height }, D2D1_ANTIALIAS_MODE_ALIASED);
}

void surface_unclip(Surface *surface) {
    surface->renderer->context->PopAxisAlignedClip();
}

static double seconds_now() {
    LARGE_INTEGER count, frequency;
    QueryPerformanceCounter(&count);
    QueryPerformanceFrequency(&frequency);
    return static_cast<double>(count.QuadPart) / static_cast<double>(frequency.QuadPart);
}

static float slide_position(const Surface *s) {
    float t = s->slide_seconds > 0 ? static_cast<float>(seconds_now() - s->slide_start) / s->slide_seconds : 1;
    return s->slide_from + (s->slide_to - s->slide_from) * ease_out(t);
}

// ease_out in the terms of the compositor. Leaves `animation` empty if there is nothing to animate.
static void animate(Renderer *r, Com<IDCompositionAnimation> *animation, float from, float to, float seconds) {
    float distance = to - from;
    if (seconds <= 0 || FAILED(r->composition->CreateAnimation(animation->out())) ||
        FAILED((*animation)
                   ->AddCubic(0, from, 3 * distance / seconds, -3 * distance / (seconds * seconds),
                              distance / (seconds * seconds * seconds))) ||
        FAILED((*animation)->End(seconds, to)))
        animation->reset();
}

void surface_slide(Surface *surface, float offset_px, float seconds) {
    Com<IDCompositionAnimation> animation;
    float                       from = slide_position(surface);
    surface->slide_from              = from;
    surface->slide_to                = offset_px;
    surface->slide_seconds           = seconds;
    surface->slide_start             = seconds_now();
    animate(surface->renderer, &animation, from, offset_px, seconds);
    if (animation.ptr == nullptr || FAILED(surface->visual->SetOffsetY(animation.ptr)))
        surface->visual->SetOffsetY(offset_px);
    surface->renderer->composition->Commit();
}

void surface_fade(Surface *surface, float from, float to, float seconds) {
    Com<IDCompositionAnimation>   animation;
    Com<IDCompositionEffectGroup> effect;
    if (FAILED(surface->renderer->composition->CreateEffectGroup(effect.out())))
        return;
    animate(surface->renderer, &animation, from, to, seconds);
    if (animation.ptr == nullptr || FAILED(effect->SetOpacity(animation.ptr)))
        effect->SetOpacity(to);
    surface->visual->SetEffect(effect.ptr);
    surface->renderer->composition->Commit();
}
bool surface_end(Surface *surface) {
    // Without waiting for the screen: redraws that follow each other quickly would hold up the program
    HRESULT drawn = surface->renderer->context->EndDraw();
    surface->renderer->context->SetTarget(nullptr);
    return SUCCEEDED(drawn) && SUCCEEDED(surface->swap_chain->Present(0, 0));
}
