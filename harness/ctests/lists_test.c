/* Checks of WO-3.06 (core/src/lists.h and labels.h) against harness/vectors lists.tsv: the
   orders of section 4 over records the reference's task sets give (equal created, at, start
   and pos values so that every tie-break is reached; invisible and done tasks mixed in; the
   array in id order or shuffled), and the fixed texts.  Every allocation failing in turn
   leaves the out-parameters as they were.  Rows:
     todo TASKS GROUPS START            4.1; GROUPS "ids|ids|ids|ids|ids" for prio 3, 2, 1, 0 and
                                        "Done"; START the start of today (0.1)
     day DAY TASKS PARTS                4.2
     steps NTASKS STEPS LISTS           4.3; LISTS: one "ids" per task, joined by '|'
     label_part I HEX, label_group PRIO HEX, label_done HEX, label_priority PRIO HEX|-,
     label_fixed NAME HEX, label_steps DONE TOTAL HEX
   A task is "id:created:prio:visible:place:done" (place "-" or "day/part/start/at"; done 0 or
   the time it was ticked), with
   ":pos" after it in the rows of the hand order (3.6, docs/PLAN.md D-O-1), a step
   "id:task_index:pos:visible" (task_index "-" for none); ids are joined by ','. */
// covers: 0.3, 4.1, 4.2, 4.3, 10.2, 10.7
#include "buf.h"
#include "day.h"
#include "labels.h"
#include "lists.h"
#include "record.h"
#include "vec.h"

#define GARBAGE 0xA5
#define MAX_RECS 64

static char *dup_text(const char *s)
{
    char *c = malloc(strlen(s) + 1);
    if (!c)
        vec_die("out of memory");
    strcpy(c, s);
    return c;
}

static int split(char *s, char sep, char **part, int max)
{
    int n = 0;
    for (;;) {
        if (n == max)
            vec_die("too many parts");
        part[n++] = s;
        char *p = strchr(s, sep);
        if (!p)
            return n;
        *p = '\0';
        s = p + 1;
    }
}

static long long to_long(const char *s)
{
    return strtoll(s, NULL, 10);
}

static char *unhex_text(const char *s)
{
    size_t n = strlen(s);
    if (strcmp(s, "-") == 0)
        n = 0;
    char *out = malloc(n / 2 + 1);
    if (!out || n % 2)
        vec_die("bad hex in vector");
    for (size_t k = 0; k < n / 2; k++) {
        int hi = vec_hexdigit(s[2 * k]), lo = vec_hexdigit(s[2 * k + 1]);
        if (hi < 0 || lo < 0)
            vec_die("bad hex in vector");
        out[k] = (char)(hi * 16 + lo);
    }
    out[n / 2] = '\0';
    return out;
}

static void check_text(const vec_file *v, const char *rule, const char *got, const char *hex,
                       const char *what)
{
    char *want = unhex_text(hex);
    if (strcmp(hex, "-") == 0)
        vec_check(got == NULL, v, rule, "%s is \"%s\", want NULL", what, got ? got : "");
    else
        vec_check(got != NULL && strcmp(got, want) == 0, v, rule, "%s is \"%s\", want \"%s\"", what,
                  got ? got : "(null)", want);
    free(want);
}

/* ---- the records ---------------------------------------------------------------------- */

static wp_task_rec tasks[MAX_RECS];
static size_t task_n;
static wp_step_rec steps[MAX_RECS];
static size_t step_n;

static void parse_tasks(const vec_file *v, const char *text)
{
    task_n = 0;
    if (strcmp(text, "-") == 0)
        return;
    char *copy = dup_text(text);
    for (char *p = copy; p;) {
        char *next = strchr(p, ';');
        if (next)
            *next++ = '\0';
        char *f[8];
        int fields = task_n == MAX_RECS ? 0 : split(p, ':', f, 8);
        if (fields != 6 && fields != 7)
            vec_die("%s:%ld: bad task", v->path, v->number);
        wp_task_rec *t = &tasks[task_n++];
        memset(t, GARBAGE, sizeof *t);
        wp_record_task_init(t, f[0]);
        t->created = to_long(f[1]);
        t->prio = (int)to_long(f[2]);
        t->visible = to_long(f[3]) != 0;
        t->done_at = to_long(f[5]); /* 0: not done; else its time */
        t->done = t->done_at != 0;
        t->pos = fields == 7 ? to_long(f[6]) : 0;
        if (strcmp(f[4], "-") != 0) {
            char day[11];
            int part, start;
            long long at;
            if (sscanf(f[4], "%10[^/]/%d/%d/%lld", day, &part, &start, &at) != 4 ||
                !wp_day_parse((const uint8_t *)day, 10, &t->place.day))
                vec_die("%s:%ld: bad place", v->path, v->number);
            t->place.on_day = true;
            t->place.part = part;
            t->place.start = start;
            t->place.at = at;
        }
        p = next;
    }
    free(copy);
}

static void parse_steps(const vec_file *v, const char *text)
{
    step_n = 0;
    if (strcmp(text, "-") == 0)
        return;
    char *copy = dup_text(text);
    for (char *p = copy; p;) {
        char *next = strchr(p, ';');
        if (next)
            *next++ = '\0';
        char *f[8];
        if (step_n == MAX_RECS || split(p, ':', f, 8) != 4)
            vec_die("%s:%ld: bad step", v->path, v->number);
        wp_step_rec *s = &steps[step_n++];
        memset(s, GARBAGE, sizeof *s);
        wp_record_step_init(s, f[0]);
        s->task_index = strcmp(f[1], "-") == 0 ? SIZE_MAX : (size_t)to_long(f[1]);
        s->pos = to_long(f[2]);
        s->visible = to_long(f[3]) != 0;
        p = next;
    }
    free(copy);
}

/* The ids of order[0..count) of the records, joined by ',' ("-" for none), against `want`. */
static void check_ids(const vec_file *v, const char *rule, const char *what, const size_t *order,
                      size_t count, const char *want, bool is_step)
{
    char got[MAX_RECS * 18 + 4];
    size_t len = 0;
    for (size_t i = 0; i < count; i++) {
        size_t k = order[i];
        const char *id = NULL;
        if (k < (is_step ? step_n : task_n))
            id = is_step ? steps[k].id.text : tasks[k].id.text;
        if (!id) {
            len +=
                (size_t)snprintf(got + len, sizeof got - len, "%s<bad index %zu>", i ? "," : "", k);
            break;
        }
        len += (size_t)snprintf(got + len, sizeof got - len, "%s%s", i ? "," : "", id);
    }
    got[len] = '\0';
    if (count == 0)
        strcpy(got, "-");
    vec_check(strcmp(got, want) == 0, v, rule, "%s: %s, want %s", what, got, want);
}

/* ---- rows ------------------------------------------------------------------------------ */

static void run_todo(const vec_file *v, wp_arena *arena, long number)
{
    parse_tasks(v, vec_str(v, 1));
    char *want = dup_text(vec_str(v, 2));
    int64_t today_start = to_long(vec_str(v, 3));
    char *w[WP_LISTS_TODO_GROUPS];
    if (split(want, '|', w, WP_LISTS_TODO_GROUPS) != WP_LISTS_TODO_GROUPS)
        vec_die("%s:%ld: bad groups", v->path, v->number);
    wp_lists_group groups[WP_LISTS_TODO_GROUPS];
    memset(groups, GARBAGE, sizeof groups);
    wp_arena_reset(arena);
    wp_err e = wp_lists_todo(tasks, task_n, today_start, arena, groups);
    vec_check(e == WP_ERR_OK, v, "4.1", "todo gave %d", (int)e);
    if (e == WP_ERR_OK) {
        for (int g = 0; g < WP_LISTS_TODO_GROUPS; g++) {
            int prio = g < WP_LISTS_TODO_GROUPS - 1 ? 3 - g : -1;
            vec_check(groups[g].prio == prio, v, "4.1", "group %d has prio %d", g, groups[g].prio);
            check_ids(v, "4.1", "to-do group", groups[g].task, groups[g].count, w[g], false);
        }
        /* One array, the groups its runs in order (lists.h; act_target reads it so). */
        for (int g = 1; g < WP_LISTS_TODO_GROUPS; g++)
            vec_check(groups[g].task == groups[g - 1].task + groups[g - 1].count, v, "4.1",
                      "group %d is not right after group %d", g, g - 1);
    }
    /* Every allocation failing in turn: the groups are as they were. */
    if (number % 5 == 0) {
        for (long n = 0; n < 40; n++) {
            wp_lists_group trial[WP_LISTS_TODO_GROUPS];
            memset(trial, GARBAGE, sizeof trial);
            wp_arena_reset(arena);
            wp_buf_fail_after(n);
            e = wp_lists_todo(tasks, task_n, today_start, arena, trial);
            wp_buf_fail_after(-1);
            if (e == WP_ERR_NO_MEMORY) {
                unsigned char same[sizeof trial];
                memset(same, GARBAGE, sizeof same);
                vec_check(memcmp(trial, same, sizeof trial) == 0, v, "4.1",
                          "allocation %ld failing changed the groups", n);
                continue;
            }
            vec_check(e == WP_ERR_OK, v, "4.1", "allocation %ld failing: error %d", n, (int)e);
            break;
        }
    }
    free(want);
}

static void run_day(const vec_file *v, wp_arena *arena, long number)
{
    parse_tasks(v, vec_str(v, 2));
    wp_date day;
    const char *text = vec_str(v, 1);
    if (!wp_day_parse((const uint8_t *)text, strlen(text), &day))
        vec_die("%s:%ld: bad day", v->path, v->number);
    char *want = dup_text(vec_str(v, 3));
    char *w[4];
    if (split(want, '|', w, 4) != 4)
        vec_die("%s:%ld: bad parts", v->path, v->number);
    wp_lists_part parts[4];
    memset(parts, GARBAGE, sizeof parts);
    wp_arena_reset(arena);
    wp_err e = wp_lists_day(tasks, task_n, day, arena, parts);
    vec_check(e == WP_ERR_OK, v, "4.2", "day gave %d", (int)e);
    if (e == WP_ERR_OK)
        for (int p = 0; p < 4; p++)
            check_ids(v, "4.2", "part", parts[p].task, parts[p].count, w[p], false);
    if (number % 5 == 0) {
        for (long n = 0; n < 40; n++) {
            wp_lists_part trial[4];
            memset(trial, GARBAGE, sizeof trial);
            wp_arena_reset(arena);
            wp_buf_fail_after(n);
            e = wp_lists_day(tasks, task_n, day, arena, trial);
            wp_buf_fail_after(-1);
            if (e == WP_ERR_NO_MEMORY) {
                unsigned char same[sizeof trial];
                memset(same, GARBAGE, sizeof same);
                vec_check(memcmp(trial, same, sizeof trial) == 0, v, "4.2",
                          "allocation %ld failing changed the parts", n);
                continue;
            }
            vec_check(e == WP_ERR_OK, v, "4.2", "allocation %ld failing: error %d", n, (int)e);
            break;
        }
    }
    free(want);
}

static void run_steps(const vec_file *v, wp_arena *arena, long number)
{
    size_t nt = (size_t)vec_int(v, 1);
    parse_steps(v, vec_str(v, 2));
    /* Only the task_index of the steps matters to wp_lists_steps. */
    char *want = dup_text(vec_str(v, 3));
    char *w[MAX_RECS];
    if (nt == 0)
        goto done;
    if ((size_t)split(want, '|', w, MAX_RECS) != nt)
        vec_die("%s:%ld: bad lists", v->path, v->number);
    for (size_t t = 0; t < nt; t++) {
        const size_t *order = (const size_t *)(uintptr_t)1;
        size_t count = 99;
        wp_arena_reset(arena);
        wp_err e = wp_lists_steps(steps, step_n, t, arena, &order, &count);
        vec_check(e == WP_ERR_OK, v, "4.3", "steps gave %d", (int)e);
        if (e != WP_ERR_OK)
            continue;
        vec_check(count != 0 || order == NULL, v, "4.3", "no steps but the order is not NULL");
        check_ids(v, "4.3", "steps of a task", order, count, w[t], true);
        if (number % 5 == 0) {
            for (long n = 0; n < 40; n++) {
                const size_t *trial = (const size_t *)(uintptr_t)1;
                size_t trial_count = 99;
                wp_arena_reset(arena);
                wp_buf_fail_after(n);
                e = wp_lists_steps(steps, step_n, t, arena, &trial, &trial_count);
                wp_buf_fail_after(-1);
                if (e == WP_ERR_NO_MEMORY) {
                    vec_check(trial == (const size_t *)(uintptr_t)1 && trial_count == 99, v, "4.3",
                              "allocation %ld failing changed the outputs", n);
                    continue;
                }
                vec_check(e == WP_ERR_OK, v, "4.3", "allocation %ld failing: error %d", n, (int)e);
                break;
            }
        }
    }
done:
    free(want);
}

static void run_steps_text(const vec_file *v)
{
    size_t done = (size_t)strtoull(vec_str(v, 1), NULL, 10);
    size_t total = (size_t)strtoull(vec_str(v, 2), NULL, 10);
    char *want = unhex_text(vec_str(v, 3));
    wp_buf out;
    wp_buf_init(&out);
    wp_buf_append_str(&out, "xy"); /* the text is appended */
    wp_err e = wp_labels_steps(&out, done, total);
    wp_buf_terminate(&out);
    vec_check(e == WP_ERR_OK && strcmp((char *)out.data + 2, want) == 0 &&
                  out.len == 2 + strlen(want),
              v, "10.7", "steps text %s/%s is \"%s\", want \"%s\"", vec_str(v, 1), vec_str(v, 2),
              out.data + 2, want);
    /* Every allocation failing in turn: the buffer is as it was. */
    for (long n = 0; n < 8; n++) {
        wp_buf b;
        wp_buf_init(&b);
        wp_buf_append_str(&b, "xy");
        wp_buf_terminate(&b);
        size_t len = b.len;
        wp_buf_fail_after(n);
        e = wp_labels_steps(&b, done, total);
        wp_buf_fail_after(-1);
        if (e == WP_ERR_NO_MEMORY) {
            vec_check(b.len == len && memcmp(b.data, "xy", 2) == 0, v, "10.7",
                      "allocation %ld failing changed the buffer", n);
            wp_buf_free(&b);
            continue;
        }
        vec_check(e == WP_ERR_OK, v, "10.7", "allocation %ld failing: error %d", n, (int)e);
        wp_buf_free(&b);
        break;
    }
    wp_buf_free(&out);
    free(want);
}

/* ---- Direct checks ---------------------------------------------------------------------------- */

/* The defensive contract of lists.c, not a rule of the spec (a stored place has part 0..3, 4.2): a
   record with a part outside 0..3 is left out of a day (not indexed); the others are listed. */
static void test_bad_parts(void)
{
    static wp_task_rec t[4];
    const char *ids[4] = {"t0000000000000001", "t0000000000000002", "t0000000000000003",
                          "t0000000000000004"};
    const int parts[4] = {-1, 4, 2, 0};
    wp_date day = {2026, 12, 9};
    for (int i = 0; i < 4; i++) {
        wp_record_task_init(&t[i], ids[i]);
        t[i].visible = true;
        t[i].place.on_day = true;
        t[i].place.day = day;
        t[i].place.part = parts[i];
        t[i].place.start = -1;
    }
    wp_arena *arena = NULL;
    if (wp_arena_new(&arena) != WP_ERR_OK)
        vec_die("out of memory");
    wp_lists_part out[4];
    wp_err e = wp_lists_day(t, 4, day, arena, out);
    vec_check(e == WP_ERR_OK && out[0].count == 1 && out[0].task[0] == 3 && out[1].count == 0 &&
                  out[2].count == 1 && out[2].task[0] == 2 && out[3].count == 0,
              NULL, "MEM-4", "a part outside 0..3 was listed (error %d)", (int)e);
    wp_arena_free(arena);
}

/* An arena that cannot give its first block, or its second (the records fill the first): each
   list is WP_ERR_NO_MEMORY with the out-parameters as they were (CONV-4). */
static void test_out_of_memory(void)
{
    enum { N = 3000 };
    static wp_task_rec t[N];
    static wp_step_rec st[N];
    for (size_t i = 0; i < N; i++) {
        wp_record_task_init(&t[i], "t0000000000000001");
        wp_record_step_init(&st[i], "s0000000000000001");
    }
    wp_date day = {2026, 12, 9};
    for (long fail = 0; fail < 2; fail++) {
        wp_arena *arena = NULL;
        if (wp_arena_new(&arena) != WP_ERR_OK)
            vec_die("out of memory");
        wp_lists_group g[WP_LISTS_TODO_GROUPS];
        wp_lists_part p[4];
        const size_t *order = (const size_t *)(uintptr_t)1;
        size_t count = 99;
        memset(g, GARBAGE, sizeof g);
        memset(p, GARBAGE, sizeof p);
        wp_buf_fail_after(fail);
        wp_err e1 = wp_lists_todo(t, N, 0, arena, g);
        wp_buf_fail_after(-1);
        vec_check(e1 == WP_ERR_NO_MEMORY && g[0].count == 0xA5A5A5A5A5A5A5A5u, NULL, "4.1",
                  "todo with allocation %ld failing: %d", fail, (int)e1);
        wp_arena_free(arena);
        if (wp_arena_new(&arena) != WP_ERR_OK)
            vec_die("out of memory");
        wp_buf_fail_after(fail);
        wp_err e2 = wp_lists_day(t, N, day, arena, p);
        wp_buf_fail_after(-1);
        vec_check(e2 == WP_ERR_NO_MEMORY && p[0].count == 0xA5A5A5A5A5A5A5A5u, NULL, "4.2",
                  "day with allocation %ld failing: %d", fail, (int)e2);
        wp_arena_free(arena);
        if (wp_arena_new(&arena) != WP_ERR_OK)
            vec_die("out of memory");
        wp_buf_fail_after(fail);
        wp_err e3 = wp_lists_steps(st, N, 0, arena, &order, &count);
        wp_buf_fail_after(-1);
        vec_check(e3 == WP_ERR_NO_MEMORY && order == (const size_t *)(uintptr_t)1 && count == 99,
                  NULL, "4.3", "steps with allocation %ld failing: %d", fail, (int)e3);
        wp_arena_free(arena);
    }
}

int main(int argc, char **argv)
{
    wp_arena *arena = NULL;
    if (wp_arena_new(&arena) != WP_ERR_OK)
        vec_die("out of memory");
    vec_file v;
    vec_open(&v, vec_path(argc, argv, "lists.tsv"));
    long todo = 0, day = 0, step = 0;
    while (vec_next(&v)) {
        const char *kind = vec_str(&v, 0);
        if (strcmp(kind, "todo") == 0) {
            run_todo(&v, arena, ++todo);
        } else if (strcmp(kind, "day") == 0) {
            run_day(&v, arena, ++day);
        } else if (strcmp(kind, "steps") == 0) {
            run_steps(&v, arena, ++step);
        } else if (strcmp(kind, "label_part") == 0) {
            check_text(&v, "10.2", wp_labels_part((int)vec_int(&v, 1)), vec_str(&v, 2), "part");
        } else if (strcmp(kind, "label_group") == 0) {
            check_text(&v, "4.1", wp_labels_group((int)vec_int(&v, 1)), vec_str(&v, 2), "group");
        } else if (strcmp(kind, "label_done") == 0) {
            check_text(&v, "4.1", wp_labels_done_group(), vec_str(&v, 1), "group");
        } else if (strcmp(kind, "label_priority") == 0) {
            check_text(&v, "10.7", wp_labels_priority((int)vec_int(&v, 1)), vec_str(&v, 2),
                       "priority");
        } else if (strcmp(kind, "label_fixed") == 0) {
            const char *name = vec_str(&v, 1);
            const char *got = strcmp(name, "unavailable") == 0 ? WP_LABEL_UNAVAILABLE
                              : strcmp(name, "clock") == 0     ? WP_LABEL_CLOCK_WRONG
                                                               : WP_LABEL_FOLDER_ERROR;
            check_text(&v, "1.10", got, vec_str(&v, 2), name);
        } else if (strcmp(kind, "label_steps") == 0) {
            run_steps_text(&v);
        } else {
            vec_die("%s:%ld: unknown row kind %s", v.path, v.number, kind);
        }
    }
    wp_arena_free(arena);
    test_bad_parts();
    test_out_of_memory();
    vec_check(todo > 400 && day > 1200 && step > 400, NULL, "4.1", "%ld, %ld, %ld rows", todo, day,
              step);
    return vec_done("lists");
}
