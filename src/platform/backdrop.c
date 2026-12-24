#include "platform/backdrop.h"

#include <dwmapi.h>
#include <stdlib.h>

// Not all SDKs have these names
constexpr DWORD USE_DARK = 20, CORNERS = 33, BORDER_COLOR = 34, BACKDROP_TYPE = 38;
constexpr int   TYPE_NONE = 1, TYPE_ACRYLIC = 3;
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

void backdrop_set(HWND window, const Backdrop *backdrop) {
    BOOL    dark    = backdrop->dark;
    int     type    = backdrop->on ? TYPE_ACRYLIC : TYPE_NONE;
    float   radius  = backdrop->on ? backdrop->radius : 0;
    int     corners = radius <= 0 ? CORNERS_SQUARE : radius < 6 ? CORNERS_SMALL : CORNERS_ROUND;
    int     others  = corners == CORNERS_SMALL ? CORNERS_ROUND : CORNERS_SMALL;
    MARGINS all = { -1, -1, -1, -1 }, none = {};
    DwmExtendFrameIntoClientArea(window, backdrop->on ? &all : &none);
    DwmSetWindowAttribute(window, USE_DARK, &dark, sizeof(dark));
    DwmSetWindowAttribute(window, CORNERS, backdrop->on ? &others : &corners, sizeof(corners));
    DwmSetWindowAttribute(window, BORDER_COLOR, &NO_COLOR, sizeof(NO_COLOR)); // Brim draws its own
    DwmSetWindowAttribute(window, BACKDROP_TYPE, &type, sizeof(type));
    if (backdrop->on) {
        SendMessageW(window, WM_NCACTIVATE, TRUE, 0);
        DwmFlush(); // Windows only begins to blur when the corners change after this. Until then it shows a plain color
        DwmSetWindowAttribute(window, CORNERS, &corners, sizeof(corners));
    }
}
