#ifndef WP_RECORD_H
#define WP_RECORD_H

/* core/src/record.h: the effective values (1.6) of one task, step or the
   settings, decoded.  items.c (WO-3.05) fills them from the cache. */
#include "waypoint.h" /* wp_id */
#include "buf.h"
#include "day.h" /* wp_date */
#include "json.h"
#include "repeat.h"

/* A task's `place` (2.1). */
typedef struct wp_place {
    bool on_day; /* false: `place` is null (the To-do list); then the rest is 0 */
    wp_date day;
    int part;  /* 0 anytime, 1 morning, 2 afternoon, 3 evening */
    int start; /* time of day 0..1439, or -1 for null */
    int64_t at;
} wp_place;

typedef struct wp_task_rec {
    wp_id id;             /* "t" + 16 lowercase hex, NUL-terminated */
    const uint8_t *title; /* UTF-8, not NUL-terminated, title_len bytes; points
                              into the arena given to wp_record_task_set, or to
                              a static "" */
    size_t title_len;
    int64_t created;
    const char *icon; /* static: wp_values_icon_name */
    int prio;         /* 0..3 */
    wp_place place;
    int64_t pos;     /* 0 <= pos < 2^53: the hand position (3.6); 0 none */
    int len;         /* 0..1440 */
    bool done;       /* `done` is not null */
    int64_t done_at; /* its time when done, else 0 */
    int kept;        /* 0..1440 */
    bool deleted;
    /* 2.7 (docs/PLAN.md "Repeating tasks"): its own `repeat` (every
       WP_REPEAT_NEVER for null), its own `occ` when allowed, and whether
       it has an allowed `place` entry. */
    wp_repeat_rule repeat;
    bool has_occ;
    wp_id occ_task;
    wp_date occ_day;
    bool own_place;
    /* Set by items.c (WO-3.05), not here; init sets them to false and 0. */
    bool visible;         /* 2.6 */
    size_t steps_visible; /* its visible steps (2.6); of an occurrence its series' */
    size_t steps_done;    /* of those, the ones whose `done` (its tick) is true */
    /* 2.7, set by items.c.  An occurrence's title, created, icon, prio,
       len and kept are its series' and its place, while it follows the
       series, is the series' place on its rule day. */
    bool occurrence;
    bool unwritten;         /* an occurrence the cache has no entry for (items.c: of the window) */
    bool series;            /* a series (never visible) */
    size_t series_index;    /* of an occurrence: its series in the snapshot, or SIZE_MAX */
    wp_date rule_day;       /* of an occurrence */
    wp_repeat repeat_shown; /* 3.13: what its repeat control and card show */
    const wp_id *ticks;     /* of an occurrence: the steps ticked on it (its own
                              fields named by a step id that hold true), by id */
    size_t tick_count;
    const uint8_t *key; /* 8.1, key_len bytes in the items arena; init: ""; of an
                           occurrence its series' */
    size_t key_len;
    /* Set by items.c: the record's own values of what an occurrence reads
       from its series (2.7), kept so that it can be worked out again when
       the series changes without rereading the item. */
    struct {
        const uint8_t *title;
        size_t title_len;
        int64_t created;
        const char *icon;
        int prio;
        int len;
        int kept;
        wp_place place;
        const uint8_t *key; /* 8.1 of its own title */
        size_t key_len;
    } own;
    int64_t measured; /* 6.4: measured minutes, from every segment of the task */
    bool timed;       /* 6.6: some segment (typed or not, of any install) names the task */
    /* Set by items.c (docs/PERF.md); init: NULL and 0.  The tasks that count as samples
       (8.2: visible, done, measured >= 1) with this task's key, as indexes, in the order of
       8.2, this task itself included when it counts; NULL: not worked out (notes.c then
       looks through every task). */
    const size_t *samples;
    size_t sample_count;
    /* Set by items.c (docs/PERF.md); init: 0.  The task's place, from 0, among all the snapshot's
       tasks ordered by key (8.1, byte order) and then id. */
    size_t key_rank;
} wp_task_rec;

/* A segment (2.3) whose effective `seg` is not null. */
typedef struct wp_seg_rec {
    const uint8_t *task; /* any string, not NUL-terminated; arena or static "" */
    size_t task_len;
    const uint8_t *by; /* the install that wrote it; as `task` */
    size_t by_len;
    int64_t start, end; /* end > start */
    bool typed;         /* 2.3: the fifth member `"typed": true` (6.6) */
} wp_seg_rec;

typedef struct wp_step_rec {
    wp_id id;            /* "s" + 16 lowercase hex, NUL-terminated */
    const uint8_t *task; /* any string (2.2), not NUL-terminated; arena or static "" */
    size_t task_len;
    const uint8_t *title; /* as for a task */
    size_t title_len;
    const char *icon; /* static: wp_values_icon_name (D-I-1) */
    int64_t pos;      /* 0 <= pos < 2^53 */
    bool done;
    bool deleted;
    /* Set by items.c; init sets SIZE_MAX and false. */
    size_t task_index; /* index in the snapshot's tasks of the task whose
                              id equals `task`, or SIZE_MAX */
    bool visible;      /* 2.6 */
} wp_step_rec;

/* Every field at its default (2.1, 2.2, 2.5).  `id` is copied (17
   characters and its NUL). */
void wp_record_task_init(wp_task_rec *task, const char id[18]);
void wp_record_step_init(wp_step_rec *step, const char id[18]);
void wp_record_budget_init(int budget[7]); /* 480 each */

/* Set one field from its value `node` of `doc`.  The caller has checked
   the value with wp_values_allowed for this kind, so nothing is checked
   again.  Strings are copied into `arena`; the record points there, and
   `doc` may be freed afterwards.  A field name the kind does not have
   changes nothing and returns WP_ERR_OK.  WP_ERR_NO_MEMORY: the record is
   as it was. */
wp_err wp_record_task_set(wp_task_rec *task, const uint8_t *field, size_t field_len,
                          const wp_json_doc *doc, size_t node, wp_arena *arena);
wp_err wp_record_step_set(wp_step_rec *step, const uint8_t *field, size_t field_len,
                          const wp_json_doc *doc, size_t node, wp_arena *arena);
/* 2.3: `node` is an allowed `seg` value; *present false for null.  The
   task and by strings are copied into `arena`.  WP_ERR_NO_MEMORY. */
wp_err wp_record_seg_set(wp_seg_rec *seg, bool *present, const wp_json_doc *doc, size_t node,
                         wp_arena *arena);
/* The value node of member `name` of the object `node`, or WP_JSON_NONE. */
size_t wp_record_member(const wp_json_doc *doc, size_t node, const char *name);
/* 2.5: `node` is an allowed budget (7 integers 0..1440). */
void wp_record_budget_set(int budget[7], const wp_json_doc *doc, size_t node);

#endif /* WP_RECORD_H */
