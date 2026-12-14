/* Checks of core/src/notes.h against harness/vectors notes.tsv: the samples of 8.2 over records,
   U (8.3), the note of a card (8.4, none on the running card of 10.4) and the lines of the
   opened note (8.6). */
// covers: 8.2, 8.3, 8.4, 8.6, 10.4, 3.2, 6.6
#include <stdlib.h>
#include <string.h>

#include "buf.h"
#include "notes.h"
#include "vec.h"
#include "vec_buf.h"

enum { MAX_RECS = 16 };

static wp_task_rec recs[MAX_RECS];
static uint8_t *keys[MAX_RECS];
static size_t rec_count;

static void add_task(const vec_file *v)
{
    if (rec_count == MAX_RECS)
        vec_die("%s:%ld: too many task rows", v->path, v->number);
    wp_task_rec *t = &recs[rec_count];
    const char *id = vec_str(v, 1);
    if (strlen(id) != 17)
        vec_die("%s:%ld: bad id %s", v->path, v->number, id);
    wp_record_task_init(t, id);
    t->visible = vec_int(v, 2) != 0;
    t->done = vec_int(v, 3) != 0;
    t->done_at = vec_int(v, 4);
    t->measured = vec_int(v, 5);
    size_t key_len;
    keys[rec_count] = vec_bytes(v, 6, &key_len);
    t->key = keys[rec_count] ? keys[rec_count] : (const uint8_t *)"";
    t->key_len = key_len;
    t->len = (int)vec_int(v, 7);
    t->kept = (int)vec_int(v, 8);
    const char *day = vec_str(v, 9);
    if (strcmp(day, "-") != 0) {
        t->place.on_day = true;
        if (!wp_day_parse((const uint8_t *)day, strlen(day), &t->place.day))
            vec_die("%s:%ld: bad day %s", v->path, v->number, day);
    }
    rec_count++;
}

static void clear_tasks(void)
{
    for (size_t i = 0; i < rec_count; i++)
        free(keys[i]);
    rec_count = 0;
}

static const char *kind_name(wp_usually_note_kind k)
{
    static const char *names[] = {"none", "guess", "amber", "grey"};
    return (unsigned)k < 4 ? names[k] : "?";
}

/* `fn` appends to a buffer: with every room from 0 to the length of `want` and the allocation
   failing, it either fits or leaves the buffer as it was (CONV-4); with room it gives `want`. */
typedef wp_err (*append_fn)(wp_buf *b, const void *arg);

static void check_text(const vec_file *v, const char *rules, const char *what, append_fn fn,
                       const void *arg, const char *want, bool every_room)
{
    size_t n = strlen(want);
    for (size_t room = every_room ? 0 : n; room <= n + 1; room++) {
        wp_buf b;
        vec_buf_room(&b, room);
        wp_buf_fail_after(0);
        wp_err e = fn(&b, arg);
        wp_buf_fail_after(-1);
        if (e == WP_ERR_OK)
            vec_check(vec_buf_is(&b, want), v, rules, "%s is wrong (want \"%s\")", what, want);
        else
            vec_check(e == WP_ERR_NO_MEMORY && vec_buf_is(&b, ""), v, rules,
                      "a failed %s left the buffer changed (room %zu)", what, room);
        wp_buf_free(&b);
    }
}

typedef struct case_args {
    size_t x;
    int budget[7];
    int minutes;
    bool amber;
} case_args;

static wp_err append_last(wp_buf *b, const void *arg)
{
    const case_args *c = arg;
    return wp_notes_last(b, recs, rec_count, c->x);
}

static wp_err append_after(wp_buf *b, const void *arg)
{
    case_args *c = (case_args *)arg;
    return wp_notes_after(b, recs, rec_count, c->budget, c->x, c->minutes, &c->amber);
}

static void check_case(const vec_file *v, bool every_room)
{
    case_args c = {0};
    c.x = (size_t)vec_int(v, 1);
    const char *budget = vec_str(v, 3);
    for (int d = 0; d < 7; d++) {
        c.budget[d] = atoi(budget);
        budget = strchr(budget, ',');
        budget = budget ? budget + 1 : "";
    }
    c.minutes = (int)vec_int(v, 4);
    if (c.x >= rec_count)
        vec_die("%s:%ld: X out of range", v->path, v->number);

    /* 8.2: the samples, in order. */
    size_t s[3];
    size_t count = wp_notes_samples(recs, rec_count, c.x, s);
    char got[64] = "", *p = got;
    for (size_t i = 0; i < count; i++)
        p += snprintf(p, sizeof got - (size_t)(p - got), i ? ",%zu" : "%zu", s[i]);
    const char *want = strcmp(vec_str(v, 5), "-") == 0 ? "" : vec_str(v, 5);
    vec_check(strcmp(got, want) == 0, v, "8.2", "samples %s, want %s", got, want);

    /* 8.3: U. */
    int usual = -7;
    bool has = wp_notes_usual(recs, rec_count, c.x, &usual);
    long long want_u = vec_int(v, 6);
    vec_check(has == (want_u >= 0) && (!has || usual == want_u), v, "8.3",
              "usually %d (has %d), want %lld", usual, has, want_u);
    /* 8.2, 8.3: the U of x's key for a task that does not exist yet (3.2, 3.11). */
    usual = -7;
    has = wp_notes_key_usual(recs, rec_count, SIZE_MAX, recs[c.x].key, recs[c.x].key_len, SIZE_MAX,
                             &usual);
    want_u = vec_int(v, 12);
    vec_check(has == (want_u >= 0) && (!has || usual == want_u), v, "8.2, 3.2",
              "the key's usually %d (has %d), want %lld", usual, has, want_u);

    /* 10.3, 8.4, 10.4: the running card and the card's note. */
    const char *run = vec_str(v, 2);
    bool none = strcmp(run, "-") == 0;
    bool running =
        wp_notes_running(&recs[c.x], none ? NULL : (const uint8_t *)run, none ? 0 : strlen(run));
    int card_usual = 0;
    wp_usually_note_kind kind = wp_notes_card(recs, rec_count, c.x, running, &card_usual);
    vec_check(strcmp(kind_name(kind), vec_str(v, 7)) == 0, v, "8.4, 10.4",
              "the card's note is %s, want %s", kind_name(kind), vec_str(v, 7));
    if (kind == WP_USUALLY_NOTE_AMBER || kind == WP_USUALLY_NOTE_GREY)
        vec_check(card_usual == vec_int(v, 8), v, "8.4", "the card's N is %d, want %s", card_usual,
                  vec_str(v, 8));

    /* 8.6: the two lines. */
    check_text(v, "8.6", "the line of the last three times", append_last, &c, vec_str(v, 9),
               every_room);
    if (recs[c.x].place.on_day) {
        check_text(v, "8.6", "the line of the day", append_after, &c, vec_str(v, 10), every_room);
        vec_check(c.amber == (vec_int(v, 11) != 0), v, "8.6", "amber %d, want %s", c.amber,
                  vec_str(v, 11));
    } else {
        vec_check(strcmp(vec_str(v, 10), "-") == 0, v, "8.6", "a line of the day is expected");
    }
}

int main(int argc, char **argv)
{
    long cases = 0;
    vec_file v;
    vec_open(&v, vec_path(argc, argv, "notes.tsv"));
    while (vec_next(&v)) {
        const char *kind = vec_str(&v, 0);
        if (strcmp(kind, "task") == 0) {
            add_task(&v);
        } else if (strcmp(kind, "case") == 0) {
            check_case(&v, cases++ % 7 == 0);
            clear_tasks();
        } else {
            vec_die("%s:%ld: unknown vector kind %s", v.path, v.number, kind);
        }
    }
    clear_tasks();
    /* 6.6: untimed today, condition by condition. */
    wp_task_rec t;
    memset(&t, 0, sizeof t);
    memcpy(t.id.text, "t0000000000000001", 18);
    t.visible = t.done = true;
    t.done_at = 1000;
    const uint8_t *own = (const uint8_t *)"t0000000000000001",
                  *other = (const uint8_t *)"t0000000000000002";
    vec_check(wp_notes_untimed(&t, 1000, NULL, 0) && wp_notes_untimed(&t, 1000, other, 17) &&
                  !wp_notes_untimed(&t, 1000, own, 17) && wp_notes_untimed(&t, 1000, own, 16),
              NULL, "6.6", "untimed today with or without a run");
    t.visible = false;
    vec_check(!wp_notes_untimed(&t, 1000, NULL, 0), NULL, "6.6", "an invisible task untimed");
    t.visible = true;
    t.timed = true;
    vec_check(!wp_notes_untimed(&t, 1000, NULL, 0), NULL, "6.6", "a timed task untimed");
    t.timed = false;
    vec_check(!wp_notes_untimed(&t, 1001, NULL, 0), NULL, "6.6", "a task done before today");
    t.done = false;
    vec_check(!wp_notes_untimed(&t, 0, NULL, 0), NULL, "6.6", "a task not done untimed");
    return vec_done("notes");
}
