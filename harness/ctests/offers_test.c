/* Checks of WO-4.02 (core/src/offers.h) against harness/vectors offers.tsv, all from the
   reference's Install.free and Install.offers over random task sets: equal len and id ties,
   done, deleted, untitled, start set, len 0, tasks on the next day, budgets 0 and 1440, today
   before, on and after the day, the days 1970-01-01 and 9999-12-31, a run on an offered task and
   a run task that is not a task id.  Every allocation failing in turn leaves *list and *count
   untouched (and leaks nothing: the scratch buffer is freed).  Rows:
     free TASKS BUDGET DAY WANT
     offers TASKS BUDGET DAY TODAY RUN WANT
     freebulk N LEN BUDGET WANT        (N records of length LEN on one day; WANT may be < -2^31)
   A task is "id:len:done:deleted:titled:place" (place "-" or "day/part/start"; visible is
   titled and not deleted), tasks joined by ';', "-" for none; BUDGET "b0,..,b6"; RUN "n" for the
   null run or "s:HEX" (HEX may be empty); WANT of offers "-" or offers joined by ';', each
   "id|first|amber|second|blue" ("-" for no second line). */
// covers: 5.1, 5.3, 5.4, 5.5, M1b, M1c
#include "buf.h"
#include "day.h"
#include "offers.h"
#include "record.h"
#include "vec.h"

#define MAX_TASKS 400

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

static wp_date day_of(const vec_file *v, const char *text)
{
    wp_date d;
    if (!wp_day_parse((const uint8_t *)text, strlen(text), &d))
        vec_die("%s:%ld: bad day %s", v->path, v->number, text);
    return d;
}

static void parse_budget(const vec_file *v, const char *text, int budget[7])
{
    char *copy = dup_text(text), *f[8];
    if (split(copy, ',', f, 8) != 7)
        vec_die("%s:%ld: bad budget", v->path, v->number);
    for (int i = 0; i < 7; i++)
        budget[i] = atoi(f[i]);
    free(copy);
}

/* Fill `t` from "id:len:done:deleted:titled:place". */
static void parse_task(const vec_file *v, wp_task_rec *t, char *text)
{
    char *f[8];
    if (split(text, ':', f, 8) != 6 || strlen(f[0]) != 17)
        vec_die("%s:%ld: bad task", v->path, v->number);
    wp_record_task_init(t, f[0]);
    t->len = atoi(f[1]);
    t->done = f[2][0] == '1';
    t->done_at = t->done ? 100 : 0;
    t->deleted = f[3][0] == '1';
    bool titled = f[4][0] == '1';
    t->title = (const uint8_t *)(titled ? "a" : "");
    t->title_len = titled ? 1 : 0;
    t->visible = titled && !t->deleted;
    if (strcmp(f[5], "-") != 0) {
        char day[11];
        int part, start;
        if (sscanf(f[5], "%10[^/]/%d/%d", day, &part, &start) != 3)
            vec_die("%s:%ld: bad place", v->path, v->number);
        t->place.on_day = true;
        t->place.day = day_of(v, day);
        t->place.part = part;
        t->place.start = start;
        t->place.at = 1;
    }
}

static size_t parse_tasks(const vec_file *v, const char *list, wp_task_rec *tasks)
{
    if (strcmp(list, "-") == 0)
        return 0;
    char *copy = dup_text(list);
    size_t n = 0;
    for (char *p = copy; p;) {
        char *next = strchr(p, ';');
        if (next)
            *next++ = '\0';
        if (n == MAX_TASKS)
            vec_die("%s:%ld: too many tasks", v->path, v->number);
        parse_task(v, &tasks[n++], p);
        p = next;
    }
    free(copy);
    return n;
}

static uint8_t *run_bytes(const vec_file *v, const char *text, size_t *len, bool *null_run)
{
    *len = 0;
    *null_run = strcmp(text, "n") == 0;
    if (*null_run)
        return NULL;
    if (strncmp(text, "s:", 2) != 0)
        vec_die("%s:%ld: bad run", v->path, v->number);
    text += 2;
    size_t n = strlen(text);
    /* An exactly sized buffer (TEST-3), also for the empty string. */
    uint8_t *out = malloc(n / 2 ? n / 2 : 1);
    if (!out || n % 2)
        vec_die("bad hex in vector");
    for (size_t k = 0; k < n / 2; k++) {
        int hi = vec_hexdigit(text[2 * k]), lo = vec_hexdigit(text[2 * k + 1]);
        if (hi < 0 || lo < 0)
            vec_die("bad hex in vector");
        out[k] = (uint8_t)(hi * 16 + lo);
    }
    *len = n / 2;
    return out;
}

/* ---- free ---------------------------------------------------------------------------- */

static void run_free(const vec_file *v)
{
    wp_task_rec tasks[MAX_TASKS];
    int budget[7];
    size_t n = parse_tasks(v, vec_str(v, 1), tasks);
    parse_budget(v, vec_str(v, 2), budget);
    int64_t got = wp_offers_free(n ? tasks : NULL, n, budget, day_of(v, vec_str(v, 3)));
    vec_check((long long)got == vec_int(v, 4), v, "5.1", "free of %s is %lld, want %s",
              vec_str(v, 3), (long long)got, vec_str(v, 4));
}

static void run_freebulk(const vec_file *v)
{
    size_t n = (size_t)vec_int(v, 1);
    int len = (int)vec_int(v, 2);
    int budget[7] = {(int)vec_int(v, 3), 0, 0, 0, 0, 0, 0};
    wp_task_rec *tasks = calloc(n, sizeof *tasks);
    if (!tasks)
        vec_die("out of memory");
    wp_date day = {2026, 12, 7}; /* a Monday */
    for (size_t i = 0; i < n; i++) {
        wp_record_task_init(&tasks[i], "t0000000000000001");
        tasks[i].len = len;
        tasks[i].visible = true;
        tasks[i].place.on_day = true;
        tasks[i].place.day = day;
        tasks[i].done = i % 2 == 0; /* done or not */
    }
    int64_t got = wp_offers_free(tasks, n, budget, day);
    vec_check((long long)got == vec_int(v, 4), v, "5.1", "free of %zu tasks of %d is %lld, want %s",
              n, len, (long long)got, vec_str(v, 4));
    free(tasks);
}

/* ---- offers -------------------------------------------------------------------------- */

typedef struct want_offer {
    char *id, *first, *second;
    bool amber, blue;
} want_offer;

static size_t parse_want(const vec_file *v, char *copy, want_offer *w, size_t max)
{
    if (strcmp(copy, "-") == 0)
        return 0;
    size_t n = 0;
    for (char *p = copy; p;) {
        char *next = strchr(p, ';');
        if (next)
            *next++ = '\0';
        char *f[8];
        if (n == max || split(p, '|', f, 8) != 5)
            vec_die("%s:%ld: bad offer", v->path, v->number);
        w[n].id = f[0];
        w[n].first = f[1];
        w[n].amber = f[2][0] == '1';
        w[n].second = strcmp(f[3], "-") == 0 ? NULL : f[3];
        w[n].blue = f[4][0] == '1';
        n++;
        p = next;
    }
    return n;
}

static const wp_offers_offer *const SENTINEL_LIST = (const wp_offers_offer *)(uintptr_t)16;

static wp_err call_list(const wp_task_rec *tasks, size_t n, const int budget[7], wp_date day,
                        wp_date today, const uint8_t *run, size_t run_len, wp_arena *arena,
                        const wp_offers_offer **list, size_t *count)
{
    return wp_offers_list(n ? tasks : NULL, n, budget, day, today, run, run_len, arena, list,
                          count);
}

static void check_list(const vec_file *v, const wp_task_rec *tasks, size_t n,
                       const want_offer *want, size_t want_n, const wp_offers_offer *list,
                       size_t count)
{
    vec_check(count == want_n, v, "5.3", "%zu offers, want %zu", count, want_n);
    if (want_n == 0)
        vec_check(list == NULL, v, "5.3", "list is not NULL for 0 offers");
    if (count != want_n || (count && !list))
        return;
    for (size_t i = 0; i < count; i++) {
        const wp_offers_offer *o = &list[i];
        vec_check(o->task < n && strcmp(tasks[o->task].id.text, want[i].id) == 0, v, "5.5",
                  "offer %zu is task %zu, want %s", i, o->task, want[i].id);
        vec_check(o->first && strcmp(o->first, want[i].first) == 0, v, "5.4",
                  "offer %zu first line \"%s\", want \"%s\"", i, o->first ? o->first : "(null)",
                  want[i].first);
        vec_check(o->first_amber == want[i].amber, v, "5.4", "offer %zu first_amber %d", i,
                  o->first_amber);
        if (want[i].second)
            vec_check(o->second && strcmp(o->second, want[i].second) == 0, v, "5.4",
                      "offer %zu second line \"%s\", want \"%s\"", i,
                      o->second ? o->second : "(null)", want[i].second);
        else
            vec_check(o->second == NULL, v, "5.4", "offer %zu has a second line \"%s\"", i,
                      o->second ? o->second : "");
        vec_check(o->blue == want[i].blue, v, "5.4", "offer %zu blue %d, want %d", i, o->blue,
                  want[i].blue);
    }
}

static void check_has(const vec_file *v, const wp_task_rec *tasks, size_t n, const want_offer *want,
                      size_t want_n, const wp_offers_offer *list, size_t count)
{
    for (size_t i = 0; i < n; i++) {
        bool in = false;
        for (size_t k = 0; k < want_n; k++)
            in = in || strcmp(want[k].id, tasks[i].id.text) == 0;
        /* The id is compared by its 17 characters, from a copy (not by the record's address). */
        wp_id id = tasks[i].id;
        vec_check(wp_offers_has(list, count, tasks, &id) == in, v, "5.3", "has(%s) is not %d",
                  id.text, in);
    }
    wp_id none;
    memset(&none, 0, sizeof none);
    memcpy(none.text, "t99999999999999ff", 17);
    vec_check(!wp_offers_has(list, count, tasks, &none), v, "5.3", "has of an id not in tasks");
    if (n) { /* the same id but for its last character */
        wp_id near = tasks[0].id;
        near.text[16] = near.text[16] == 'f' ? 'e' : 'f';
        bool in = false;
        for (size_t i = 0; i < n; i++)
            in = in || memcmp(tasks[i].id.text, near.text, 17) == 0;
        vec_check(in || !wp_offers_has(list, count, tasks, &near), v, "5.3",
                  "has matched an id differing in the last character");
    }
}

static void run_offers(const vec_file *v, long row)
{
    wp_task_rec tasks[MAX_TASKS];
    int budget[7];
    size_t n = parse_tasks(v, vec_str(v, 1), tasks);
    parse_budget(v, vec_str(v, 2), budget);
    wp_date day = day_of(v, vec_str(v, 3)), today = day_of(v, vec_str(v, 4));
    size_t run_len;
    bool null_run;
    uint8_t *run = run_bytes(v, vec_str(v, 5), &run_len, &null_run);
    char *want_text = dup_text(vec_str(v, 6));
    want_offer want[MAX_TASKS];
    size_t want_n = parse_want(v, want_text, want, MAX_TASKS);

    wp_arena *arena = NULL;
    if (wp_arena_new(&arena) != WP_ERR_OK)
        vec_die("out of memory");
    /* Both presets, so that a call that never writes *count or *list fails one of them. */
    for (int preset = 0; preset < 2; preset++) {
        const wp_offers_offer *list = preset ? SENTINEL_LIST : NULL;
        size_t count = preset ? 12345 : 0;
        wp_err e = call_list(tasks, n, budget, day, today, null_run ? NULL : run,
                             null_run ? 0 : run_len, arena, &list, &count);
        vec_check(e == WP_ERR_OK, v, "5.3", "wp_offers_list gave %d", (int)e);
        if (e != WP_ERR_OK)
            continue;
        check_list(v, tasks, n, want, want_n, list, count);
        if (preset)
            check_has(v, tasks, n, want, want_n, list, count);
    }
    wp_arena_free(arena);

    /* Every allocation failing in turn (one row in three, for the time it takes). */
    if (row % 3 == 0) {
        for (long k = 0;; k++) {
            if (k > 2000)
                vec_die("%s:%ld: still fails with allocation %ld failing", v->path, v->number, k);
            wp_arena *a = NULL;
            if (wp_arena_new(&a) != WP_ERR_OK)
                vec_die("out of memory");
            const wp_offers_offer *list = SENTINEL_LIST;
            size_t count = 12345;
            wp_buf_fail_after(k);
            wp_err e = call_list(tasks, n, budget, day, today, null_run ? NULL : run,
                                 null_run ? 0 : run_len, a, &list, &count);
            wp_buf_fail_after(-1);
            if (e == WP_ERR_NO_MEMORY) {
                vec_check(list == SENTINEL_LIST && count == 12345, v, "CONV-4",
                          "allocation %ld failing changed *list or *count", k);
                wp_arena_free(a);
                continue;
            }
            vec_check(e == WP_ERR_OK, v, "CONV-4", "allocation %ld failing: error %d", k, (int)e);
            if (e == WP_ERR_OK)
                check_list(v, tasks, n, want, want_n, list, count);
            wp_arena_free(a);
            break;
        }
    }
    free(want_text);
    free(run);
}

/* 5.3 with an arena that has only so much room left: whichever allocation of wp_offers_list
   (candidates, the three arrays, a copied line) needs a new block and finds it failing, the call
   is WP_ERR_NO_MEMORY with *list and *count untouched; the others give the offers of the run
   with plenty of room.  The room is swept from nothing to more than the arrays need and the
   failing allocation over the first thirty. */
static void sweep_arena_room(void)
{
    enum { N = 100, BLOCK = 65536 };
    static wp_task_rec t[N + 1];
    int budget[7] = {480, 480, 480, 100, 480, 480, 480};
    wp_date day = {2026, 12, 9}; /* a Wednesday: budget[2] */
    budget[2] = 100;
    wp_date next = {2026, 12, 10};
    for (size_t i = 0; i < N; i++) {
        char id[18];
        snprintf(id, sizeof id, "t%016zx", i + 1);
        wp_record_task_init(&t[i], id);
        t[i].visible = true;
        t[i].len = 1 + (int)(i % 7);
        t[i].place.on_day = true;
        t[i].place.day = day;
        t[i].place.start = -1;
    }
    wp_record_task_init(&t[N], "t00000000000000ff");
    t[N].visible = true;
    t[N].len = 478;
    t[N].place.on_day = true;
    t[N].place.day = next;
    t[N].place.start = 600;
    budget[3] = 480;

    wp_arena *base = NULL;
    if (wp_arena_new(&base) != WP_ERR_OK)
        vec_die("out of memory");
    const wp_offers_offer *want = NULL;
    size_t want_count = 0;
    wp_err e = wp_offers_list(t, N + 1, budget, day, day, NULL, 0, base, &want, &want_count);
    vec_check(e == WP_ERR_OK && want_count == N, NULL, "5.3", "the plain list: %d, %zu offers",
              (int)e, want_count);
    long failed = 0;
    for (long room = 0; room <= 14000; room += 8) {
        for (long k = 0; k < 30; k++) {
            wp_arena *arena = NULL;
            if (wp_arena_new(&arena) != WP_ERR_OK)
                vec_die("out of memory");
            if (wp_arena_alloc(arena, (size_t)(BLOCK - room)) == NULL)
                vec_die("out of memory");
            const wp_offers_offer *list = (const wp_offers_offer *)(uintptr_t)1;
            size_t count = 99;
            wp_buf_fail_after(k);
            e = wp_offers_list(t, N + 1, budget, day, day, NULL, 0, arena, &list, &count);
            wp_buf_fail_after(-1);
            if (e == WP_ERR_NO_MEMORY) {
                failed++;
                vec_check(list == (const wp_offers_offer *)(uintptr_t)1 && count == 99, NULL,
                          "5.3", "room %ld, allocation %ld failing changed the outputs", room, k);
            } else {
                bool same = e == WP_ERR_OK && count == want_count;
                for (size_t j = 0; same && j < count; j++)
                    same = list[j].task == want[j].task &&
                           list[j].first_amber == want[j].first_amber &&
                           list[j].blue == want[j].blue &&
                           strcmp(list[j].first, want[j].first) == 0 &&
                           (list[j].second == NULL) == (want[j].second == NULL) &&
                           (list[j].second == NULL || strcmp(list[j].second, want[j].second) == 0);
                vec_check(same, NULL, "5.3", "room %ld, allocation %ld failing: wrong list (%d)",
                          room, k, (int)e);
            }
            wp_arena_free(arena);
        }
    }
    vec_check(failed > 1000, NULL, "5.3", "only %ld failing runs", failed);
    wp_arena_free(base);
}

int main(int argc, char **argv)
{
    vec_file v;
    vec_open(&v, vec_path(argc, argv, "offers.tsv"));
    long frees = 0, offers = 0, bulks = 0;
    while (vec_next(&v)) {
        const char *kind = vec_str(&v, 0);
        if (strcmp(kind, "free") == 0) {
            run_free(&v);
            frees++;
        } else if (strcmp(kind, "offers") == 0) {
            run_offers(&v, ++offers);
        } else if (strcmp(kind, "freebulk") == 0) {
            run_freebulk(&v);
            bulks++;
        } else {
            vec_die("%s:%ld: unknown row kind %s", v.path, v.number, kind);
        }
    }
    sweep_arena_room();
    vec_check(frees > 100 && offers > 300 && bulks == 3, NULL, "5.3", "%ld free, %ld offers rows",
              frees, offers);
    return vec_done("offers");
}
