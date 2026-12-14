#ifndef WP_NOTES_H
#define WP_NOTES_H

/* core/src/notes.h: "usually" over decoded records: the samples (8.2),
   U (8.3), the note of a card (8.4, 10.4) and the lines of the opened
   note (8.6).  Pure: no cache, no clock, no host.  The records carry
   their key (8.1) and measured minutes (6.4) from items.c. */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "buf.h"
#include "record.h"
#include "usually.h"

/* 8.2: the samples of a task with key `key` (key_len bytes) that is not
   tasks[not_x] (SIZE_MAX: a task that does not exist yet, 3.2, 3.11), as
   indexes into `tasks`, in the order of 8.2 (done descending, then id), at
   most three; returns how many.  `via`: a task with the key `key` whose
   `samples` (items.c, record.h) are read when worked out, so that no task
   is looked through; SIZE_MAX, or `samples` NULL: every task is. */
size_t wp_notes_key_samples(const wp_task_rec *tasks, size_t n, size_t via, const uint8_t *key,
                            size_t key_len, size_t not_x, size_t out[3]);

/* 8.2: the samples of tasks[x]. */
size_t wp_notes_samples(const wp_task_rec *tasks, size_t n, size_t x, size_t out[3]);

/* 8.2, 8.3: true and *usual = U when the key `key` has a "usually" for a
   task that is not tasks[not_x] (as wp_notes_key_samples). */
bool wp_notes_key_usual(const wp_task_rec *tasks, size_t n, size_t via, const uint8_t *key,
                        size_t key_len, size_t not_x, int *usual);

/* 8.2, 8.3: true and *usual = U when tasks[x] has a "usually". */
bool wp_notes_usual(const wp_task_rec *tasks, size_t n, size_t x, int *usual);

/* 10.3: true when tasks[x] is the running card: its id is the `task` of
   this install's run (run_task, run_len bytes; NULL when the run is
   null), it is visible and its `done` is null. */
bool wp_notes_running(const wp_task_rec *t, const uint8_t *run_task, size_t run_len);

/* 6.6: `t` is untimed today: visible, done at or after `today_start`, no segment
   names it (`timed`), and it is not the task of this install's run (`run_task`, `run_len`
   bytes; NULL when the run is null). */
bool wp_notes_untimed(const wp_task_rec *t, int64_t today_start, const uint8_t *run_task,
                      size_t run_len);

/* 8.4 as a card shows it: none on the running card (10.4) and none for
   a task that is not visible or is done.  *usual is set
   for the two "usually N" kinds. */
wp_usually_note_kind wp_notes_card(const wp_task_rec *tasks, size_t n, size_t x, bool running,
                                   int *usual);

/* 8.6 line 1: appends "Last three times: a · b · c" for tasks[x], which
   has a "usually" ("Last two times: a · b" with two samples).  On error `out` is as it was (CONV-4). */
wp_err wp_notes_last(wp_buf *out, const wp_task_rec *tasks, size_t n, size_t x);

/* 8.6 line 2 for tasks[x], which is on a day, with the note's N
   `minutes`: appends "<weekday> would ..." and sets *amber for "would be
   N over".  On error `out` is as it was. */
wp_err wp_notes_after(wp_buf *out, const wp_task_rec *tasks, size_t n, const int budget[7],
                      size_t x, int minutes, bool *amber);

#endif /* WP_NOTES_H */
