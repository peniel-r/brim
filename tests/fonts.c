#include "render/render.h"
#include "test.h"

#include <string.h>
#include <windows.h>

// The fonts that come with Brim may also be installed here, and an installed one wins. So this gives each of them
// another name in a folder of its own, where only the renderer can find it.

static wchar_t g_folder[MAX_PATH];

static void path_of(wchar_t *path, const char *file) {
    swprintf(path, MAX_PATH, L"%ls\\%hs", g_folder, file);
}

// Replaces the first letter of the family by Q, wherever a font writes it in UTF-16
static void copy_renamed(const char *file, const char *family) {
    static unsigned char bytes[16 * 1024 * 1024];
    wchar_t              path[MAX_PATH];
    char                 from[MAX_PATH];
    unsigned char        name[64];
    size_t               length = strlen(family), found = 0;
    FILE                *stream = nullptr;
    for (size_t i = 0; i < length; i++) {
        name[2 * i]     = 0;
        name[2 * i + 1] = (unsigned char)family[i];
    }
    snprintf(from, sizeof(from), "fonts\\%s", file);
    CHECK(fopen_s(&stream, from, "rb") == 0);
    size_t size = fread(bytes, 1, sizeof(bytes), stream);
    fclose(stream);
    CHECK(size > 1000 && size < sizeof(bytes));
    for (size_t i = 0; i + 2 * length <= size; i++) {
        if (bytes[i] == 0 && memcmp(bytes + i, name, 2 * length) == 0) {
            bytes[i + 1] = 'Q';
            found++;
        }
    }
    CHECK(found > 0);
    path_of(path, file);
    CHECK(_wfopen_s(&stream, path, L"wb") == 0);
    CHECK(fwrite(bytes, 1, size, stream) == size);
    fclose(stream);
}

static Renderer *create(const wchar_t *family, const wchar_t *fonts) {
    Renderer *renderer = renderer_create(&(RendererOptions){
        .font_family = family, .icon_font = L"Segoe MDL2 Assets", .font_size = 13, .fonts = fonts });
    CHECK(renderer != nullptr);
    return renderer;
}

static float width_of(Renderer *renderer, const wchar_t *icon, const wchar_t *font, const wchar_t *text) {
    Text *laid = text_create(renderer, icon, font, text, 1000);
    CHECK(laid != nullptr);
    float width = text_width(laid);
    text_destroy(laid);
    return width;
}

void test_fonts(void) {
    static const struct {
        const char    *file, *family; // The name that people write in their files
        const wchar_t *renamed;
    } FONTS[] = {
        { "Inter-Regular.ttf", "Inter", L"Qnter" },
        { "InterDisplay-Regular.ttf", "Inter Display", L"Qnter Display" },
        { "NotoEmoji.ttf", "Noto Emoji", L"Qoto Emoji" },
        { "NotoColorEmoji.ttf", "Noto Color Emoji", L"Qoto Color Emoji" },
        { "SymbolsNerdFont-Regular.ttf", "Symbols Nerd Font", L"Qymbols Nerd Font" },
    };
    constexpr size_t COUNT = sizeof(FONTS) / sizeof(FONTS[0]);
    wchar_t          temp[MAX_PATH], path[MAX_PATH];
    FILE            *stream = nullptr;
    CHECK(SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)));
    CHECK(GetTempPathW(MAX_PATH, temp) > 0);
    swprintf(g_folder, MAX_PATH, L"%lsbrim-fonts-%lu", temp, GetCurrentProcessId());
    CHECK(CreateDirectoryW(g_folder, nullptr));
    for (size_t i = 0; i < COUNT; i++) {
        copy_renamed(FONTS[i].file, FONTS[i].family);
    }
    path_of(path, "damaged.ttf"); // Must not keep the others from loading
    CHECK(_wfopen_s(&stream, path, L"wb") == 0 && fputs("no font", stream) >= 0 && fclose(stream) == 0);

    Renderer *with = create(L"Segoe UI", g_folder), *without = create(L"Segoe UI", nullptr);
    Renderer *missing = create(L"Segoe UI", L"C:\\no\\such\\folder"), *text = create(L"Qnter", g_folder);
    for (size_t i = 0; i < COUNT; i++) {
        CHECK(renderer_has_font(with, FONTS[i].renamed));
        CHECK(!renderer_has_font(without, FONTS[i].renamed) && !renderer_has_font(missing, FONTS[i].renamed));
    }
    CHECK(renderer_has_font(with, L"Segoe UI") && !renderer_has_font(with, L"No such font"));

    // They are used, for the text and for icons, and icons of Windows still work beside them
    CHECK(width_of(text, L"", L"", L"Hamburg") != width_of(with, L"", L"", L"Hamburg"));
    CHECK(width_of(text, L"\uE7E8", L"", L"") == width_of(with, L"\uE7E8", L"", L""));
    CHECK(width_of(with, L"\U000F0425", L"Qymbols Nerd Font", L"") > 0);
    CHECK(width_of(with, L"Hamburg", L"Qnter", L"") == width_of(text, L"", L"", L"Hamburg"));

    renderer_destroy(text);
    renderer_destroy(missing);
    renderer_destroy(without);
    renderer_destroy(with);
    for (size_t i = 0; i < COUNT; i++) {
        path_of(path, FONTS[i].file);
        DeleteFileW(path);
    }
    path_of(path, "damaged.ttf");
    DeleteFileW(path);
    RemoveDirectoryW(g_folder); // Fails if Windows still reads a font, which is not our mistake
    CoUninitialize();
}