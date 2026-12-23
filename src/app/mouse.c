#include "app/mouse.h"

int mouse_wheel_steps(WPARAM wparam) {
    static int left;
    left += GET_WHEEL_DELTA_WPARAM(wparam);
    int steps = left / WHEEL_DELTA;
    left %= WHEEL_DELTA;
    return steps;
}

void mouse_track_leave(HWND window) {
    TrackMouseEvent(&(TRACKMOUSEEVENT){ .cbSize = sizeof(TRACKMOUSEEVENT), .dwFlags = TME_LEAVE, .hwndTrack = window });
}
