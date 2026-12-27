#include "app/pictures.h"

#include "app/draw.h"
#include "app/popup.h"
#include "app/state.h"
#include "base/log.h"
#include "platform/media.h"
#include "platform/picture.h"
#include "platform/tray_table.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

constexpr size_t   MAX_ENTRIES = 256;             // One panel cannot show more
constexpr size_t   KEEP_COUNT  = 64;              // Beyond these two, those that are not shown go
constexpr size_t   KEEP_BYTES  = 2 * 1024 * 1024; // Such as 50 covers
constexpr uint64_t SHOWN_MS    = 2000;            // A picture that was drawn since then counts as shown
constexpr size_t   PATH_CAP    = 1024;
constexpr float    ICON_SIZE = 16.0f / 14; // Of the drawing, for a font of size 1: as large as an icon of Windows looks
constexpr float    ICON_ROOM = 18.0f / 14; // Some drawings are wider

typedef struct Entry Entry;
struct Entry {
    Entry   *next;
    uint32_t width, height; // In pixels
    uint32_t color;         // 0 for what has its own
    uint32_t accent;        // Of an icon, or 0
    Picture *loading;       // nullptr if nothing is on its way
    Image   *image;         // nullptr before the first time, or if that failed
    bool     failed;
    bool     check; // The file may have changed
    uint64_t stamp; // Of the file
    uint64_t drawn_ms;
    size_t   length;
    char     name[];
};

static Entry *g_entries;

static String name_of(Entry *entry) {
    return str_view(entry->name, entry->length);
}

static void free_entry(Entry *entry) {
    picture_close(entry->loading);
    image_destroy(entry->image);
    free(entry);
}

// The icon of the tray that it is a picture of, or 0
static uint32_t tray_id(String name) {
    uint32_t id;
    unsigned picture;
    return tray_picture_parse(name, &id, &picture) ? id : 0;
}

// Where the file is. False if the name is too long.
static bool find_path(String name, wchar_t *path) {
    const wchar_t *end    = wcsrchr(g_app.config_path, L'\\');
    WideString     wide   = str_to_wide(g_app.scratch, name);
    bool           whole  = wcschr(wide.data, L':') != nullptr || wide.data[0] == L'\\' || wide.data[0] == L'/';
    int            folder = whole || end == nullptr ? 0 : (int)(end - g_app.config_path) + 1;
    bool           fits   = swprintf(path, PATH_CAP, L"%.*ls%ls", folder, g_app.config_path, wide.data) >= 0;
    arena_clear(&g_app.scratch);
    return fits;
}

bool pictures_exist(String name) {
    wchar_t path[PATH_CAP];
    if (name.length == 0 || media_is_cover(name) || tray_id(name) != 0) {
        return true;
    }
    bool found = find_path(name, path);
    // Another computer may take long to answer
    return found && ((path[0] == L'\\' && path[1] == L'\\') || GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES);
}

static void load(Entry *entry) {
    wchar_t        path[PATH_CAP];
    String         name    = name_of(entry);
    bool           cover   = media_is_cover(name);
    PictureRequest request = { .path       = path,
                               .cover      = media_cover_number(name),
                               .max_width  = entry->width,
                               .max_height = entry->height,
                               .color      = entry->color,
                               .accent     = entry->accent,
                               .stamp      = entry->stamp };
    entry->check           = false;
    bool tray              = tray_picture_parse(name, &request.tray_id, &request.tray_picture);
    if (cover || tray) {
        request.path = nullptr;
    }
    if (cover || tray || find_path(name, path)) {
        entry->loading = picture_load(&request, g_app.window, WM_BRIM_PICTURE);
    }
}

// Makes room: first goes what was not shown for the longest time
static void drop_old(uint64_t now) {
    for (;;) {
        size_t  count = 0, bytes = 0;
        Entry **oldest = nullptr;
        for (Entry **link = &g_entries; *link != nullptr; link = &(*link)->next) {
            count++;
            bytes += (*link)->image != nullptr ? image_bytes((*link)->image) : 0;
            if ((*link)->drawn_ms + SHOWN_MS < now && (oldest == nullptr || (*link)->drawn_ms < (*oldest)->drawn_ms)) {
                oldest = link;
            }
        }
        if (oldest == nullptr || (count <= KEEP_COUNT && bytes <= KEEP_BYTES)) {
            return;
        }
        Entry *entry = *oldest;
        *oldest      = entry->next;
        free_entry(entry);
    }
}

static Entry *add(String name, uint32_t width, uint32_t height, uint32_t color, uint32_t accent) {
    size_t count = 0;
    drop_old(GetTickCount64());
    for (const Entry *entry = g_entries; entry != nullptr; entry = entry->next) {
        count++;
    }
    Entry *entry = count < MAX_ENTRIES ? calloc(1, sizeof(Entry) + name.length) : nullptr;
    if (entry != nullptr) {
        entry->next   = g_entries;
        entry->width  = width;
        entry->height = height;
        entry->color  = color;
        entry->accent = accent;
        entry->length = name.length;
        memcpy(entry->name, name.data, name.length);
        g_entries = entry;
        load(entry);
    }
    return entry;
}

// What to show until the right one is there: the same in another size or color, or the cover or icon before this one
static const Image *find_similar(String name) {
    const Entry *best = nullptr;
    uint32_t     tray = tray_id(name);
    for (Entry *entry = g_entries; entry != nullptr; entry = entry->next) {
        bool similar = StrEq(name_of(entry), name) || (media_is_cover(name) && media_is_cover(name_of(entry))) ||
                       (tray != 0 && tray == tray_id(name_of(entry)));
        if (similar && entry->image != nullptr && (best == nullptr || entry->drawn_ms > best->drawn_ms)) {
            best = entry;
        }
    }
    return best != nullptr ? best->image : nullptr;
}

static void show(Surface *surface, String name, float x, float y, float width, float height, float radius,
                 uint32_t color, uint32_t accent) {
    float    px   = surface_scale(surface);
    uint32_t wide = (uint32_t)(width * px + 0.5f), high = (uint32_t)(height * px + 0.5f);
    uint32_t key   = picture_is_svg(name) ? color | 0xFF000000 : 0;
    Entry   *entry = g_entries;
    if (name.length == 0 || !(width > 0) || !(height > 0) || wide == 0 || high == 0) {
        return;
    }
    while (entry != nullptr && !(entry->width == wide && entry->height == high && entry->color == key &&
                                 entry->accent == accent && StrEq(name_of(entry), name))) {
        entry = entry->next;
    }
    entry = entry != nullptr ? entry : add(name, wide, high, key, accent);
    if (entry == nullptr) {
        return;
    }
    if (entry->check && entry->loading == nullptr) {
        load(entry);
    }
    entry->drawn_ms = GetTickCount64();
    // An icon that has failed has a newer picture already, which is on its way
    bool         final = entry->image != nullptr || (entry->failed && tray_id(name) == 0);
    const Image *image = final ? entry->image : find_similar(name);
    if (image != nullptr) {
        surface_image(surface, image, x, y, width, height, radius, key != 0 ? (float)(color >> 24) / 255 : 1);
    }
}

void pictures_draw(Surface *surface, String name, float x, float y, float width, float height, float radius,
                   uint32_t color) {
    show(surface, name, x, y, width, height, radius, color, 0);
}

void pictures_make_room(Text *text, const Icon *icon, float font_size) {
    if (text != nullptr && icon->file != 0) {
        text_set_picture(text, icon->file, font_size * ICON_ROOM);
    }
}

void pictures_text(Surface *surface, const Style *style, const Text *text, float x, float y, float height,
                   uint32_t color) {
    const IconSet *icons = &g_app.active->config.icons;
    float          room  = 0;
    String         file  = icons_file(icons, text_picture(text, &room));
    if (file.length > 0) {
        char     name[sizeof(icons->path) + 128];
        float    px     = surface_scale(surface);
        IconSize size   = icons_size(room / ICON_ROOM * ICON_SIZE * px);
        float    side   = (float)size.pixels / px;
        bool     usual  = !style->contrast && ((color ^ style->foreground) & 0xFFFFFF) == 0;
        uint32_t accent = (usual ? style->accent : color) | 0xFF000000;
        snprintf(name, sizeof(name), "%s\\%u\\" STR_FMT ".svg", icons->path, icons->large ? size.folder : 22,
                 STR_ARG(file));
        // Its margin may reach beyond the room
        show(surface, s(name), x + (room - side) / 2, y + (height - side) / 2, side, side, 0, color, accent);
    }
    surface_text(surface, text, x, y, height, color);
}

static void take(Entry *entry, const PictureResult *result) {
    bool   failed = entry->failed;
    Image *image  = nullptr;
    if (result->kind == PICTURE_SAME) {
        return;
    }
    if (result->kind == PICTURE_PIXELS) {
        image = image_create(g_app.renderer, result->data.data, result->width, result->height);
    } else if (result->kind == PICTURE_SVG) {
        image = image_create_svg(g_app.renderer, result->data.data, result->data.length, entry->width, entry->height);
    }
    image_destroy(entry->image);
    entry->image  = image;
    entry->stamp  = result->stamp;
    entry->failed = image == nullptr;
    if (entry->failed && !failed && !media_is_cover(name_of(entry)) &&
        tray_id(name_of(entry)) == 0) { // Those may have a newer one
        char   text[256];
        String name = str_clip(name_of(entry), 160);
        snprintf(text, sizeof(text), "the picture '" STR_FMT "' %s", STR_ARG(name),
                 result->stamp == 0 ? "is not there" : "cannot be read");
        log_add(s(text));
    }
}

void pictures_arrived(void) {
    bool news = false;
    for (Entry *entry = g_entries; entry != nullptr && g_app.renderer != nullptr; entry = entry->next) {
        const PictureResult *result = entry->loading != nullptr ? picture_result(entry->loading) : nullptr;
        if (result != nullptr) {
            news = news || result->kind != PICTURE_SAME;
            take(entry, result);
            picture_close(entry->loading);
            entry->loading = nullptr;
        }
    }
    if (news) {
        draw_all();
        popup_redraw();
    }
}

void pictures_check(void) {
    for (Entry *entry = g_entries; entry != nullptr; entry = entry->next) {
        entry->check = !media_is_cover(name_of(entry)) && tray_id(name_of(entry)) == 0;
    }
}

void pictures_clear(void) {
    while (g_entries != nullptr) {
        Entry *entry = g_entries;
        g_entries    = entry->next;
        free_entry(entry);
    }
}
