/* The check macro of the shell's tests (as shell/windows/tests/check.h;
   STYLE.md TEST-7: a failed check is never counted as a pass). */
#ifndef WPA_CHECK_H
#define WPA_CHECK_H

#include <stdio.h>
#include <stdlib.h>

static int wpa_failures;

#define CHECK(cond)                                                                                \
    do {                                                                                           \
        if (!(cond)) {                                                                             \
            fprintf(stderr, "%s:%d: check failed: %s\n", __FILE__, __LINE__, #cond);               \
            wpa_failures++;                                                                        \
        }                                                                                          \
    } while (0)

#define CHECK_DONE()                                                                               \
    do {                                                                                           \
        if (wpa_failures != 0) {                                                                   \
            fprintf(stderr, "%d checks failed\n", wpa_failures);                                   \
            return 1;                                                                              \
        }                                                                                          \
        printf("ok\n");                                                                            \
        return 0;                                                                                  \
    } while (0)

#endif
