#include "platform/look.h"

#include <windows.h>

static DWORD read_number(const wchar_t *key, const wchar_t *name, DWORD otherwise) {
    DWORD value = 0, size = sizeof(value);
    return RegGetValueW(HKEY_CURRENT_USER, key, name, RRF_RT_REG_DWORD, nullptr, &value, &size) == ERROR_SUCCESS
               ? value
               : otherwise;
}

WindowsLook look_get(void) {
    // Eight colors as R, G, B, 0: three lighter shades, the accent color, three darker ones, and another color
    enum { LIGHTER = 1, DARKER = 4 };
    BYTE  shades[32];
    DWORD size  = sizeof(shades);
    bool  dark  = read_number(L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                              L"SystemUsesLightTheme", 0) == 0;
    bool  found = RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Accent",
                               L"AccentPalette", RRF_RT_REG_BINARY, nullptr, shades, &size) == ERROR_SUCCESS &&
                  size == sizeof(shades);
    const BYTE *shade  = shades + (dark ? LIGHTER : DARKER) * 4;
    uint32_t    accent = found  ? (uint32_t)shade[0] << 16 | (uint32_t)shade[1] << 8 | shade[2]
                         : dark ? 0x4CC2FF
                                : 0x005FB8;
    return (WindowsLook){ .dark = dark, .accent = 0xFF000000 | accent };
}
