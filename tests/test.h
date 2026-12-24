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
void test_pipe(void);
void test_config(void);
void test_ipc(void);
void test_panels(void);
void test_startup(void);
void test_weather(void);
void test_widgets(void);

#endif
