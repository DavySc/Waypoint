/* Checks of core/src/suggest.h (WO-4.05, 4.5, 3.11) on hand-built snapshots: the expected
   suggestions are worked out from spec 4.5 (and harness/reference/suggest.py), not from what the
   core returns.  The same snapshots are also run with every allocation failing in turn (the arena
   given to wp_suggest_list has only `r` bytes left in its block, for every r, and the allocation
   hook fails the first, second, .. block or buffer after that), and the memory-only state of 4.5
   is checked with requests no machine can serve.  The rows of api_ui_sug.tsv (api_ui_test.c)
   check the same rules through the real core. */
// covers: 4.5, 3.11
#include "buf.h"
#include "day.h"
#include "key.h"
#include "suggest.h"
#include "vec.h"

/* A request for memory no machine has must fail, not abort, under ASan. */
const char *__asan_default_options(void);
const char *__asan_default_options(void)
{
    return "allocator_may_return_null=1";
}

enum { LIST_LEFT = 20480, MAX_TASKS = 40, MAX_STEPS = 32, BLOCK = 65536, ALIGN = 16 };

typedef struct world {
    wp_task_rec tasks[MAX_TASKS];
    size_t n;
    wp_step_rec steps[MAX_STEPS];
    size_t ns;
    wp_date today;
    int64_t today_start;
} world;

static wp_date back(wp_date d, int days)
{
    for (int i = 0; i < days; i++)
        if (!wp_day_prev(d, &d))
            vec_die("no day before");
    return d;
}

static wp_date ahead(wp_date d, int days)
{
    for (int i = 0; i < days; i++)
        if (!wp_day_next(d, &d))
            vec_die("no day after");
    return d;
}

/* A snapshot's records carry their key (8.1) and key_rank (items.c, record.h): add_task works
   out the key, once (before any allocation hook), into this pool; run_list the ranks. */
static uint8_t key_pool[1 << 20];
static size_t key_used;

static void set_key(wp_task_rec *t)
{
    wp_buf k;
    wp_buf_init(&k);
    if (wp_key(&k, t->title, t->title_len) != WP_ERR_OK || key_used + k.len > sizeof key_pool)
        vec_die("cannot work out a key");
    if (k.len > 0)
        memcpy(key_pool + key_used, k.data, k.len);
    t->key = key_pool + key_used;
    t->key_len = k.len;
    key_used += k.len;
    wp_buf_free(&k);
}

/* The next task, id "t" and 16 hex digits of its index + 1 (so the array is by id ascending),
   visible, with `title`. */
static wp_task_rec *add_task(world *w, const char *title)
{
    if (w->n == MAX_TASKS)
        vec_die("too many tasks");
    char id[18];
    snprintf(id, sizeof id, "t%016zx", w->n + 1);
    wp_task_rec *t = &w->tasks[w->n++];
    wp_record_task_init(t, id);
    t->title = (const uint8_t *)title;
    t->title_len = strlen(title);
    t->visible = true;
    set_key(t);
    return t;
}

/* A history task: done on `day` at `done_at`, in `part`, `len` minutes. */
static wp_task_rec *add_done(world *w, const char *title, wp_date day, int part, int64_t done_at,
                             int len)
{
    wp_task_rec *t = add_task(w, title);
    t->done = true;
    t->done_at = done_at;
    t->place.on_day = true;
    t->place.day = day;
    t->place.part = part;
    t->place.start = -1;
    t->len = len;
    return t;
}

/* A step of the last task added: `open` steps are not done; counted in the task's counts. */
static wp_step_rec *add_step(world *w, const char *title, int64_t pos, bool done)
{
    if (w->ns == MAX_STEPS)
        vec_die("too many steps");
    char id[18];
    snprintf(id, sizeof id, "s%016zx", w->ns + 1);
    wp_step_rec *s = &w->steps[w->ns++];
    wp_record_step_init(s, id);
    s->title = (const uint8_t *)title;
    s->title_len = strlen(title);
    s->pos = pos;
    s->done = done;
    s->visible = true;
    s->task_index = w->n - 1;
    wp_task_rec *t = &w->tasks[w->n - 1];
    t->steps_visible++;
    if (done)
        t->steps_done++;
    return s;
}

/* 4.5, worked out by hand: today T (a weekday W).
   Next steps (kind 1), in order of created descending, then id:
     Garden (70): Weed;  Plan (50): Pack (its first open step by pos, then id: "Aaa" has the same pos
     and the later id);  Read (50, on T): Chapter;  Rec (40, on T-3): Recstep.
   Left out: Far (on T+5), Mow (its step Cut: a visible task "cut" has created 99 > 10), Fin (done),
   Nostep (no open step), Fresh (no done step), Hidden and the task with the empty title (not visible, 2.6), a step of no task.
   Weekdays (kind 2): Run on T-7, T-14, T-21, T-28 (4 days), Walk on T-7, T-14, T-21 (3 days):
   Run, Walk.  Walk is taken (a task "walk" is on the To-do list).  Of Run, the latest is the
   task on T-7 with the greatest id among the two with the same done: "RUN", 45 minutes.
   Parts (kind 3): Swim in the morning on T-1..T-4 (4 days; latest T-1: 25 minutes) and Run in
   the afternoon (4 days; its key is already in the list).
   So: Weed, Pack, Chapter, Recstep, Run (Usual on Ws), Swim (Usual in the morning). */
static void build_world(world *w, bool with_list_swim)
{
    memset(w, 0, sizeof *w);
    w->today = wp_day_today(2026, 3, 18);
    w->today_start = 1000;
    const wp_date t = w->today;
    add_done(w, "Run", back(t, 7), 2, 100, 30);
    add_done(w, "Run", back(t, 14), 2, 100, 31);
    add_done(w, "Run", back(t, 21), 2, 100, 32);
    add_done(w, "Run", back(t, 28), 2, 100, 33);
    add_done(w, "RUN", back(t, 7), 2, 100, 45); /* same day, same done: the id decides */
    add_done(w, "Swim", back(t, 4), 1, 10, 20);
    add_done(w, "Swim", back(t, 3), 1, 20, 20);
    add_done(w, "Swim", back(t, 2), 1, 30, 20);
    add_done(w, "Swim", back(t, 1), 1, 40, 25);
    add_done(w, "Walk", back(t, 7), 0, 10, 15);
    add_done(w, "Walk", back(t, 14), 0, 10, 15);
    add_done(w, "Walk", back(t, 21), 0, 10, 15);
    add_task(w, "walk"); /* on the To-do list: the key is taken */
    wp_task_rec *p = add_task(w, "Plan");
    p->created = 50;
    add_step(w, "Buy", 1, true);
    add_step(w, "Pack", 2, false);
    add_step(w, "Aaa", 2, false);
    p = add_task(w, "Read");
    p->created = 50;
    p->place = (wp_place){true, t, 0, -1, 1};
    add_step(w, "Done one", 1, true);
    add_step(w, "Chapter", 2, false);
    p = add_task(w, "Garden");
    p->created = 70;
    add_step(w, "Dig", 1, true);
    add_step(w, "Weed", 2, false);
    p = add_task(w, "Rec");
    p->created = 40;
    p->place = (wp_place){true, back(t, 3), 0, -1, 1};
    add_step(w, "Rec done", 1, true);
    add_step(w, "Recstep", 2, false);
    p = add_task(w, "Far");
    p->created = 5;
    p->place = (wp_place){true, ahead(t, 5), 0, -1, 1};
    add_step(w, "Far done", 1, true);
    add_step(w, "Never", 2, false);
    p = add_task(w, "Mow");
    p->created = 10;
    add_step(w, "Mow done", 1, true);
    add_step(w, "Cut", 2, false);
    p = add_done(w, "cut", back(t, 40), 0, 5, 10);
    p->created = 99;
    p = add_task(w, "Fin");
    p->done = true;
    p->done_at = 5;
    add_step(w, "Fin done", 1, true);
    add_step(w, "Fin open", 2, false);
    p = add_task(w, "Nostep");
    add_step(w, "Only done", 1, true);
    p = add_task(w, "Fresh");
    add_step(w, "Only open", 1, false);
    p = add_task(w, "Hidden");
    p->visible = false;
    p = add_task(w, ""); /* an empty title: not a visible task (2.6), its steps are not offered */
    p->visible = false;
    add_step(w, "Blank done", 1, true);
    add_step(w, "Blankstep", 2, false);
    /* A step of no task, and one that is not visible: skipped. */
    wp_step_rec *s = add_step(w, "Orphan", 1, false);
    s->task_index = SIZE_MAX;
    s = add_step(w, "Gone", 1, false);
    s->visible = false;
    if (with_list_swim) {
        p = add_task(w, "Swim"); /* an added task that counts, or a task on the To-do list */
    }
}

typedef struct want {
    const char *title, *reason;
    int len;
    bool added;
} want;

static bool same_bytes(const uint8_t *a, size_t an, const char *b)
{
    return an == strlen(b) && memcmp(a, b, an) == 0;
}

static bool key_is(const wp_suggest_item *it)
{
    wp_buf k;
    wp_buf_init(&k);
    bool ok = wp_key(&k, it->title, it->title_len) == WP_ERR_OK && k.len == it->key_len &&
              (k.len == 0 || memcmp(k.data, it->key, k.len) == 0);
    wp_buf_free(&k);
    return ok;
}

static void check_list(const char *what, const wp_suggest_item *got, size_t count,
                       const want *expect, size_t n)
{
    vec_check(count == n, NULL, "4.5", "%s: %zu suggestions, want %zu", what, count, n);
    if (count != n)
        return;
    vec_check((n == 0) == (got == NULL), NULL, "4.5", "%s: *out NULL exactly when none", what);
    for (size_t i = 0; i < n; i++) {
        vec_check(same_bytes(got[i].title, got[i].title_len, expect[i].title), NULL, "4.5",
                  "%s: suggestion %zu is %.*s, want %s", what, i, (int)got[i].title_len,
                  (const char *)got[i].title, expect[i].title);
        vec_check(strcmp(got[i].reason, expect[i].reason) == 0, NULL, "4.5",
                  "%s: suggestion %zu reason %s, want %s", what, i, got[i].reason,
                  expect[i].reason);
        vec_check(got[i].len == expect[i].len, NULL, "4.5", "%s: suggestion %zu len %d, want %d",
                  what, i, got[i].len, expect[i].len);
        vec_check(got[i].added == expect[i].added, NULL, "3.11",
                  "%s: suggestion %zu added %d, want %d", what, i, got[i].added, expect[i].added);
        vec_check(key_is(&got[i]), NULL, "8.1", "%s: suggestion %zu has the key of its title", what,
                  i);
    }
}

static bool same_items(const wp_suggest_item *a, size_t an, const wp_suggest_item *b, size_t bn)
{
    if (an != bn)
        return false;
    for (size_t i = 0; i < an; i++)
        if (a[i].title_len != b[i].title_len || memcmp(a[i].title, b[i].title, a[i].title_len) ||
            strcmp(a[i].reason, b[i].reason) != 0 || a[i].len != b[i].len ||
            a[i].added != b[i].added || a[i].key_len != b[i].key_len ||
            (a[i].key_len > 0 && memcmp(a[i].key, b[i].key, a[i].key_len) != 0) ||
            a[i].icon != b[i].icon)
            return false;
    return true;
}

static const wp_task_rec *rank_of;

static int by_key_then_id(const void *pa, const void *pb)
{
    const wp_task_rec *a = &rank_of[*(const size_t *)pa], *b = &rank_of[*(const size_t *)pb];
    size_t n = a->key_len < b->key_len ? a->key_len : b->key_len;
    int c = n > 0 ? memcmp(a->key, b->key, n) : 0;
    if (c == 0 && a->key_len != b->key_len)
        c = a->key_len < b->key_len ? -1 : 1;
    return c != 0 ? c : strcmp(a->id.text, b->id.text);
}

/* The world's tasks with their key_rank, as items.c sets it. */
static const wp_task_rec *ranked(const world *w)
{
    static wp_task_rec tasks[MAX_TASKS];
    size_t order[MAX_TASKS];
    memcpy(tasks, w->tasks, w->n * sizeof *tasks);
    for (size_t i = 0; i < w->n; i++)
        order[i] = i;
    rank_of = tasks;
    qsort(order, w->n, sizeof *order, by_key_then_id);
    for (size_t r = 0; r < w->n; r++)
        tasks[order[r]].key_rank = r;
    return tasks;
}

static wp_err run_list(const world *w, const wp_suggest_added *added, size_t added_count,
                       wp_arena *arena, const wp_suggest_item **out, size_t *count)
{
    return wp_suggest_list(ranked(w), w->n, w->steps, w->ns, w->today, w->today_start, added,
                           added_count, arena, out, count);
}

/* An arena whose block has `left` bytes (a multiple of ALIGN) free. */
static wp_arena *arena_with(size_t left)
{
    wp_arena *a = NULL;
    if (wp_arena_new(&a) != WP_ERR_OK)
        vec_die("out of memory");
    if (wp_arena_alloc(a, BLOCK - left) == NULL)
        vec_die("out of memory");
    return a;
}

/* Every allocation of wp_suggest_list failing in turn, then the first, second, .. after the
   `skip`ped ones (the buffer of the keys is the first, the arena's blocks the others). */
static void sweep_list(const char *what, const world *w, const wp_suggest_added *added,
                       size_t added_count)
{
    wp_arena *base = NULL;
    const wp_suggest_item *want_items = NULL;
    size_t want_count = 0;
    if (wp_arena_new(&base) != WP_ERR_OK ||
        run_list(w, added, added_count, base, &want_items, &want_count) != WP_ERR_OK)
        vec_die("%s: the list failed", what);
    size_t failed = 0, ok = 0;
    for (size_t left = 0; left <= LIST_LEFT; left += ALIGN)
        for (long skip = 0;; skip++) {
            wp_arena *a = arena_with(left);
            const wp_suggest_item *got = NULL;
            size_t count = 0;
            wp_buf_fail_after(skip);
            wp_err e = run_list(w, added, added_count, a, &got, &count);
            wp_buf_fail_after(-1);
            if (e == WP_ERR_NO_MEMORY)
                failed++;
            else {
                ok++;
                vec_check(e == WP_ERR_OK && same_items(got, count, want_items, want_count), NULL,
                          "MEM-1", "%s: left %zu skip %ld: err %d or another list", what, left,
                          skip, (int)e);
            }
            wp_arena_free(a);
            if (e != WP_ERR_NO_MEMORY)
                break;
        }
    vec_check(failed > 100 && ok > 100, NULL, "MEM-1", "%s: %zu failed, %zu ran", what, failed, ok);
    wp_arena_free(base);
}

static void test_list(void)
{
    static world w;
    build_world(&w, false);
    const wp_date t = w.today;
    char usual[64];
    snprintf(usual, sizeof usual, "Usual on %ss", wp_day_weekday_name(wp_day_weekday(t)));
    const want plain[] = {{"Weed", "Next step of Garden", 0, false},
                          {"Pack", "Next step of Plan", 0, false},
                          {"Chapter", "Next step of Read", 0, false},
                          {"Recstep", "Next step of Rec", 0, false},
                          {"RUN", usual, 45, false},
                          {"Swim", "Usual in the morning", 25, false}};
    wp_arena *arena = NULL;
    const wp_suggest_item *got = NULL;
    size_t count = 0;
    if (wp_arena_new(&arena) != WP_ERR_OK)
        vec_die("out of memory");
    wp_err e = run_list(&w, NULL, 0, arena, &got, &count);
    vec_check(e == WP_ERR_OK, NULL, "4.5", "the list gave %d", (int)e);
    check_list("plain", got, count, plain, sizeof plain / sizeof plain[0]);
    sweep_list("plain", &w, NULL, 0);
    wp_arena_free(arena);

    /* 4.5: an added task that counts is not on the To-do list for the taken keys, and its key
       shows the suggestion as added; an added task that does not count (not visible, on a day,
       done, another key, no such task) does not.  The last has an id between two tasks. */
    build_world(&w, true);
    wp_task_rec *swim = &w.tasks[w.n - 1];
    wp_suggest_added added[2];
    memset(added, 0, sizeof added);
    wp_buf key;
    wp_buf_init(&key);
    if (wp_key(&key, (const uint8_t *)"Swim", 4) != WP_ERR_OK)
        vec_die("out of memory");
    added[0].task = swim->id;
    added[0].key = key.data;
    added[0].key_len = key.len;
    snprintf(added[1].task.text, sizeof added[1].task.text, "t%016x", 0x7000); /* no such task */
    added[1].key = key.data;
    added[1].key_len = key.len;
    const want without[] = {{"Weed", "Next step of Garden", 0, false},
                            {"Pack", "Next step of Plan", 0, false},
                            {"Chapter", "Next step of Read", 0, false},
                            {"Recstep", "Next step of Rec", 0, false},
                            {"RUN", usual, 45, false}};
    const want with[] = {{"Weed", "Next step of Garden", 0, false},
                         {"Pack", "Next step of Plan", 0, false},
                         {"Chapter", "Next step of Read", 0, false},
                         {"Recstep", "Next step of Rec", 0, false},
                         {"RUN", usual, 45, false},
                         {"Swim", "Usual in the morning", 25, true}};
    if (wp_arena_new(&arena) != WP_ERR_OK)
        vec_die("out of memory");
    e = run_list(&w, NULL, 0, arena, &got, &count);
    check_list("swim on the list", got, count, without, sizeof without / sizeof without[0]);
    e = run_list(&w, added, 2, arena, &got, &count);
    vec_check(e == WP_ERR_OK, NULL, "4.5", "the list with added gave %d", (int)e);
    check_list("swim added", got, count, with, sizeof with / sizeof with[0]);
    sweep_list("swim added", &w, added, 2);
    /* The added task is done: it no longer counts, so the key is taken again. */
    swim->done = true;
    swim->done_at = 5000;
    e = run_list(&w, added, 2, arena, &got, &count);
    vec_check(e == WP_ERR_OK, NULL, "4.5", "the list with a done added task gave %d", (int)e);
    check_list("swim added, done", got, count, without, sizeof without / sizeof without[0]);
    wp_arena_free(arena);
    wp_buf_free(&key);

    /* No task, no step: nothing, *out NULL. */
    if (wp_arena_new(&arena) != WP_ERR_OK)
        vec_die("out of memory");
    got = (const wp_suggest_item *)&w;
    count = 9;
    e = wp_suggest_list(NULL, 0, NULL, 0, t, 0, NULL, 0, arena, &got, &count);
    vec_check(e == WP_ERR_OK && got == NULL && count == 0, NULL, "4.5", "an empty snapshot");
    wp_arena_free(arena);

    /* 4.5: the day after 9999-12-31 does not exist: only the weekday of that day itself is read
       (three Fridays; 9999-12-31 is a Friday). */
    memset(&w, 0, sizeof w);
    w.today = wp_day_today(9999, 12, 31);
    for (int i = 1; i <= 3; i++)
        add_done(&w, "Late", back(w.today, 7 * i), 0, i, 5);
    if (wp_arena_new(&arena) != WP_ERR_OK)
        vec_die("out of memory");
    e = run_list(&w, NULL, 0, arena, &got, &count);
    const want late[] = {{"Late", "Usual on Fridays", 5, false}};
    vec_check(e == WP_ERR_OK, NULL, "4.5", "the last day gave %d", (int)e);
    check_list("9999-12-31", got, count, late, 1);
    wp_arena_free(arena);
}

/* 4.5: which added tasks count. */
static void test_counting(void)
{
    static world w;
    memset(&w, 0, sizeof w);
    w.today = wp_day_today(2026, 3, 18);
    add_task(&w, "Alpha");                      /* 0: counts */
    add_task(&w, "Beta")->visible = false;      /* 1: not visible */
    add_task(&w, "Gamma")->place.on_day = true; /* 2: on a day */
    add_task(&w, "Delta")->done = true;         /* 3: done */
    add_task(&w, "Eps");                        /* 4: another key */
    add_task(&w, "");                           /* 5: the empty key, counts */
    add_task(&w, "Zeta");                       /* 6: counts, the last id */
    static const char *const keys[] = {"alpha", "beta", "gamma", "delta", "other", "", "zeta"};
    wp_suggest_added added[10];
    bool counts[10];
    size_t m = 0;
    wp_buf key[8];
    for (size_t i = 0; i < 7; i++) {
        wp_buf_init(&key[i]);
        if (wp_key(&key[i], (const uint8_t *)keys[i], strlen(keys[i])) != WP_ERR_OK)
            vec_die("out of memory");
        memset(&added[m], 0, sizeof added[m]);
        added[m].task = w.tasks[i].id;
        added[m].key = key[i].data;
        added[m].key_len = key[i].len;
        m++;
    }
    /* No task with that id: before the first, between, after the last. */
    const char *const missing[] = {"t0000000000000000", "t0000000000000030", "t00000000000000ff"};
    wp_buf_init(&key[7]);
    for (size_t i = 0; i < 3; i++) {
        memset(&added[m], 0, sizeof added[m]);
        snprintf(added[m].task.text, sizeof added[m].task.text, "%s", missing[i]);
        added[m].key = (const uint8_t *)"alpha";
        added[m].key_len = 5;
        m++;
    }
    static const bool expect_counts[10] = {true, false, false, false, false,
                                           true, true,  false, false, false};
    wp_arena *arena = NULL;
    if (wp_arena_new(&arena) != WP_ERR_OK)
        vec_die("out of memory");
    wp_err e = wp_suggest_counting(w.tasks, w.n, added, m, arena, counts);
    vec_check(e == WP_ERR_OK, NULL, "4.5", "counting gave %d", (int)e);
    for (size_t i = 0; i < m; i++)
        vec_check(counts[i] == expect_counts[i], NULL, "4.5", "added %zu counts %d, want %d", i,
                  counts[i], expect_counts[i]);
    wp_arena_free(arena);
    /* Every allocation failing in turn. */
    size_t failed = 0;
    for (size_t left = 0; left <= 1024; left += ALIGN)
        for (long skip = 0;; skip++) {
            bool got[10];
            arena = arena_with(left);
            wp_buf_fail_after(skip);
            e = wp_suggest_counting(w.tasks, w.n, added, m, arena, got);
            wp_buf_fail_after(-1);
            if (e == WP_ERR_NO_MEMORY)
                failed++;
            else {
                bool same = e == WP_ERR_OK;
                for (size_t i = 0; same && i < m; i++)
                    same = got[i] == expect_counts[i];
                vec_check(same, NULL, "MEM-1", "counting left %zu skip %ld", left, skip);
            }
            wp_arena_free(arena);
            if (e != WP_ERR_NO_MEMORY)
                break;
        }
    /* The keys come with the records (items.c), so counting only takes its key array from the
       arena: it fails while the arena's block is too small, for each `left` below that size. */
    vec_check(failed > 5, NULL, "MEM-1", "counting: %zu failed", failed);
    for (size_t i = 0; i < 8; i++)
        wp_buf_free(&key[i]);
}

static bool state_is(const wp_suggest_state *st, size_t count, const char *const *keys)
{
    if (st->added_count != count)
        return false;
    for (size_t i = 0; i < count; i++)
        if (!same_bytes(st->added[i].key, st->added[i].key_len, keys[i]))
            return false;
    return true;
}

static wp_id id_of(int n)
{
    wp_id id;
    memset(&id, 0, sizeof id);
    snprintf(id.text, sizeof id.text, "t%016x", n);
    return id;
}

/* 3.11 and 9.1: the memory-only state. */
static void test_state(void)
{
    const wp_date d1 = wp_day_today(2026, 3, 18), d2 = wp_day_today(2026, 3, 19);
    wp_suggest_state st;
    wp_suggest_state_init(&st, d1);
    st.page = 2;
    const wp_id one = id_of(1), two = id_of(2);
    /* An empty key, then a key of bytes; the empty key allocates (at least one byte). */
    vec_check(wp_suggest_state_reserve(&st, NULL, 0) == WP_ERR_OK, NULL, "3.11", "reserve empty");
    wp_suggest_state_commit(&st, &one, true);
    vec_check(wp_suggest_state_reserve(&st, (const uint8_t *)"abc", 3) == WP_ERR_OK, NULL, "3.11",
              "reserve abc");
    wp_suggest_state_commit(&st, &two, false); /* not written: dropped */
    vec_check(st.added_count == 1 && st.added[0].key_len == 0, NULL, "3.11", "one added task");
    vec_check(wp_suggest_state_reserve(&st, (const uint8_t *)"abc", 3) == WP_ERR_OK, NULL, "3.11",
              "reserve abc again");
    wp_suggest_state_commit(&st, &two, true);
    const char *const keys[] = {"", "abc"};
    vec_check(state_is(&st, 2, keys) && strcmp(st.added[1].task.text, two.text) == 0, NULL, "3.11",
              "two added tasks");
    /* A copy is its own. */
    wp_suggest_state copy;
    wp_suggest_state_init(&copy, d2);
    vec_check(wp_suggest_state_copy(&st, &copy) == WP_ERR_OK, NULL, "4.5", "copy");
    vec_check(state_is(&copy, 2, keys) && copy.page == 2 && wp_day_compare(copy.day, d1) == 0 &&
                  copy.added[1].key != st.added[1].key,
              NULL, "4.5", "the copy has the page, day and keys of the state");
    wp_suggest_state_free(&copy);
    /* An empty state copies to an empty one. */
    wp_suggest_state none, none_copy;
    wp_suggest_state_init(&none, d1);
    wp_suggest_state_init(&none_copy, d1);
    vec_check(wp_suggest_state_copy(&none, &none_copy) == WP_ERR_OK && none_copy.added_count == 0,
              NULL, "4.5", "copy of an empty state");
    wp_suggest_state_free(&none_copy);
    wp_suggest_state_free(&none);
    /* A key no machine can hold: the copy fails and `to` is freed (empty). */
    st.added[1].key_len = (size_t)1 << 50;
    wp_suggest_state_init(&copy, d2);
    vec_check(wp_suggest_state_copy(&st, &copy) == WP_ERR_NO_MEMORY && copy.added_count == 0 &&
                  copy.added == NULL,
              NULL, "MEM-1", "copy with a key that cannot be copied");
    st.added[1].key_len = 3;
    /* The same for a reservation: nothing changes. */
    vec_check(wp_suggest_state_reserve(&st, (const uint8_t *)"x", (size_t)1 << 50) ==
                      WP_ERR_NO_MEMORY &&
                  st.added_count == 2,
              NULL, "MEM-1", "reserve with a key that cannot be copied");
    /* A table that cannot grow (the count is not read again after). */
    wp_suggest_added *table = st.added;
    const size_t count = st.added_count, cap = st.added_cap;
    st.added = NULL;
    st.added_count = st.added_cap = (size_t)1 << 42;
    vec_check(wp_suggest_state_reserve(&st, (const uint8_t *)"x", 1) == WP_ERR_NO_MEMORY, NULL,
              "MEM-1", "reserve with a table that cannot grow");
    st.added = table;
    st.added_count = count;
    st.added_cap = cap;
    /* Growing from 4 to 8, then the day changes: page 0, nothing added. */
    for (int i = 3; i <= 6; i++) {
        const wp_id id = id_of(i);
        vec_check(wp_suggest_state_reserve(&st, (const uint8_t *)"k", 1) == WP_ERR_OK, NULL, "3.11",
                  "reserve %d", i);
        wp_suggest_state_commit(&st, &id, true);
    }
    vec_check(st.added_count == 6 && st.added_cap >= 6, NULL, "3.11", "six added tasks");
    wp_suggest_state_today(&st, d1); /* the same day: unchanged */
    vec_check(st.added_count == 6 && st.page == 2, NULL, "9.1", "the same day keeps the state");
    wp_suggest_state_today(&st, d2);
    vec_check(st.added_count == 0 && st.page == 0 && wp_day_compare(st.day, d2) == 0, NULL, "9.1",
              "a new day empties the state");
    wp_suggest_state_clear(&st);
    wp_suggest_state_free(&st);
    vec_check(st.added == NULL && st.added_cap == 0, NULL, "4.5", "free");
}

/* 4.5, 8.1: a next step whose title is empty (2.2 allows it) is a suggestion with the empty
   key; the keys of tasks come with their records, a step's key is worked out here. */
static void test_empty_step(void)
{
    static world w;
    memset(&w, 0, sizeof w);
    w.today = wp_day_today(2026, 3, 18);
    w.today_start = 1000;
    wp_task_rec *p = add_task(&w, "Plan");
    p->created = 50;
    add_step(&w, "Buy", 1, true);
    add_step(&w, "", 2, false);
    wp_arena *arena = NULL;
    if (wp_arena_new(&arena) != WP_ERR_OK)
        vec_die("out of memory");
    const wp_suggest_item *got = NULL;
    size_t count = 0;
    wp_err e = run_list(&w, NULL, 0, arena, &got, &count);
    vec_check(e == WP_ERR_OK && count == 1 && got[0].title_len == 0 && got[0].key_len == 0 &&
                  strcmp(got[0].reason, "Next step of Plan") == 0,
              NULL, "4.5", "an empty next step: error %d, %zu suggestions", (int)e, count);
    wp_arena_free(arena);
}

int main(int argc, char **argv)
{
    (void)argc, (void)argv;
    test_empty_step();
    test_list();
    test_counting();
    test_state();
    return vec_done("suggest");
}
