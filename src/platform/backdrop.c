#include "platform/backdrop.h"

#include <dwmapi.h>
#include <stdlib.h>

// Not all SDKs have these names
constexpr DWORD USE_DARK = 20, CORNERS = 33, BORDER_COLOR = 34, BACKDROP_TYPE = 38;
constexpr int   TYPE_NONE = 1, TYPE_MICA = 2, TYPE_ACRYLIC = 3, TYPE_MICA_ALT = 4;
constexpr int   CORNERS_SQUARE = 1, CORNERS_ROUND = 2, CORNERS_SMALL = 3;
constexpr DWORD NO_COLOR = 0xFFFFFFFE;

bool backdrop_available(void) {
    wchar_t build[16] = {};
    DWORD   size      = sizeof(build);
    return RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion", L"CurrentBuildNumber",
                        RRF_RT_REG_SZ, nullptr, build, &size) == ERROR_SUCCESS &&
           _wtoi(build) >= 22621;
}

float backdrop_radius(float radius) {
    return radius <= 0 ? 0 : radius < 6 ? 4 : 8;
}

// Blurs without a tint, for which Windows has no documented function. False if this one is gone.
static bool set_glass(HWND window, bool on) {
    typedef struct {
        int   state, flags;
        DWORD color;
        int   animation;
    } Accent;
    typedef struct {
        DWORD  attribute;
        void  *data;
        SIZE_T size;
    } Composition;
    typedef BOOL(WINAPI * SetComposition)(HWND, Composition *);
    constexpr DWORD ACCENT_POLICY = 19;
    constexpr int   DISABLED = 0, BLUR_BEHIND = 3;

    HMODULE        user32 = GetModuleHandleW(L"user32.dll");
    SetComposition set    = (SetComposition)(void (*)(void))GetProcAddress(user32, "SetWindowCompositionAttribute");
    Accent         accent = { .state = on ? BLUR_BEHIND : DISABLED };
    return set != nullptr && set(window, &(Composition){ ACCENT_POLICY, &accent, sizeof(accent) });
}

void backdrop_set(HWND window, const Backdrop *backdrop) {
    static const int TYPES[] = { [BACKDROP_NONE]     = TYPE_NONE,
                                 [BACKDROP_ACRYLIC]  = TYPE_ACRYLIC,
                                 [BACKDROP_MICA]     = TYPE_MICA,
                                 [BACKDROP_MICA_ALT] = TYPE_MICA_ALT,
                                 [BACKDROP_GLASS]    = TYPE_NONE };
    BackdropKind     kind    = backdrop->kind;
    if (kind == BACKDROP_NONE) {
        set_glass(window, false);
    } else if (kind == BACKDROP_GLASS && !set_glass(window, true)) {
        kind = BACKDROP_ACRYLIC;
    }
    BOOL    dark    = backdrop->dark;
    bool    typed   = TYPES[kind] != TYPE_NONE;
    float   radius  = kind != BACKDROP_NONE ? backdrop->radius : 0;
    int     corners = radius <= 0 ? CORNERS_SQUARE : radius < 6 ? CORNERS_SMALL : CORNERS_ROUND;
    int     others  = corners == CORNERS_SMALL ? CORNERS_ROUND : CORNERS_SMALL;
    MARGINS all = { -1, -1, -1, -1 }, none = {};
    DwmExtendFrameIntoClientArea(window, typed ? &all : &none);
    DwmSetWindowAttribute(window, USE_DARK, &dark, sizeof(dark));
    DwmSetWindowAttribute(window, CORNERS, typed ? &others : &corners, sizeof(corners));
    DwmSetWindowAttribute(window, BORDER_COLOR, &NO_COLOR, sizeof(NO_COLOR)); // Brim draws its own
    DwmSetWindowAttribute(window, BACKDROP_TYPE, &TYPES[kind], sizeof(TYPES[kind]));
    if (typed) {
        SendMessageW(window, WM_NCACTIVATE, TRUE, 0);
        DwmFlush(); // Windows only begins to draw it when the corners change after this. Until then it shows a plain
                    // color
        DwmSetWindowAttribute(window, CORNERS, &corners, sizeof(corners));
    }
}
