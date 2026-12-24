#include "test.h"

int main(void) {
    static const struct {
        const char *name;
        void (*run)(void);
    } TESTS[] = { { "base", test_base },       { "pipe", test_pipe },
                  { "config", test_config },   { "ipc", test_ipc },
                  { "panels", test_panels },   { "startup", test_startup },
                  { "widgets", test_widgets }, { "accessible", test_accessible },
                  { "weather", test_weather } };
    for (size_t i = 0; i < sizeof(TESTS) / sizeof(TESTS[0]); i++) {
        TESTS[i].run();
        printf("PASS %s\n", TESTS[i].name);
        fflush(stdout);
    }
    return 0;
}
