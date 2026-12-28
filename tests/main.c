#include "test.h"

int main(int argc, char **argv) {
    if (argc > 1) {
        return test_as_program(argc, argv);
    }
    static const struct {
        const char *name;
        void (*run)(void);
    } TESTS[] = { { "base", test_base },       { "pipe", test_pipe },         { "config", test_config },
                  { "ipc", test_ipc },         { "panels", test_panels },     { "startup", test_startup },
                  { "runtime", test_runtime }, { "widgets", test_widgets },   { "accessible", test_accessible },
                  { "weather", test_weather }, { "edit", test_edit },         { "settings", test_settings },
                  { "names", test_names },     { "pictures", test_pictures }, { "examples", test_examples },
                  { "tray", test_tray },       { "icons", test_icons },       { "drawings", test_drawings },
                  { "fonts", test_fonts }, { "taskbar", test_taskbar } };
    for (size_t i = 0; i < sizeof(TESTS) / sizeof(TESTS[0]); i++) {
        TESTS[i].run();
        printf("PASS %s\n", TESTS[i].name);
        fflush(stdout);
    }
    return 0;
}
