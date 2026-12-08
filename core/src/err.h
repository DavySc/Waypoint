#ifndef WP_ERR_H
#define WP_ERR_H

#include <stdio.h>
#include <stdlib.h>

typedef enum wp_err { WP_ERR_OK = 0, WP_ERR_NO_MEMORY, WP_ERR_FOLDER, WP_ERR_CACHE } wp_err;

/* Aborts with file and line when cond is false, in every build. */
#define WP_ASSERT(cond)                                                                            \
    do {                                                                                           \
        if (!(cond)) {                                                                             \
            fprintf(stderr, "%s:%d: assertion failed: %s\n", __FILE__, __LINE__, #cond);           \
            abort();                                                                               \
        }                                                                                          \
    } while (0)

#endif
