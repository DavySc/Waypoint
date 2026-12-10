#ifndef WP_LISTS_H
#define WP_LISTS_H

/* core/src/lists.h: the orders of section 4.  Results are indices into
   the record arrays given, allocated in `arena`; they are valid as long as
   the arena and the records are. */
#include "record.h"

/* 4.1: one group of the To-do list. */
typedef struct wp_lists_group {
    int prio;           /* 3, 2, 1, 0; -1 for the "Done" group */
    const size_t *task; /* indices into `tasks` */
    size_t count;       /* may be 0: the caller does not show the group */
} wp_lists_group;
/* 4.1: the visible tasks (task.visible) whose place is null.  Those not
   done in groups[0] prio 3, groups[1] prio 2, groups[2] prio 1, groups[3]
   prio 0; inside a group first the tasks with pos > 0, by pos, then
   created, then id; then those with pos 0, by created, then id.  Then
   groups[4] (prio -1), "Done": those whose done_at >= today_start (the
   start of today, 0.1), by done_at descending, then id.  Those done
   before today_start are in no group.  All five groups are runs of one
   array, in this order (groups[0].task is the whole list shown). */
#define WP_LISTS_TODO_GROUPS 5
wp_err wp_lists_todo(const wp_task_rec *tasks, size_t n, int64_t today_start, wp_arena *arena,
                     wp_lists_group groups[WP_LISTS_TODO_GROUPS]);

/* 4.2: one part of a day. */
typedef struct wp_lists_part {
    const size_t *task;
    size_t count;
} wp_lists_part;
/* 4.2: the visible tasks on `day`, in parts[place.part]: first those with
   a start, by start, then at, then id; then those without: first those
   with pos > 0, by pos, then at, then id; then those with pos 0, by at,
   then id. */
wp_err wp_lists_day(const wp_task_rec *tasks, size_t n, wp_date day, wp_arena *arena,
                    wp_lists_part parts[4]);

/* 4.3: the visible steps (step.visible) with step.task_index == task, by
   pos ascending, then id.  *order NULL when *count is 0. */
wp_err wp_lists_steps(const wp_step_rec *steps, size_t n, size_t task, wp_arena *arena,
                      const size_t **order, size_t *count);

#endif /* WP_LISTS_H */
