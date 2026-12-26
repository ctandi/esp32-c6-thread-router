// SPDX-License-Identifier: MPL-2.0
// The smallest possible test helper. Each test file is its own program.
#pragma once

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int test_checks;

#define CHECK(condition)                                                        \
    do {                                                                        \
        test_checks++;                                                          \
        if (!(condition)) {                                                     \
            printf("%s:%d: failed: %s\n", __FILE__, __LINE__, #condition);      \
            exit(1);                                                            \
        }                                                                       \
    } while (0)

#define CHECK_STR(a, b) CHECK(strcmp((a), (b)) == 0)
#define TEST_DONE() (printf("ok %-24s %d checks\n", __FILE__, test_checks), 0)
