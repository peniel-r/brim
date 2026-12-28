#include "platform/taskbar.h"
#include "test.h"

#include <shellapi.h>

// Only the arithmetic: applying a mode would change the taskbar of the PC that runs the tests
void test_taskbar(void) {
    CHECK(taskbar_state_for(0, TASKBAR_SHOW) == 0);
    CHECK(taskbar_state_for(ABS_ALWAYSONTOP, TASKBAR_SHOW) == ABS_ALWAYSONTOP);
    CHECK(taskbar_state_for(ABS_ALWAYSONTOP, TASKBAR_AUTO_HIDE) == (ABS_ALWAYSONTOP | ABS_AUTOHIDE));
    CHECK(taskbar_state_for(ABS_AUTOHIDE, TASKBAR_HIDDEN) == ABS_AUTOHIDE);
    CHECK(taskbar_state_for(0xFF00 | ABS_ALWAYSONTOP, TASKBAR_HIDDEN) ==
          (ABS_ALWAYSONTOP | ABS_AUTOHIDE)); // Other bits are not ours
}
