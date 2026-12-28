#ifndef BRIM_TEST_H
#define BRIM_TEST_H

#include <stdio.h>
#include <stdlib.h>

#define CHECK(condition)                                                                                               \
    do {                                                                                                               \
        if (!(condition)) {                                                                                            \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition);                                       \
            exit(1);                                                                                                   \
        }                                                                                                              \
    } while (0)

void test_accessible(void);
void test_base(void);
void test_pictures(void);
void test_pipe(void);
void test_config(void);
void test_drawings(void);
void test_fonts(void);
void test_edit(void);
void test_examples(void);
void test_icons(void);
void test_settings(void);
void test_names(void);
void test_ipc(void);
void test_panels(void);
void test_runtime(void);
void test_startup(void);
void test_taskbar(void);
void test_tray(void);
void test_weather(void);
void test_widgets(void);

// The tests start only themselves as a program. Prints the arguments in the ways that tests/runtime.c needs.
int test_as_program(int argc, char **argv);

#endif
