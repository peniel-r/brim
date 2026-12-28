#include "render/render.h"
#include "test.h"

#include <string.h>
#include <windows.h>

constexpr size_t MAX_SVG = 64 * 1024;

static char g_svg[MAX_SVG];

static void add(const char *text) {
    CHECK(strcat_s(g_svg, MAX_SVG, text) == 0);
}

static Image *draw(Renderer *renderer, const char *inside) {
    g_svg[0] = 0;
    add("<svg xmlns=\"http://www.w3.org/2000/svg\" xmlns:xlink=\"http://www.w3.org/1999/xlink\" viewBox=\"0 0 16 "
        "16\">");
    add(inside);
    add("</svg>");
    return image_create_svg(renderer, g_svg, strlen(g_svg), 32, 32);
}

// `levels` groups or clips, each with the one before it `times` times
static Image *draw_nested(Renderer *renderer, bool clips, int levels, int times) {
    static char inside[MAX_SVG];
    size_t      used = (size_t)snprintf(inside, MAX_SVG, "<path id=\"a0\" d=\"M0 0h9v9z\"/>");
    for (int i = 1; i <= levels; i++) {
        used += (size_t)snprintf(inside + used, MAX_SVG - used, clips ? "<clipPath id=\"a%d\">" : "<g id=\"a%d\">", i);
        for (int j = 0; j < times; j++) {
            used += (size_t)snprintf(
                inside + used, MAX_SVG - used,
                clips ? "<path d=\"M0 0h9v9z\" clip-path=\"url(#a%d)\"/>" : "<use xlink:href=\"#a%d\"/>", i - 1);
        }
        used += (size_t)snprintf(inside + used, MAX_SVG - used, clips ? "</clipPath>" : "</g>");
    }
    snprintf(inside + used, MAX_SVG - used, "<path d=\"M0 0h9v9z\" clip-path=\"url(#a%d)\"/>", clips ? levels : 0);
    return draw(renderer, inside);
}

// Small files that Direct2D would draw for a long time, and it cannot be stopped. The first ones take seconds without
// the check, so that this test fails instead of waiting for ever.
static void test_slow(Renderer *renderer) {
    static const char *const SLOW[] = {
        "<path d=\"M0 0H3e6\" stroke=\"red\" stroke-dasharray=\"0.1\"/>",
        "<g stroke=\"red\" stroke-dasharray=\"0.1\"><line x2=\"3e6\"/></g>",
        "<path d=\"M0 0H3e6\" style=\"stroke:red;stroke-dasharray:.1\"/>",
        "<rect width=\"3e6\" height=\"5\" stroke=\"red\" stroke-dasharray=\"0.1\"/>",
        "<polyline points=\"0 0 3e6 0\" stroke=\"red\" stroke-dasharray=\"0.1\"/>",
        "<g transform=\"scale(1e5)\"><path d=\"M0 0H30\" stroke=\"red\" stroke-dasharray=\"0.000001\"/></g>",
        "<path id=\"l\" d=\"M0 0H3e6\"/><use xlink:href=\"#l\" stroke=\"red\" stroke-dasharray=\"0.1\"/>",
        "<g id=\"a\"><use xlink:href=\"#a\"/></g>",
    };
    ULONGLONG start = GetTickCount64();
    CHECK(draw_nested(renderer, false, 6, 8) == nullptr);
    for (size_t i = 0; i < sizeof(SLOW) / sizeof(SLOW[0]); i++) {
        CHECK(draw(renderer, SLOW[i]) == nullptr);
    }
    CHECK(draw_nested(renderer, true, 40, 2) == nullptr);
    CHECK(draw_nested(renderer, false, 40, 2) == nullptr);
    CHECK(GetTickCount64() - start < 10'000);
}

// The check must not refuse what people use
static void test_usual(Renderer *renderer) {
    static const char *const USUAL[] = {
        "<path fill=\"red\" d=\"M1 1h14v14H1z\"/>",
        "<path d=\"M1 1h14v14H1z\" fill=\"none\" stroke=\"red\" stroke-dasharray=\"1 2\"/>",
        "<defs><linearGradient id=\"g\"><stop stop-color=\"red\"/><stop offset=\"1\"/></linearGradient><clipPath "
        "id=\"c\"><circle cx=\"8\" cy=\"8\" r=\"7\"/></clipPath></defs><g clip-path=\"url(#c)\"><path id=\"p\" "
        "fill=\"url(#g)\" d=\"M0 0h9v9z\"/><use xlink:href=\"#p\" x=\"3\"/></g>",
        "",
    };
    for (size_t i = 0; i < sizeof(USUAL) / sizeof(USUAL[0]); i++) {
        Image *image = draw(renderer, USUAL[i]);
        CHECK(image != nullptr && image_bytes(image) == 32 * 32 * 4);
        image_destroy(image);
    }
    Image *image = draw_nested(renderer, false, 2, 10);
    CHECK(image != nullptr);
    image_destroy(image);
}

// Each icon that comes with Brim can be drawn
static void test_icons_of(Renderer *renderer, const char *folder) {
    static char      bytes[1024 * 1024];
    char             path[MAX_PATH];
    WIN32_FIND_DATAA found;
    size_t           count = 0;
    snprintf(path, sizeof(path), "%s\\*.svg", folder);
    HANDLE search = FindFirstFileA(path, &found);
    CHECK(search != INVALID_HANDLE_VALUE);
    do {
        FILE *file = nullptr;
        snprintf(path, sizeof(path), "%s\\%s", folder, found.cFileName);
        CHECK(fopen_s(&file, path, "rb") == 0);
        size_t length = fread(bytes, 1, sizeof(bytes), file);
        fclose(file);
        Image *image = image_create_svg(renderer, bytes, length, 32, 32);
        CHECK(image != nullptr);
        image_destroy(image);
        count++;
    } while (FindNextFileA(search, &found));
    FindClose(search);
    CHECK(count > 10);
}

// A damaged file must be refused or shown somehow, never crash
static void test_damaged(Renderer *renderer) {
    static const char WHOLE[] =
        "<svg xmlns=\"http://www.w3.org/2000/svg\" xmlns:xlink=\"http://www.w3.org/1999/xlink\" viewBox=\"0 0 9 9\"><g "
        "id=\"a\" transform=\"rotate(3)\"><path d=\"M1 1c2 3 4 5 6 7a3 3 0 0 1 2 2z\" stroke=\"red\" "
        "stroke-dasharray=\"1 2\"/></g><use xlink:href=\"#a\" x=\"2\"/><polygon points=\"1 2 3 4 5 1\"/></svg>";
    unsigned seed = 7;
    for (size_t i = 0; i < 400; i++) {
        char   svg[sizeof(WHOLE)];
        size_t length = sizeof(WHOLE) - 1;
        memcpy(svg, WHOLE, sizeof(WHOLE));
        for (int j = 0; j < 3; j++) {
            seed                      = seed * 1103515245 + 12345;
            svg[(seed >> 8) % length] = (char)(seed >> 24);
        }
        image_destroy(image_create_svg(renderer, svg, i % 2 == 0 ? length : (seed >> 8) % length, 9, 9));
    }
    CHECK(image_create_svg(renderer, "", 0, 9, 9) == nullptr);
    CHECK(image_create_svg(renderer, "text", 4, 9, 9) == nullptr);
}

void test_drawings(void) {
    CHECK(SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)));
    RendererOptions options  = { .font_family = L"Segoe UI", .icon_font = L"Segoe MDL2 Assets", .font_size = 13 };
    Renderer       *renderer = renderer_create(&options);
    CHECK(renderer != nullptr);
    test_slow(renderer);
    test_usual(renderer);
    test_icons_of(renderer, "icons\\oxygen\\32");
    test_icons_of(renderer, "icons\\oxygen\\22");
    test_damaged(renderer);
    renderer_destroy(renderer);
    CoUninitialize();
}
