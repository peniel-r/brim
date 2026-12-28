// C++ only because the Direct2D headers are awkward in C: no exceptions, RTTI or standard library.
#include "render/render.h"

#include <d2d1_3.h>
#include <d3d11.h>
#include <dcomp.h>
#include <dwrite_3.h>
#include <dxgi1_2.h>
#include <math.h>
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
    Com<ID3D11Device>           d3d;
    Com<IDXGIDevice1>           dxgi;
    Com<IDXGIFactory2>          factory;
    Com<ID2D1Factory1>          d2d;
    Com<ID2D1Device>            device;
    Com<ID2D1DeviceContext>     context;
    Com<ID2D1SolidColorBrush>   brush;
    Com<IDCompositionDevice>    composition;
    Com<IDWriteFactory>         write;
    Com<IDWriteFontCollection>  installed;
    Com<IDWriteFontCollection1> bundled; // Those in the folder `fonts`. Empty until one is needed
    Com<IDWriteTextFormat>      format;
    Com<IDWriteInlineObject>    ellipsis;
    wchar_t                     icon_font[LF_FACESIZE];
    wchar_t                     fonts[1024]; // Empty without a folder, and once it was read
};

struct Line {
    Com<IDWriteTextLayout> layout; // Empty without text
    float                  width, height;
};

struct Text {
    Line   icon, text;
    float  text_x;  // Where the text starts
    size_t picture; // Instead of the icon, which then only has a width; or 0
};
struct Image {
    Com<ID2D1BitmapBrush1> brush;
    uint32_t               width, height; // In pixels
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

static bool has_family(IDWriteFontCollection *fonts, const wchar_t *family) {
    UINT32 index = 0;
    BOOL   found = FALSE;
    return fonts != nullptr && SUCCEEDED(fonts->FindFamilyName(family, &index, &found)) && found;
}

// Windows and other programs do not see these fonts. A damaged file is left out.
static void load_bundled(Renderer *r) {
    Com<IDWriteFactory5>        factory;
    Com<IDWriteFontSetBuilder1> builder;
    Com<IDWriteFontSet>         set;
    WIN32_FIND_DATAW            data;
    wchar_t                     path[1024 + MAX_PATH];
    HANDLE                      find = INVALID_HANDLE_VALUE;
    if (swprintf(path, 1024 + MAX_PATH, L"%ls\\*.ttf", r->fonts) > 0 &&
        SUCCEEDED(r->write->QueryInterface(IID_PPV_ARGS(factory.out()))) &&
        SUCCEEDED(factory->CreateFontSetBuilder(builder.out())))
        find = FindFirstFileW(path, &data);
    if (find != INVALID_HANDLE_VALUE) {
        do {
            Com<IDWriteFontFile> file;
            if (swprintf(path, 1024 + MAX_PATH, L"%ls\\%ls", r->fonts, data.cFileName) > 0 &&
                SUCCEEDED(r->write->CreateFontFileReference(path, nullptr, file.out())))
                builder->AddFontFile(file.ptr);
        } while (FindNextFileW(find, &data));
        FindClose(find);
        if (SUCCEEDED(builder->CreateFontSet(set.out())))
            factory->CreateFontCollectionFromFontSet(set.ptr, r->bundled.out());
    }
    r->fonts[0] = L'\0';
}

// The fonts that have this family, or nullptr. An installed one wins, because the user chose it, and because then the
// others need no memory.
static IDWriteFontCollection *fonts_with(Renderer *r, const wchar_t *family) {
    if (has_family(r->installed.ptr, family))
        return r->installed.ptr;
    if (r->fonts[0] != L'\0')
        load_bundled(r);
    return has_family(r->bundled.ptr, family) ? r->bundled.ptr : nullptr;
}

bool renderer_has_font(Renderer *renderer, const wchar_t *family) {
    return fonts_with(renderer, family) != nullptr;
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
    if (options->fonts != nullptr && wcslen(options->fonts) < sizeof(r->fonts) / sizeof(r->fonts[0]))
        wcscpy(r->fonts, options->fonts);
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
           SUCCEEDED(r->write->GetSystemFontCollection(r->installed.out())) &&
           SUCCEEDED(r->write->CreateTextFormat(
               options->font_family, fonts_with(r, options->font_family), DWRITE_FONT_WEIGHT_NORMAL,
               DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, options->font_size, L"", r->format.out())) &&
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

static bool set_font(IDWriteTextLayout *layout, Renderer *r, const wchar_t *font, UINT32 length) {
    IDWriteFontCollection *fonts = fonts_with(r, font);
    return SUCCEEDED(layout->SetFontCollection(fonts != nullptr ? fonts : r->installed.ptr, { 0, length })) &&
           SUCCEEDED(layout->SetFontFamilyName(font, { 0, length }));
}

static bool init(Line *line, Renderer *r, const wchar_t *text, const wchar_t *font, float max_width) {
    UINT32              length  = static_cast<UINT32>(wcslen(text));
    DWRITE_TEXT_METRICS metrics = {};
    if (length == 0)
        return true;
    if (FAILED(r->write->CreateTextLayout(text, length, r->format.ptr, ANY_SIZE, ANY_SIZE, line->layout.out())) ||
        (font != nullptr && !set_font(line->layout.ptr, r, font, length)) || FAILED(line->layout->GetMetrics(&metrics)))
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

static void place(Text *text) {
    constexpr float GAP = 6;
    text->text_x        = text->icon.width + (text->icon.width > 0 && text->text.width > 0 ? GAP : 0);
}

Text *text_create(Renderer *renderer, const wchar_t *icon, const wchar_t *icon_font, const wchar_t *text,
                  float max_width) {
    icon_font    = icon_font[0] != L'\0' ? icon_font : renderer->icon_font;
    Text *result = create<Text>();
    if (result != nullptr && (!init(&result->icon, renderer, icon, icon_font, ANY_SIZE) ||
                              !init(&result->text, renderer, text, nullptr, max_width))) {
        destroy(result);
        return nullptr;
    }
    if (result != nullptr)
        place(result);
    return result;
}

void text_set_picture(Text *text, size_t picture, float width) {
    text->picture    = picture;
    text->icon.width = width;
    place(text);
}

size_t text_picture(const Text *text, float *width) {
    *width = text->icon.width;
    return text->picture;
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

static bool create_bitmap(Renderer *r, uint32_t width, uint32_t height, const void *pixels, D2D1_BITMAP_OPTIONS options,
                          Com<ID2D1Bitmap1> *bitmap) {
    D2D1_BITMAP_PROPERTIES1 properties = {};
    properties.pixelFormat             = { DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED };
    properties.dpiX = properties.dpiY = 96; // One unit is one pixel
    properties.bitmapOptions          = options;
    return SUCCEEDED(r->context->CreateBitmap({ width, height }, pixels, width * 4, &properties, bitmap->out()));
}

static Image *wrap_bitmap(Renderer *r, ID2D1Bitmap1 *bitmap) {
    D2D1_SIZE_U                   size    = bitmap->GetPixelSize();
    D2D1_BITMAP_BRUSH_PROPERTIES1 extends = { D2D1_EXTEND_MODE_CLAMP, D2D1_EXTEND_MODE_CLAMP,
                                              D2D1_INTERPOLATION_MODE_LINEAR };
    D2D1_BRUSH_PROPERTIES         look    = { 1, D2D1::Matrix3x2F::Identity() };
    Image                        *image   = create<Image>();
    if (image != nullptr && FAILED(r->context->CreateBitmapBrush(bitmap, &extends, &look, image->brush.out()))) {
        destroy(image);
        return nullptr;
    }
    if (image != nullptr) {
        image->width  = size.width;
        image->height = size.height;
    }
    return image;
}

Image *image_create(Renderer *renderer, const void *pixels, uint32_t width_px, uint32_t height_px) {
    Com<ID2D1Bitmap1> bitmap;
    return create_bitmap(renderer, width_px, height_px, pixels, D2D1_BITMAP_OPTIONS_NONE, &bitmap)
               ? wrap_bitmap(renderer, bitmap.ptr)
               : nullptr;
}

// From a small file, Direct2D can draw for hours: groups that `use` others, clips inside of clips, and dashes on a line
// without an end. So this goes through a drawing first, in the way that Direct2D will, and counts.
struct Walk {
    ID2D1SvgDocument *document;
    float             size;  // Of the view box
    int               steps; // That are left
};

// The headers of MinGW list the variants of GetAttributeValue in another order than Direct2D has them, so calling these
// two by name reaches another function. The one for lengths and matrices is at the right place.
enum { SLOT_GET_OBJECT = 30, SLOT_GET_STRING = 32 };

static bool get_string(ID2D1SvgElement *element, const wchar_t *name, wchar_t *text, UINT32 size) {
    using Get = HRESULT(STDMETHODCALLTYPE *)(ID2D1SvgElement *, const wchar_t *, D2D1_SVG_ATTRIBUTE_STRING_TYPE,
                                             wchar_t *, UINT32);
    return SUCCEEDED((*reinterpret_cast<Get **>(element))[SLOT_GET_STRING](
        element, name, D2D1_SVG_ATTRIBUTE_STRING_TYPE_SVG, text, size));
}

template <class T> static bool get_object(ID2D1SvgElement *element, const wchar_t *name, Com<T> *object) {
    using Get = HRESULT(STDMETHODCALLTYPE *)(ID2D1SvgElement *, const wchar_t *, REFIID, void **);
    return element->IsAttributeSpecified(name) &&
           SUCCEEDED((*reinterpret_cast<Get **>(element))[SLOT_GET_OBJECT](element, name, __uuidof(T),
                                                                           reinterpret_cast<void **>(object->out()))) &&
           object->ptr != nullptr;
}

// At least as long as half of its outline: the sum of all its numbers
static float reach_of(ID2D1SvgElement *element, ID2D1SvgPathData *path) {
    static const wchar_t *const  LENGTHS[] = { L"x1", L"x2", L"y1", L"y2", L"width", L"height", L"r", L"rx", L"ry" };
    constexpr UINT32             AT_ONCE   = 64;
    float                        sum       = 0;
    Com<ID2D1SvgPointCollection> points;
    for (UINT32 i = 0, count = path != nullptr ? path->GetSegmentDataCount() : 0; i < count; i += AT_ONCE) {
        FLOAT  numbers[AT_ONCE] = {};
        UINT32 part             = count - i < AT_ONCE ? count - i : AT_ONCE;
        path->GetSegmentData(numbers, part, i);
        for (UINT32 j = 0; j < part; j++)
            sum += fabsf(numbers[j]);
    }
    UINT32 count = get_object(element, L"points", &points) ? points->GetPointsCount() : 0;
    for (UINT32 i = 0; i < count; i += AT_ONCE) {
        D2D1_POINT_2F places[AT_ONCE] = {};
        UINT32        part            = count - i < AT_ONCE ? count - i : AT_ONCE;
        points->GetPoints(places, part, i);
        for (UINT32 j = 0; j < part; j++)
            sum += fabsf(places[j].x) + fabsf(places[j].y);
    }
    for (const wchar_t *name : LENGTHS) {
        D2D1_SVG_LENGTH length = {};
        if (element->IsAttributeSpecified(name) &&
            SUCCEEDED(element->GetAttributeValue(name, D2D1_SVG_ATTRIBUTE_POD_TYPE_LENGTH, &length, sizeof(length))))
            sum += fabsf(length.value);
    }
    return sum;
}

static bool can_draw(Walk *walk, ID2D1SvgElement *element, float scale, bool is_dashed, int depth);

// What an attribute such as `url(#name)` leads to
static bool can_follow(Walk *walk, ID2D1SvgElement *element, const wchar_t *name, float scale, bool is_dashed,
                       int depth) {
    wchar_t              text[256] = {};
    Com<ID2D1SvgElement> target;
    if (!element->IsAttributeSpecified(name))
        return true;
    if (!get_string(element, name, text, 256))
        return false;
    wchar_t *id = wcschr(text, L'#');
    if (id == nullptr)
        return true;
    id[wcscspn(id, L")\"'")] = 0;
    return FAILED(walk->document->FindElementById(id + 1, target.out())) || target.ptr == nullptr ||
           can_draw(walk, target.ptr, scale, is_dashed, depth + 1);
}

static bool can_draw(Walk *walk, ID2D1SvgElement *element, float scale, bool is_dashed, int depth) {
    constexpr int         DEPTH_MOST = 100, STOP = 30; // Each shape reads all stops of its gradient
    constexpr float       LINE = 10, LINE_MOST = 10'000;
    wchar_t               tag[16] = {};
    D2D1_MATRIX_3X2_F     matrix  = {};
    D2D1_SVG_VIEWBOX      box     = {};
    Com<ID2D1SvgPathData> path;
    element->GetTagName(tag, 16);
    walk->steps -= wcscmp(tag, L"stop") == 0 ? STOP : 1;
    if (get_object(element, L"d", &path))
        walk->steps -= static_cast<int>(path->GetCommandsCount());
    if (depth > DEPTH_MOST || walk->steps < 0)
        return false;
    if (element->IsAttributeSpecified(L"transform") &&
        SUCCEEDED(
            element->GetAttributeValue(L"transform", D2D1_SVG_ATTRIBUTE_POD_TYPE_MATRIX, &matrix, sizeof(matrix))))
        scale *= fmaxf(fabsf(matrix._11) + fabsf(matrix._21), fabsf(matrix._12) + fabsf(matrix._22));
    if (depth > 0 && element->IsAttributeSpecified(L"viewBox") &&
        SUCCEEDED(element->GetAttributeValue(L"viewBox", D2D1_SVG_ATTRIBUTE_POD_TYPE_VIEWBOX, &box, sizeof(box))))
        scale = INFINITY; // Nobody dashes lines in there
    is_dashed = is_dashed || element->IsAttributeSpecified(L"stroke-dasharray");
    if (is_dashed) {
        float reach = reach_of(element, path.ptr);
        float lines = reach > 0 ? reach * scale / walk->size : 0;
        if (!(lines < LINE_MOST))
            return false;
        walk->steps -= static_cast<int>(lines * LINE);
    }
    if (!can_follow(walk, element, L"clip-path", scale, is_dashed, depth) ||
        (wcscmp(tag, L"use") == 0 && !can_follow(walk, element, L"xlink:href", scale, is_dashed, depth)))
        return false;
    Com<ID2D1SvgElement> child;
    element->GetFirstChild(child.out());
    while (child.ptr != nullptr) {
        Com<ID2D1SvgElement> next;
        if (!can_draw(walk, child.ptr, scale, is_dashed, depth + 1))
            return false;
        element->GetNextChild(child.ptr, next.out());
        child.reset();
        child.ptr = next.ptr;
        next.ptr  = nullptr;
    }
    return true;
}

static bool open_svg(ID2D1DeviceContext5 *context, const char *svg, size_t length, D2D1_SIZE_F size,
                     Com<ID2D1SvgDocument> *document) {
    Com<IStream> stream;
    return SUCCEEDED(CreateStreamOnHGlobal(nullptr, TRUE, stream.out())) &&
           SUCCEEDED(stream->Write(svg, static_cast<ULONG>(length), nullptr)) &&
           SUCCEEDED(stream->Seek({}, STREAM_SEEK_SET, nullptr)) &&
           SUCCEEDED(context->CreateSvgDocument(stream.ptr, size, document->out()));
}

// The size that the drawing itself is meant for, or `otherwise` if it does not say. `scales` is whether Direct2D fits
// it into the viewport, which needs a view box.
static D2D1_SIZE_F natural_size(ID2D1SvgElement *root, D2D1_SIZE_F otherwise, bool *scales) {
    D2D1_SVG_VIEWBOX box   = {};
    D2D1_SVG_LENGTH  width = {}, height = {};
    *scales = SUCCEEDED(root->GetAttributeValue(L"viewBox", D2D1_SVG_ATTRIBUTE_POD_TYPE_VIEWBOX, &box, sizeof(box))) &&
              box.width > 0 && box.height > 0;
    if (*scales)
        return { box.width, box.height };
    if (FAILED(root->GetAttributeValue(L"width", D2D1_SVG_ATTRIBUTE_POD_TYPE_LENGTH, &width, sizeof(width))) ||
        FAILED(root->GetAttributeValue(L"height", D2D1_SVG_ATTRIBUTE_POD_TYPE_LENGTH, &height, sizeof(height))) ||
        width.units != D2D1_SVG_LENGTH_UNITS_NUMBER || height.units != D2D1_SVG_LENGTH_UNITS_NUMBER ||
        !(width.value > 0) || !(height.value > 0))
        return otherwise;
    return { width.value, height.value };
}

Image *image_create_svg(Renderer *renderer, const char *svg, size_t length, uint32_t width_px, uint32_t height_px) {
    constexpr int            STEPS_MOST = 20'000; // Takes up to a second. Icons need less than 1,000
    ID2D1DeviceContext      *context    = renderer->context.ptr;
    Com<ID2D1DeviceContext5> with_svg; // Since Windows 10, version 1703
    Com<ID2D1SvgDocument>    document;
    Com<ID2D1SvgElement>     root;
    Com<ID2D1Bitmap1>        bitmap;
    D2D1_SIZE_F              room   = { static_cast<float>(width_px), static_cast<float>(height_px) };
    bool                     scales = false;
    if (FAILED(context->QueryInterface(IID_PPV_ARGS(with_svg.out()))) ||
        !open_svg(with_svg.ptr, svg, length, room, &document))
        return nullptr;
    document->GetRoot(root.out());
    if (root.ptr == nullptr)
        return nullptr;
    D2D1_SIZE_F natural = natural_size(root.ptr, room, &scales);
    Walk        walk    = { document.ptr, fmaxf(natural.width, natural.height), STEPS_MOST };
    if (!can_draw(&walk, root.ptr, 1, false, 0))
        return nullptr;
    float       across = room.width / natural.width, down = room.height / natural.height;
    float       scale = across < down ? across : down;
    D2D1_SIZE_F size  = { fmaxf(1, roundf(natural.width * scale)), fmaxf(1, roundf(natural.height * scale)) };
    if (scales) {
        root->RemoveAttribute(L"width"); // Without these, it fills the viewport
        root->RemoveAttribute(L"height");
    }
    if (FAILED(document->SetViewportSize(scales ? size : natural)) ||
        !create_bitmap(renderer, static_cast<uint32_t>(size.width), static_cast<uint32_t>(size.height), nullptr,
                       D2D1_BITMAP_OPTIONS_TARGET, &bitmap))
        return nullptr;
    context->SetTarget(bitmap.ptr);
    context->SetDpi(96, 96);
    context->SetTransform(D2D1::Matrix3x2F::Scale(scales ? 1 : scale, scales ? 1 : scale));
    context->BeginDraw();
    context->Clear();
    with_svg->DrawSvgDocument(document.ptr);
    HRESULT drawn = context->EndDraw();
    context->SetTransform(D2D1::Matrix3x2F::Identity());
    context->SetTarget(nullptr);
    return SUCCEEDED(drawn) ? wrap_bitmap(renderer, bitmap.ptr) : nullptr;
}

void image_destroy(Image *image) {
    destroy(image);
}

size_t image_bytes(const Image *image) {
    return static_cast<size_t>(image->width) * image->height * 4;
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

float surface_scale(const Surface *surface) {
    float dpi_x = 96, dpi_y = 96;
    surface->target->GetDpi(&dpi_x, &dpi_y);
    return dpi_x / 96;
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

void surface_image(Surface *surface, const Image *image, float x, float y, float width, float height, float radius,
                   float opacity) {
    constexpr float NEARLY = 0.03f; // The size was rounded to whole pixels
    float           px     = surface_scale(surface);
    float           w = static_cast<float>(image->width), h = static_cast<float>(image->height);
    float           across = width * px / w, down = height * px / h;
    float           scale = across < down ? across : down;
    scale                 = fabsf(scale - 1) < NEARLY ? 1 : scale;
    // On whole pixels, or it would be blurred
    float left = roundf(x * px + (width * px - w * scale) / 2) / px;
    float top  = roundf(y * px + (height * px - h * scale) / 2) / px;
    scale /= px;
    image->brush->SetTransform(D2D1::Matrix3x2F(scale, 0, 0, scale, left, top));
    image->brush->SetOpacity(opacity);
    surface->renderer->context->FillRoundedRectangle(rounded(left, top, w * scale, h * scale, radius),
                                                     image->brush.ptr);
}

static void draw(Renderer *r, const Line *line, float x, float y, float height) {
    if (line->layout.ptr != nullptr)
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
