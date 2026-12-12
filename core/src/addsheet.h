#ifndef WP_ADDSHEET_H
#define WP_ADDSHEET_H

/* core/src/addsheet.h: the draft of the add sheet (3.12), in memory only.
   Whether the sheet is open is wp_ui.add_open (views.c); its three inputs
   are fields (fields.c). */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "buf.h"
#include "day.h"

enum { WP_ADDSHEET_MAX_STEPS = 100 }; /* 3.12 */

/* A draft step: a cleaned title (3.1), owned by the slot, not
   NUL-terminated, and its key. */
typedef struct wp_addsheet_step {
    int key;
    wp_buf title;
} wp_addsheet_step;

typedef struct wp_addsheet {
    bool on_day;      /* false: the To-do list */
    wp_date day;      /* on_day: the day */
    int part;         /* on_day: 0..3; else -1 */
    int start;        /* a time of day, or -1 */
    const char *icon; /* a static name of 10.6 */
    int prio;         /* 0..3 */
    int next_key;     /* the key of the next draft step: 1 for the first */
    size_t step_count;
    wp_addsheet_step steps[WP_ADDSHEET_MAX_STEPS];
} wp_addsheet;

void wp_addsheet_init(wp_addsheet *a); /* an empty draft; allocates nothing */
void wp_addsheet_free(wp_addsheet *a); /* frees every step's buffer */
/* A deep copy (wp_test_clone).  `copy` is uninitialised memory; on
   WP_ERR_NO_MEMORY it is left initialised and empty. */
wp_err wp_addsheet_copy(wp_addsheet *copy, const wp_addsheet *a);

/* 3.12: the draft of a sheet opened on `day` and `part` (on_day), or on
   the To-do list: icon "task", priority 0, no start, no draft steps.  The
   buffers of the old steps keep their memory (MEM-7). */
void wp_addsheet_reset(wp_addsheet *a, bool on_day, wp_date day, int part);

void wp_addsheet_put_on_todo(wp_addsheet *a);
/* The start stays only when partOf(start) is `part`. */
void wp_addsheet_put_on_day(wp_addsheet *a, wp_date day, int part);
void wp_addsheet_set_start(wp_addsheet *a, int start); /* and the part partOf(start) */
/* The draft has a step with this key. */
bool wp_addsheet_has_step(const wp_addsheet *a, int key);
void wp_addsheet_delete_step(wp_addsheet *a, int key);
/* Add a draft step with the cleaned, not empty title `title` (`len`
   bytes) and the next key, at the end; with WP_ADDSHEET_MAX_STEPS steps
   already, nothing.  WP_ERR_NO_MEMORY: nothing changed. */
wp_err wp_addsheet_add_step(wp_addsheet *a, const uint8_t *title, size_t len);

#endif /* WP_ADDSHEET_H */
