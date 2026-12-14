#ifndef WP_SUGGEST_H
#define WP_SUGGEST_H

/* core/src/suggest.h: the suggested tasks of 4.5 (the candidates, the
   taken keys, which are added), from the records of a snapshot.  Pure:
   no I/O.  What it returns is in the caller's arena, except titles, which
   point into the records (copy them before the snapshot goes), and icons,
   which are the records' or static.  The task records carry their key
   (8.1) and key_rank from items.c, as in notes.h.  The page and
   the added tasks are memory-only state the caller keeps (core.h). */
#include "record.h"

/* One added task of 4.5: its id and the key it was added with. */
typedef struct wp_suggest_added {
    wp_id task;
    const uint8_t *key;
    size_t key_len;
} wp_suggest_added;

/* One suggestion of 4.5. */
typedef struct wp_suggest_item {
    const uint8_t *title; /* UTF-8, title_len bytes, not NUL-terminated */
    size_t title_len;
    const char *icon;   /* a name of 10.6 (static) */
    int len;            /* 0..1440 */
    const char *reason; /* NUL-terminated, in the arena */
    const uint8_t *key; /* the key of the title (8.1), in the arena */
    size_t key_len;
    bool added; /* an added task that counts has this key */
} wp_suggest_item;

/* 4.5: the suggestions, in order, into *out[0..*count) (in `arena`; *out
   NULL when *count is 0).  `tasks` and `steps` are a snapshot's (by id
   ascending, `visible`, `steps_visible`, `steps_done` and `task_index`
   set: items.h); `today` and `today_start` as 0.1 reads them; `added`
   the added tasks.  WP_ERR_NO_MEMORY: *out and *count unspecified. */
wp_err wp_suggest_list(const wp_task_rec *tasks, size_t n, const wp_step_rec *steps, size_t ns,
                       wp_date today, int64_t today_start, const wp_suggest_added *added,
                       size_t added_count, wp_arena *arena, const wp_suggest_item **out,
                       size_t *count);

/* 4.5: counts[i] true when added[i] counts (visible, place null, done
   null, the key of its title equal to its key).  `counts` has
   added_count elements; `arena` is scratch for the keys. */
wp_err wp_suggest_counting(const wp_task_rec *tasks, size_t n, const wp_suggest_added *added,
                           size_t added_count, wp_arena *arena, bool *counts);

/* ---- the memory-only state of 4.5 (core.h) ---------------------------------------------- */

/* The page and the added tasks; each key is the state's own (malloc). */
typedef struct wp_suggest_state {
    wp_date day; /* the local date they belong to (9.1) */
    size_t page;
    wp_suggest_added *added;
    size_t added_count, added_cap;
} wp_suggest_state;

/* Page 0, no added task, for `today`; allocates nothing. */
void wp_suggest_state_init(wp_suggest_state *st, wp_date today);
void wp_suggest_state_free(wp_suggest_state *st);
/* `to` initialised and empty: becomes a copy of `from`.  WP_ERR_NO_MEMORY: `to` stays empty. */
wp_err wp_suggest_state_copy(const wp_suggest_state *from, wp_suggest_state *to);
/* Empty the added tasks (their keys are freed). */
void wp_suggest_state_clear(wp_suggest_state *st);
/* 9.1: when `today` is not the state's day, page 0 and no added task. */
void wp_suggest_state_today(wp_suggest_state *st, wp_date today);
/* 3.11, before the edit: room for one more added task with a copy of the key, so that
   wp_suggest_state_commit cannot fail after it. */
wp_err wp_suggest_state_reserve(wp_suggest_state *st, const uint8_t *key, size_t key_len);
/* 3.11, after the edit: `task` becomes an added task with the reserved key when `written`; the
   reservation is dropped otherwise.  Needs a wp_suggest_state_reserve before it. */
void wp_suggest_state_commit(wp_suggest_state *st, const wp_id *task, bool written);

#endif /* WP_SUGGEST_H */
