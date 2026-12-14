#ifndef WP_FIELDS_H
#define WP_FIELDS_H

/* core/src/fields.h: the fields of 0.7. */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "buf.h"
#include "items.h"
#include "views.h"

/* One dirty field.  `content` is owned by the slot: valid UTF-8 with 0.3
   applied, and for a number field 0 to 4 ASCII digits; not NUL-terminated. */
typedef struct wp_fields_slot {
    bool dirty;
    wp_field field; /* the field, as wp_fields_plain gives it */
    wp_buf content;
} wp_fields_slot;

/* One slot per create input and for the fields of 6.5 and 6.6, and one for the
   field that edits an existing value (TITLE, LENGTH, STEP_TITLE, BUDGET):
   0.7 allows at most one of those to be dirty at a time. */
typedef struct wp_fields {
    wp_fields_slot existing;
    wp_fields_slot create_task[WP_DAYS_MAX * WP_PART_COUNT]; /* by wp_field.index */
    wp_fields_slot create_todo[WP_PRIO_COUNT];               /* by wp_field.index, the priority */
    wp_fields_slot create_step;
    wp_fields_slot minutes_spent;
    wp_fields_slot add_title, add_length, add_step; /* of the add sheet (3.12) */
    wp_fields_slot typed_minutes;                   /* 6.6 */
} wp_fields;

void wp_fields_init(wp_fields *fields); /* nothing dirty; allocates nothing */
void wp_fields_free(wp_fields *fields); /* frees every slot's buffer */
/* A deep copy (wp_test_clone).  `copy` is uninitialised memory; on
   WP_ERR_NO_MEMORY it is left initialised and empty. */
wp_err wp_fields_copy(wp_fields *copy, const wp_fields *fields);

bool wp_fields_existing(wp_field_kind kind); /* TITLE, LENGTH, STEP_TITLE, BUDGET */
/* LENGTH, BUDGET, MINUTES_SPENT, ADD_LENGTH, TYPED_MINUTES */
bool wp_fields_number(wp_field_kind kind);
/* The field as the core keys it: `item` and `index` zeroed where the kind
   uses none; TITLE, LENGTH, CREATE_STEP and TYPED_MINUTES named with the task of the
   open task view get an all-zero item.  One named with another task keeps
   it, and is then never shown. */
wp_field wp_fields_plain(wp_field field, const wp_ui *ui);
bool wp_fields_equal(wp_field a, wp_field b); /* kind, item bytes, index */

/* The (plain) field is on the screen: CREATE_TASK in the Day view when
   its place is one of the days shown (10.2), CREATE_TODO (index 0..3) in
   the Day and To-do views, BUDGET in Settings; TITLE, LENGTH,
   CREATE_STEP with an all-zero item while a task view is open; STEP_TITLE
   when its step is a visible step of the open task's view (visible, and
   its task_index is the open task's index); MINUTES_SPENT when `question`
   (6.5; M3 passes false); ADD_TITLE, ADD_LENGTH, ADD_STEP while the add
   sheet is open (3.12); TYPED_MINUTES with an all-zero item when `typed`
   (6.6: a task view is open and its task is untimed today). */
bool wp_fields_shown(wp_field field, const wp_ui *ui, const wp_items *items, bool question,
                     bool typed);

/* Append what the (plain) field shows (0.7): its dirty content; else, for
   a field that edits an existing value, that value (a title as it is; a
   length or budget in plain decimal digits, "0" for 0; a task or step not
   in the snapshot reads as its defaults); else nothing (the create inputs
   and 6.5's field are empty when not dirty). */
wp_err wp_fields_content(wp_buf *out, const wp_fields *fields, wp_field field, const wp_ui *ui,
                         const wp_items *items);

/* Append what the field holds when an ordinary text field would hold
   `text` (`len` bytes, as the shell passed it): wp_input_clean (0.3),
   then for a number field the filter of 0.7 (wp_numfield_filter). */
wp_err wp_fields_entered(wp_buf *out, wp_field_kind kind, const uint8_t *text, size_t len);

/* 0.7, the test, for the (plain) field: `content` cleaned by 0.3 (not
   filtered) differs from `was`.  `was`: with `before` (has_before true)
   wp_fields_entered(before); without, wp_fields_content when the field is
   shown (`shown`), else "".  `scratch` holds the texts compared. */
wp_err wp_fields_is_input(const wp_fields *fields, wp_field field, const uint8_t *content,
                          size_t len, bool has_before, const uint8_t *before, size_t before_len,
                          bool shown, const wp_ui *ui, const wp_items *items, wp_arena *scratch,
                          bool *input);

/* Input in the (plain, shown) field, after the 0.7 commit of another
   field: the new content is wp_fields_entered(content); `was` is
   wp_fields_entered(before) with `before`, else wp_fields_content.  The
   field becomes dirty with the new content when it is dirty already or
   the new content differs from `was`; otherwise nothing.  The new content
   is built first and swapped in: on WP_ERR_NO_MEMORY nothing changed. */
wp_err wp_fields_input(wp_fields *fields, wp_field field, const uint8_t *content, size_t len,
                       bool has_before, const uint8_t *before, size_t before_len, const wp_ui *ui,
                       const wp_items *items, wp_arena *scratch);

/* The slot of a dirty (plain) field, or NULL when it is not dirty.  The
   pointer is valid until the next call that changes `fields`. */
const wp_fields_slot *wp_fields_dirty(const wp_fields *fields, wp_field field);
/* The dirty field that edits an existing value: true and *field, or false. */
bool wp_fields_existing_dirty(const wp_fields *fields, wp_field *field);
/* The field is no longer dirty (its buffer keeps its memory, MEM-7). */
void wp_fields_clean(wp_fields *fields, wp_field field);

/* 0.7 discards. */
/* TITLE, LENGTH, STEP_TITLE, CREATE_STEP, TYPED_MINUTES */
void wp_fields_discard_task_view(wp_fields *fields);
void wp_fields_discard_all(wp_fields *fields); /* entering "Folder unavailable" (1.10) */
void wp_fields_discard_add(wp_fields *fields); /* the add sheet closes (3.12) */
/* A dirty STEP_TITLE whose step is no longer a visible step of the open
   task's view, MINUTES_SPENT when not `question`, and TYPED_MINUTES when
   not `typed` (as wp_fields_shown). */
void wp_fields_discard_gone(wp_fields *fields, const wp_ui *ui, const wp_items *items,
                            bool question, bool typed);

#endif /* WP_FIELDS_H */
