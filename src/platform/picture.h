#ifndef BRIM_PICTURE_H
#define BRIM_PICTURE_H

#include "base/text.h"

#include <windows.h>

// Reads pictures and decodes them on a thread of its own, one after the other, so nobody waits for a disk or a
// large photo. The thread ends when there is nothing left to do. Decoding is done by Windows (WIC), so every format
// that it knows works: PNG, JPEG, GIF (its first image), BMP, ICO, TIFF, and WebP or HEIF if Windows has them.
// SVG is only read here; Direct2D draws it.

typedef struct Picture Picture;

typedef struct {
    const wchar_t *path;    // nullptr for the cover
    unsigned       cover;   // The number of the cover of what is playing, as in MediaState
    uint32_t       tray_id; // Not 0: a picture of the tray instead, as in TrayIcon
    unsigned       tray_picture;
    uint32_t       max_width, max_height; // In pixels. A larger one is made smaller, and keeps its proportions
    uint32_t       color;                 // Instead of `currentColor` in an SVG
    uint32_t       accent;                // For an icon: instead of PICTURE_ACCENT. The same as `color`: of all colors
    uint64_t       stamp;                 // Of the file that the caller has already, or 0
} PictureRequest;

#define PICTURE_ACCENT "#3daee9" // Marks the second color in the files of icons

typedef enum {
    PICTURE_FAILED, // Not there, too large or damaged
    PICTURE_SAME,   // The file has the stamp of the request
    PICTURE_PIXELS, // Rows without gaps, with 4 bytes per pixel: blue, green, red and alpha, premultiplied
    PICTURE_SVG,    // `data` is its text
} PictureKind;

typedef struct {
    PictureKind kind;
    uint32_t    width, height; // Of the pixels
    String      data;
    uint64_t    stamp;
} PictureResult;

// Sends `message` to `window` when it is done. nullptr on failure.
Picture             *picture_load(const PictureRequest *request, HWND window, UINT message);
const PictureResult *picture_result(Picture *picture); // nullptr until it is done. Valid until picture_close
void                 picture_close(Picture *picture);  // Accepts nullptr, and does not wait

bool picture_is_svg(String name); // By its ending

// For tests: the same without a thread. The result is in the arena.
PictureResult picture_read(Arena *arena, const PictureRequest *request);
// Makes pixels as in PICTURE_PIXELS smaller where needed
PictureResult picture_scale(Arena *arena, const PictureRequest *request, uint32_t width, uint32_t height, String data);

#endif
