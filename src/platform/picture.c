#define COBJMACROS
#include "platform/picture.h"

#include "platform/file.h"
#include "platform/media.h"
#include "platform/tray.h"

#include <initguid.h>
#include <objbase.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <wincodec.h>

constexpr size_t   MAX_BYTES     = 32 * 1024 * 1024;
constexpr size_t   MAX_SVG_BYTES = 1024 * 1024;
constexpr uint32_t MAX_SIDE      = 32768; // Of the file
constexpr uint32_t MAX_SHOWN     = 4096;  // Of what is decoded
constexpr size_t   ARENA_CHUNK   = 4 * 1024;

struct Picture {
    Picture       *next;
    LONG           users; // The owner, and the queue
    LONG           done;  // `result` is only for the thread before that, and for the owner afterwards
    HWND           window;
    UINT           message;
    PictureRequest request;
    PictureResult  result;
    Arena         *arena; // Has the result
    wchar_t        path[];
};

static struct {
    SRWLOCK  lock;
    Picture *first, *last;
    bool     running;
} g_queue;

#define FREE(Type, object)                                                                                             \
    do {                                                                                                               \
        if ((object) != nullptr) {                                                                                     \
            Type##_Release(object);                                                                                    \
        }                                                                                                              \
    } while (0)

// An icon file has the same picture in several sizes: the smallest that is large enough is the sharpest. Of other
// files, only the first picture counts.
static UINT choose_frame(IWICBitmapDecoder *decoder, uint32_t wanted) {
    GUID format = {};
    UINT count = 0, best = 0, best_size = 0;
    if (FAILED(IWICBitmapDecoder_GetContainerFormat(decoder, &format)) ||
        !IsEqualGUID(&format, &GUID_ContainerFormatIco) || FAILED(IWICBitmapDecoder_GetFrameCount(decoder, &count))) {
        return 0;
    }
    for (UINT i = 0; i < count; i++) {
        IWICBitmapFrameDecode *frame = nullptr;
        UINT                   width = 0, height = 0;
        if (SUCCEEDED(IWICBitmapDecoder_GetFrame(decoder, i, &frame)) &&
            SUCCEEDED(IWICBitmapFrameDecode_GetSize(frame, &width, &height)) &&
            (best_size < wanted ? width > best_size : width >= wanted && width < best_size)) {
            best      = i;
            best_size = width;
        }
        FREE(IWICBitmapFrameDecode, frame);
    }
    return best;
}

// The size that fits into the largest one allowed. Small pictures stay as they are.
static void fit(const PictureRequest *request, UINT width, UINT height, uint32_t *out_width, uint32_t *out_height) {
    double across = (double)request->max_width / width, down = (double)request->max_height / height;
    double scale = across < down ? across : down;
    scale        = scale < 1 ? scale : 1;
    *out_width   = (uint32_t)(width * scale + 0.5);
    *out_height  = (uint32_t)(height * scale + 0.5);
    *out_width   = *out_width > 0 ? *out_width : 1;
    *out_height  = *out_height > 0 ? *out_height : 1;
}

static bool copy_pixels(IWICImagingFactory *factory, IWICBitmapSource *source, Arena *arena,
                        const PictureRequest *request, PictureResult *result) {
    IWICFormatConverter *converter = nullptr;
    IWICBitmapScaler    *scaler    = nullptr;
    UINT                 width = 0, height = 0;
    bool                 ok = false;
    // Premultiplied before it is made smaller, or transparent pixels would add their color to the edges
    if (SUCCEEDED(IWICBitmapSource_GetSize(source, &width, &height)) && width > 0 && height > 0 && width <= MAX_SIDE &&
        height <= MAX_SIDE && SUCCEEDED(IWICImagingFactory_CreateFormatConverter(factory, &converter)) &&
        SUCCEEDED(IWICFormatConverter_Initialize(converter, source, &GUID_WICPixelFormat32bppPBGRA,
                                                 WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom)) &&
        SUCCEEDED(IWICImagingFactory_CreateBitmapScaler(factory, &scaler))) {
        fit(request, width, height, &result->width, &result->height);
        UINT  stride = result->width * 4, size = stride * result->height; // At most MAX_SHOWN on each side
        char *pixels = arena_new(arena, char, size);
        ok = SUCCEEDED(IWICBitmapScaler_Initialize(scaler, (IWICBitmapSource *)converter, result->width, result->height,
                                                   WICBitmapInterpolationModeFant)) &&
             SUCCEEDED(IWICBitmapScaler_CopyPixels(scaler, nullptr, stride, size, (BYTE *)pixels));
        result->data = str_view(pixels, size);
    }
    FREE(IWICBitmapScaler, scaler);
    FREE(IWICFormatConverter, converter);
    return ok;
}

static bool decode(Arena *arena, String bytes, const PictureRequest *request, PictureResult *result) {
    IWICImagingFactory    *factory = nullptr;
    IWICStream            *stream  = nullptr;
    IWICBitmapDecoder     *decoder = nullptr;
    IWICBitmapFrameDecode *frame   = nullptr;
    bool ok = SUCCEEDED(CoCreateInstance(&CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                         &IID_IWICImagingFactory, (void **)&factory)) &&
              SUCCEEDED(IWICImagingFactory_CreateStream(factory, &stream)) &&
              SUCCEEDED(IWICStream_InitializeFromMemory(stream, (BYTE *)bytes.data, (DWORD)bytes.length)) &&
              SUCCEEDED(IWICImagingFactory_CreateDecoderFromStream(factory, (IStream *)stream, nullptr,
                                                                   WICDecodeMetadataCacheOnDemand, &decoder)) &&
              SUCCEEDED(IWICBitmapDecoder_GetFrame(decoder, choose_frame(decoder, request->max_width), &frame)) &&
              copy_pixels(factory, (IWICBitmapSource *)frame, arena, request, result);
    FREE(IWICBitmapFrameDecode, frame);
    FREE(IWICBitmapDecoder, decoder);
    FREE(IWICStream, stream);
    FREE(IWICImagingFactory, factory);
    return ok;
}

PictureResult picture_scale(Arena *arena, const PictureRequest *request, uint32_t width, uint32_t height, String data) {
    IWICImagingFactory *factory = nullptr;
    IWICBitmap         *bitmap  = nullptr;
    PictureResult       result  = {};
    if (width == 0 || height == 0 || width > MAX_SHOWN || height > MAX_SHOWN || request->max_width == 0 ||
        request->max_height == 0 || data.length != (size_t)width * height * 4) {
        return result;
    }
    if (SUCCEEDED(CoCreateInstance(&CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, &IID_IWICImagingFactory,
                                   (void **)&factory)) &&
        SUCCEEDED(IWICImagingFactory_CreateBitmapFromMemory(factory, width, height, &GUID_WICPixelFormat32bppPBGRA,
                                                            width * 4, (UINT)data.length, (BYTE *)data.data,
                                                            &bitmap)) &&
        copy_pixels(factory, (IWICBitmapSource *)bitmap, arena, request, &result)) {
        result.kind = PICTURE_PIXELS;
    }
    FREE(IWICBitmap, bitmap);
    FREE(IWICImagingFactory, factory);
    return result;
}

static void put_color(char *text, uint32_t color) {
    static const char DIGITS[] = "0123456789abcdef";
    text[0]                    = '#';
    for (size_t digit = 0; digit < 6; digit++) {
        text[1 + digit] = DIGITS[color >> (20 - 4 * digit) & 15];
    }
}

// Colors are the values of attributes, so they are between quotation marks. "#..." may also be the name of a gradient.
static void replace_accent(char *text, size_t length, uint32_t color, uint32_t accent) {
    constexpr size_t SIZE = sizeof(PICTURE_ACCENT) - 1;
    bool             all  = ((color ^ accent) & 0xFFFFFF) == 0;
    for (size_t i = 1; i + SIZE < length; i++) {
        if (text[i] == '#' && text[i - 1] == '"' && text[i + SIZE] == '"' &&
            strspn(text + i + 1, "0123456789abcdefABCDEF") == SIZE - 1 &&
            (all || _strnicmp(text + i, PICTURE_ACCENT, SIZE) == 0)) {
            put_color(text + i, accent);
        }
    }
}

// Direct2D has no way to say what `currentColor` is. A color is shorter, and spaces after it do no harm.
static void replace_color(char *text, size_t length, uint32_t color) {
    static const char WORD[] = "currentcolor";
    constexpr size_t  SIZE   = sizeof(WORD) - 1;
    for (size_t i = 0; i + SIZE <= length; i++) {
        if (_strnicmp(text + i, WORD, SIZE) == 0) {
            memset(text + i, ' ', SIZE);
            put_color(text + i, color);
            i += SIZE - 1;
        }
    }
}

bool picture_is_svg(String name) {
    return name.length > 4 && _strnicmp(name.data + name.length - 4, ".svg", 4) == 0;
}

PictureResult picture_read(Arena *arena, const PictureRequest *request) {
    PictureRequest checked = *request;
    PictureResult  result  = {};
    String         bytes   = {};
    checked.max_width      = checked.max_width < MAX_SHOWN ? checked.max_width : MAX_SHOWN;
    checked.max_height     = checked.max_height < MAX_SHOWN ? checked.max_height : MAX_SHOWN;
    if (request->tray_id != 0) {
        TrayPixels pixels;
        return tray_picture(request->tray_id, request->tray_picture, arena, &pixels)
                   ? picture_scale(arena, &checked, pixels.width, pixels.height, pixels.data)
                   : result;
    }
    if (request->path == nullptr) {
        media_cover(request->cover, arena, &bytes);
    } else {
        size_t length = wcslen(request->path);
        bool   svg    = length > 4 && _wcsicmp(request->path + length - 4, L".svg") == 0;
        result.stamp  = file_stamp(request->path);
        if (result.stamp != 0 && result.stamp == request->stamp) {
            result.kind = PICTURE_SAME;
            return result;
        }
        if (!file_read(arena, request->path, svg ? MAX_SVG_BYTES : MAX_BYTES, &bytes) || bytes.length == 0) {
            return result;
        }
        if (svg) {
            if (request->accent != 0) {
                replace_accent(bytes.data, bytes.length, request->color, request->accent);
            }
            replace_color(bytes.data, bytes.length, request->color);
            result.kind = PICTURE_SVG;
            result.data = bytes;
            return result;
        }
    }
    if (bytes.length > 0 && checked.max_width > 0 && checked.max_height > 0 &&
        decode(arena, bytes, &checked, &result)) {
        result.kind = PICTURE_PIXELS;
    }
    return result;
}

static void release(Picture *picture) {
    if (InterlockedDecrement(&picture->users) == 0) {
        if (picture->arena != nullptr) {
            ArenaFree(picture->arena);
        }
        free(picture);
    }
}

// Takes the next one, or ends the thread
static Picture *take(void) {
    AcquireSRWLockExclusive(&g_queue.lock);
    Picture *picture = g_queue.first;
    if (picture != nullptr) {
        g_queue.first = picture->next;
    } else {
        g_queue.running = false;
    }
    ReleaseSRWLockExclusive(&g_queue.lock);
    return picture;
}

static DWORD WINAPI run(void *) {
    bool ready = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
    for (Picture *picture = take(); picture != nullptr; picture = take()) {
        if (picture->users > 1) { // Otherwise nobody wants it any more
            picture->arena  = arena_create(ARENA_CHUNK);
            picture->result = picture_read(picture->arena, &picture->request);
            HWND window     = picture->window;
            UINT message    = picture->message;
            InterlockedExchange(&picture->done, 1);
            PostMessageW(window, message, 0, 0);
        }
        release(picture);
    }
    if (ready) {
        CoUninitialize();
    }
    return 0;
}

Picture *picture_load(const PictureRequest *request, HWND window, UINT message) {
    size_t   length  = request->path != nullptr ? wcslen(request->path) + 1 : 0;
    Picture *picture = calloc(1, sizeof(Picture) + length * sizeof(wchar_t));
    if (picture == nullptr) {
        return nullptr;
    }
    picture->users   = 2;
    picture->window  = window;
    picture->message = message;
    picture->request = *request;
    if (length > 0) {
        wmemcpy(picture->path, request->path, length);
        picture->request.path = picture->path;
    }
    AcquireSRWLockExclusive(&g_queue.lock);
    bool ok = g_queue.running;
    if (!ok) {
        HANDLE thread = CreateThread(nullptr, 0, run, nullptr, 0, nullptr); // Waits for the lock
        ok            = thread != nullptr;
        if (ok) {
            CloseHandle(thread);
        }
    }
    if (ok) {
        if (g_queue.first != nullptr) {
            g_queue.last->next = picture;
        } else {
            g_queue.first = picture;
        }
        g_queue.last    = picture;
        g_queue.running = true;
    }
    ReleaseSRWLockExclusive(&g_queue.lock);
    if (!ok) {
        free(picture);
        return nullptr;
    }
    return picture;
}

const PictureResult *picture_result(Picture *picture) {
    return InterlockedCompareExchange(&picture->done, 0, 0) != 0 ? &picture->result : nullptr;
}

void picture_close(Picture *picture) {
    if (picture != nullptr) {
        release(picture);
    }
}
