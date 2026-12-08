/* A small check macro for the shell's tests: a failed check prints where
   and fails the test (STYLE.md TEST-7: never counted as a pass). */
#ifndef WPW_CHECK_H
#define WPW_CHECK_H

#include <stdio.h>
#include <stdlib.h>

static int wpw_failures;

#define CHECK(cond)                                                                                \
    do {                                                                                           \
        if (!(cond)) {                                                                             \
            fprintf(stderr, "%s:%d: check failed: %s\n", __FILE__, __LINE__, #cond);               \
            wpw_failures++;                                                                        \
        }                                                                                          \
    } while (0)

#define CHECK_DONE()                                                                               \
    do {                                                                                           \
        if (wpw_failures != 0) {                                                                   \
            fprintf(stderr, "%d checks failed\n", wpw_failures);                                   \
            return 1;                                                                              \
        }                                                                                          \
        printf("ok\n");                                                                            \
        return 0;                                                                                  \
    } while (0)

#endif
