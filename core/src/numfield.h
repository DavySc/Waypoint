#ifndef WP_NUMFIELD_H
#define WP_NUMFIELD_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* `in` is what an ordinary text field would now hold (valid UTF-8).
   Writes the filtered content, 0 to 4 ASCII digits and a NUL. */
void wp_numfield_filter(const uint8_t *in, size_t len, char out[5]);
/* The field's value; false when the content is empty. */
bool wp_numfield_value(const char content[5], int *value);

#endif /* WP_NUMFIELD_H */
