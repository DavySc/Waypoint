#include <string.h>

#include "addsheet.h"
#include "values.h"

void wp_addsheet_init(wp_addsheet *a)
{
    memset(a, 0, sizeof *a);
    for (size_t i = 0; i < WP_ADDSHEET_MAX_STEPS; i++)
        wp_buf_init(&a->steps[i].title);
    wp_addsheet_reset(a, false, a->day, -1);
}

void wp_addsheet_free(wp_addsheet *a)
{
    for (size_t i = 0; i < WP_ADDSHEET_MAX_STEPS; i++)
        wp_buf_free(&a->steps[i].title);
}

wp_err wp_addsheet_copy(wp_addsheet *copy, const wp_addsheet *a)
{
    wp_addsheet_init(copy);
    for (size_t i = 0; i < a->step_count; i++) {
        const wp_addsheet_step *s = &a->steps[i];
        if (wp_buf_append(&copy->steps[i].title, s->title.data, s->title.len) != WP_ERR_OK) {
            wp_addsheet_free(copy);
            wp_addsheet_init(copy);
            return WP_ERR_NO_MEMORY;
        }
        copy->steps[i].key = s->key;
    }
    copy->on_day = a->on_day;
    copy->day = a->day;
    copy->part = a->part;
    copy->start = a->start;
    copy->icon = a->icon;
    copy->prio = a->prio;
    copy->next_key = a->next_key;
    copy->step_count = a->step_count;
    return WP_ERR_OK;
}

void wp_addsheet_reset(wp_addsheet *a, bool on_day, wp_date day, int part)
{
    const wp_date none = {0, 0, 0};
    a->on_day = on_day;
    a->day = on_day ? day : none;
    a->part = on_day ? part : -1;
    a->start = -1;
    a->icon = "task";
    a->prio = 0;
    a->next_key = 1;
    for (size_t i = 0; i < a->step_count; i++)
        wp_buf_clear(&a->steps[i].title);
    a->step_count = 0;
}

void wp_addsheet_put_on_todo(wp_addsheet *a)
{
    const wp_date none = {0, 0, 0};
    a->on_day = false;
    a->day = none;
    a->part = -1;
    a->start = -1;
}

void wp_addsheet_put_on_day(wp_addsheet *a, wp_date day, int part)
{
    if (a->start >= 0 && wp_values_part_of(a->start) != part)
        a->start = -1;
    a->on_day = true;
    a->day = day;
    a->part = part;
}

void wp_addsheet_set_start(wp_addsheet *a, int start)
{
    a->start = start;
    a->part = wp_values_part_of(start);
}

bool wp_addsheet_has_step(const wp_addsheet *a, int key)
{
    for (size_t i = 0; i < a->step_count; i++) {
        if (a->steps[i].key == key)
            return true;
    }
    return false;
}

void wp_addsheet_delete_step(wp_addsheet *a, int key)
{
    size_t i = 0;
    while (i < a->step_count && a->steps[i].key != key)
        i++;
    if (i == a->step_count)
        return;
    /* The slot's buffer moves to the end, so every buffer stays owned once. */
    wp_addsheet_step gone = a->steps[i];
    memmove(&a->steps[i], &a->steps[i + 1], (a->step_count - i - 1) * sizeof a->steps[0]);
    a->step_count--;
    a->steps[a->step_count] = gone;
    wp_buf_clear(&a->steps[a->step_count].title);
}

wp_err wp_addsheet_add_step(wp_addsheet *a, const uint8_t *title, size_t len)
{
    if (a->step_count == WP_ADDSHEET_MAX_STEPS)
        return WP_ERR_OK;
    wp_addsheet_step *s = &a->steps[a->step_count];
    wp_buf_clear(&s->title);
    wp_err e = wp_buf_append(&s->title, title, len);
    if (e != WP_ERR_OK)
        return e;
    s->key = a->next_key++;
    a->step_count++;
    return WP_ERR_OK;
}
