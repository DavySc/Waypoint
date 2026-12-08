#ifndef WP_UNICODE_H
#define WP_UNICODE_H

#include <stdbool.h>
#include <stdint.h>

/* The Unicode White_Space property (SPEC 0.5), Unicode 15.1.0, the
   version of the pinned utf8proc (third_party/utf8proc/README.md). */
bool wp_unicode_is_white_space(uint32_t cp);

#endif
