#include "platform/media.h"
#include "platform/picture.h"
#include "test.h"

#include <objbase.h>
#include <string.h>

constexpr UINT MESSAGE = WM_APP + 9;

static wchar_t g_path[MAX_PATH];

static void write(const wchar_t *name, const void *data, size_t size) {
    wchar_t folder[MAX_PATH];
    CHECK(GetTempPathW(MAX_PATH, folder) > 0);
    swprintf(g_path, MAX_PATH, L"%lsbrim-%lu-%ls", folder, GetCurrentProcessId(), name);
    FILE *file = _wfopen(g_path, L"wb");
    CHECK(file != nullptr && fwrite(data, 1, size, file) == size);
    fclose(file);
}

static uint32_t pixel(const PictureResult *result, uint32_t x, uint32_t y) {
    uint32_t color = 0;
    memcpy(&color, result->data.data + (y * result->width + x) * 4, sizeof(color));
    return color;
}

// 4 x 2 pixels: the left half is red, the right half green
static const unsigned char BMP[] = { 'B', 'M', 78, 0, 0,   0, 0, 0, 0,   0, 54, 0,   0, 0,   40, 0, 0,   0, 4, 0,
                                     0,   0,   2,  0, 0,   0, 1, 0, 24,  0, 0,  0,   0, 0,   24, 0, 0,   0, 0, 0,
                                     0,   0,   0,  0, 0,   0, 0, 0, 0,   0, 0,  0,   0, 0,   0,  0, 255, 0, 0, 255,
                                     0,   255, 0,  0, 255, 0, 0, 0, 255, 0, 0,  255, 0, 255, 0,  0, 255, 0 };

static PictureResult read_file(Arena *arena, const wchar_t *path, uint32_t width, uint32_t height) {
    return picture_read(arena, &(PictureRequest){ .path = path, .max_width = width, .max_height = height });
}

static void test_decoding(Arena *arena) {
    write(L"a.bmp", BMP, sizeof(BMP));
    PictureResult result = read_file(arena, g_path, 100, 100);
    CHECK(result.kind == PICTURE_PIXELS && result.width == 4 && result.height == 2); // Not made larger
    CHECK(result.data.length == 4 * 2 * 4 && pixel(&result, 0, 0) == 0xFFFF0000 && pixel(&result, 3, 1) == 0xFF00FF00);
    result = read_file(arena, g_path, 2, 2);
    CHECK(result.kind == PICTURE_PIXELS && result.width == 2 && result.height == 1); // Keeps its proportions
    CHECK(pixel(&result, 0, 0) == 0xFFFF0000 && pixel(&result, 1, 0) == 0xFF00FF00);
    result = read_file(arena, g_path, 1, 1);
    CHECK(result.kind == PICTURE_PIXELS && result.width == 1 && result.height == 1);
    CHECK(read_file(arena, g_path, 0, 5).kind == PICTURE_FAILED);
    PictureRequest again = { .path = g_path, .max_width = 4, .max_height = 4, .stamp = result.stamp };
    CHECK(result.stamp != 0 && picture_read(arena, &again).kind == PICTURE_SAME);
    CHECK(_wremove(g_path) == 0 && picture_read(arena, &again).kind == PICTURE_FAILED);
    CHECK(read_file(arena, L"no\\such.png", 9, 9).kind == PICTURE_FAILED);
    result = read_file(arena, L"docs\\images\\themes.png", 96, 96);
    CHECK(result.kind == PICTURE_PIXELS && result.width == 96 && result.height == 48);
}

// The pictures of the tray come as pixels
static void test_scaling(Arena *arena) {
    static uint32_t pixels[32 * 32];
    for (size_t i = 0; i < 32 * 32; i++) {
        pixels[i] = 0x80402010; // Premultiplied
    }
    String         data    = str_view((const char *)pixels, sizeof(pixels));
    PictureRequest request = { .max_width = 16, .max_height = 16 };
    PictureResult  result  = picture_scale(arena, &request, 32, 32, data);
    CHECK(result.kind == PICTURE_PIXELS && result.width == 16 && result.height == 16);
    CHECK(pixel(&result, 0, 0) == 0x80402010 && pixel(&result, 15, 15) == 0x80402010);
    request.max_width = request.max_height = 48;
    result                                 = picture_scale(arena, &request, 32, 32, data);
    CHECK(result.kind == PICTURE_PIXELS && result.width == 32 && pixel(&result, 31, 31) == 0x80402010);
    CHECK(picture_scale(arena, &request, 32, 33, data).kind == PICTURE_FAILED); // Fewer pixels than it says
    CHECK(picture_scale(arena, &request, 0, 0, (String){}).kind == PICTURE_FAILED);
    // Without the tray there is no such icon
    CHECK(picture_read(arena, &(PictureRequest){ .tray_id = 1, .tray_picture = 1, .max_width = 8, .max_height = 8 })
              .kind == PICTURE_FAILED);
}

static void test_svg(Arena *arena) {
    static const char SVG[] = "<svg><path stroke=\"currentColor\" style=\"fill:CURRENTCOLOR\"/></svg>currentCol";
    write(L"a.SVG", SVG, sizeof(SVG) - 1);
    PictureResult result =
        picture_read(arena, &(PictureRequest){ .path = g_path, .max_width = 9, .max_height = 9, .color = 0xFF01A2B3 });
    CHECK(result.kind == PICTURE_SVG);
    CHECK(StrEq(result.data, S("<svg><path stroke=\"#01a2b3     \" style=\"fill:#01a2b3     \"/></svg>currentCol")));
    static const char ICON[] =
        "<path id=\"#3daee9b\" fill=\"#3DAEE9\"/><path fill=\"#da4453\" stroke=\"currentColor\"/>"
        "<use href=\"#3daee9b\"/><path fill=\"#3daee9";
    write(L"a.SVG", ICON, sizeof(ICON) - 1);
    PictureRequest request = { .path = g_path, .max_width = 9, .max_height = 9, .color = 0xFF01A2B3 };
    request.accent         = 0xFFFF8000;
    CHECK(StrEq(picture_read(arena, &request).data,
                S("<path id=\"#3daee9b\" fill=\"#ff8000\"/><path fill=\"#da4453\" stroke=\"#01a2b3     \"/>"
                  "<use href=\"#3daee9b\"/><path fill=\"#3daee9")));
    request.accent = 0x8001A2B3; // Everything has one color
    CHECK(StrEq(picture_read(arena, &request).data,
                S("<path id=\"#3daee9b\" fill=\"#01a2b3\"/><path fill=\"#01a2b3\" stroke=\"#01a2b3     \"/>"
                  "<use href=\"#3daee9b\"/><path fill=\"#3daee9")));
    request.accent = 0; // Pictures of the user keep theirs
    CHECK(StrEq(picture_read(arena, &request).data,
                S("<path id=\"#3daee9b\" fill=\"#3DAEE9\"/><path fill=\"#da4453\" stroke=\"#01a2b3     \"/>"
                  "<use href=\"#3daee9b\"/><path fill=\"#3daee9")));
    _wremove(g_path);
    CHECK(picture_is_svg(S("a.svg")) && picture_is_svg(S("A.SVG")) && !picture_is_svg(S(".svg")));
    CHECK(!picture_is_svg(S("a.svg.png")) && !picture_is_svg((String){}));
}

// A damaged file must be refused or shown somehow, never crash
static void test_damaged(void) {
    unsigned char bytes[sizeof(BMP)];
    uint32_t      seed = 7;
    size_t        read = 0;
    for (int i = 0; i < 400; i++) {
        Arena *arena = arena_create(1024);
        memcpy(bytes, BMP, sizeof(BMP));
        for (int k = 0; k < 3; k++) {
            seed                             = seed * 1103515245 + 12345;
            bytes[(seed >> 8) % sizeof(BMP)] = (unsigned char)(seed >> 24);
        }
        write(L"b.bmp", bytes, i % 4 == 0 ? (seed >> 16) % sizeof(BMP) : sizeof(BMP));
        PictureResult result = read_file(arena, g_path, 64, 64);
        CHECK(result.kind == PICTURE_FAILED || (result.width <= 64 && result.height <= 64 && result.width > 0 &&
                                                result.data.length == (size_t)result.width * result.height * 4));
        read += result.kind == PICTURE_PIXELS;
        ArenaFree(arena);
    }
    CHECK(read > 0);
    _wremove(g_path);
}

static size_t wait_for(HWND window, Picture **pictures, size_t count) {
    uint64_t end  = GetTickCount64() + 10000;
    size_t   done = 0;
    while (done < count && GetTickCount64() < end) {
        MSG message;
        MsgWaitForMultipleObjects(0, nullptr, FALSE, 100, QS_ALLINPUT);
        while (PeekMessageW(&message, window, 0, 0, PM_REMOVE)) {
            CHECK(message.message != MESSAGE || message.wParam == 0);
        }
        done = 0;
        for (size_t i = 0; i < count; i++) {
            done += picture_result(pictures[i]) != nullptr;
        }
    }
    return done;
}

static void test_thread(void) {
    Picture *pictures[40];
    HWND     window = CreateWindowExW(0, L"STATIC", L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, nullptr, nullptr);
    CHECK(window != nullptr);
    write(L"c.bmp", BMP, sizeof(BMP));
    PictureRequest request = { .path = g_path, .max_width = 8, .max_height = 8 };
    for (int round = 0; round < 3; round++) { // The thread ends and starts again
        for (size_t i = 0; i < 40; i++) {
            wchar_t copy[MAX_PATH];
            wcscpy(copy, g_path);
            request.path = copy; // Does not have to stay
            pictures[i]  = picture_load(&request, window, MESSAGE);
            CHECK(pictures[i] != nullptr);
            memset(copy, 0, sizeof(copy));
        }
        CHECK(wait_for(window, pictures, 40) == 40);
        for (size_t i = 0; i < 40; i++) {
            const PictureResult *result = picture_result(pictures[i]);
            CHECK(result->kind == PICTURE_PIXELS && result->width == 4 && pixel(result, 0, 0) == 0xFFFF0000);
            picture_close(pictures[i]);
        }
        Sleep(20);
    }
    request.path = g_path;
    for (int i = 0; i < 200; i++) { // Nobody waits for these
        picture_close(picture_load(&request, window, MESSAGE));
    }
    pictures[0] = picture_load(&(PictureRequest){ .cover = 12345, .max_width = 8, .max_height = 8 }, window, MESSAGE);
    CHECK(wait_for(window, pictures, 1) == 1 && picture_result(pictures[0])->kind == PICTURE_FAILED);
    picture_close(pictures[0]);
    picture_close(nullptr);
    DestroyWindow(window);
    _wremove(g_path);
}

static void test_cover_names(void) {
    CHECK(media_is_cover(S("media:cover")) && media_is_cover(S("media:cover/7")) && !media_is_cover(S("media:cove")));
    CHECK(media_cover_number(S("media:cover/17")) == 17 && media_cover_number(S("media:cover")) == 0);
    CHECK(media_cover_number(S("media:cover/")) == 0 && media_cover_number(S("cover.png")) == 0);
    CHECK(!media_is_cover((String){}));
}

void test_pictures(void) {
    Arena *arena = arena_create(1024);
    CHECK(SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)));
    test_decoding(arena);
    test_scaling(arena);
    test_svg(arena);
    test_damaged();
    CoUninitialize();
    test_thread();
    test_cover_names();
    ArenaFree(arena);
}
