/* Checks of WO-3.08 (core/src/actions.h) against harness/vectors actions.tsv: each action of 3.2 to
   3.9 on the real store over the C fakes of H11, with the rule methods of reference/storage.py App
   (create_task, set_title, ..., change_budget) as the expected values.  A row is
     act ACTION LINES OWN NOW FAULT FORCE ARGS EDITED OUTCOME APPENDED DRAWS MODE TASKS STEPS BUDGET
   ACTION the action; LINES the lines of the setup (hex joined by ';') in another install's log;
   OWN the own log before the start (hex); NOW the device's clock; FAULT "-", "behind:HEX" (the own
   log changed behind the app: this line is put in it), fail_append, fail_flush (1.12 step 5),
   cache_fail (step 6), unavailable (1.10, from the start); FORCE the 8 bytes of random the action
   draws; ARGS the arguments, joined by ',' (ids as they are, texts as "x" and hex, "null" for NULL,
   "-" for a day when none); EDITED "0"|"1" and OUTCOME as wp_act_result says; APPENDED the bytes
   the action added to the own log; DRAWS the calls of random.bytes it made; MODE "Folder
   unavailable" afterwards (1.10); TASKS, STEPS and BUDGET what a fresh read of the cache holds after
   the action, in the form of items.tsv (WO-3.05).
   Then every allocation failing in turn on one row in four (the action either did nothing, or made
   its edit and the own log holds the same line), and the direct checks: a cache read error during
   wp_items_get (1.9), and one action for each rule that must not touch what it need not.
   actions_test VECTOR_DIR [CACHE_DIR] */
// covers: 1.12, 3.1, 3.2, 3.3, 3.4, 3.5, 3.6, 3.7, 3.8, 3.9
#include <inttypes.h>
#include <sqlite3.h>

#include "scenario.h"

#include "app_model.h"
#include "actions.h"
#include "crc32.h"
#include "hlc.h"
#include "values.h"

#define OWN_LOG "00000000000000aa.log"
#define OTHER_LOG "00000000000000bb.log"
#define INSTALL "00000000000000aa"

static const char *cache_dir;
static long cache_serial;

static uint8_t *unhex(const char *s, size_t *len)
{
    size_t n = strlen(s);
    *len = 0;
    if (strcmp(s, "-") == 0)
        n = 0;
    uint8_t *out = malloc(n / 2 + 1);
    if (!out || n % 2)
        vec_die("bad hex in vector");
    for (size_t k = 0; k < n / 2; k++) {
        int hi = vec_hexdigit(s[2 * k]), lo = vec_hexdigit(s[2 * k + 1]);
        if (hi < 0 || lo < 0)
            vec_die("bad hex in vector");
        out[k] = (uint8_t)(hi * 16 + lo);
    }
    *len = n / 2;
    return out;
}

static char *dup_text(const char *s)
{
    char *c = malloc(strlen(s) + 1);
    if (!c)
        vec_die("out of memory");
    strcpy(c, s);
    return c;
}

/* ---- One device, one store ------------------------------------------------------------ */

typedef struct run {
    wp_fake dev;
    app a;
    wp_items items;
    wp_arena *arena;
    char path[4096];
    bool open;
    uint8_t *force;
    size_t force_len;
    char *behind_hex;
} run;

static const char *outcome_word(wp_edits_outcome o)
{
    switch (o) {
    case WP_EDITS_WRITTEN:
        return "written";
    case WP_EDITS_DROPPED:
        return "dropped";
    case WP_EDITS_REFUSED:
        return "refused";
    case WP_EDITS_DISABLED:
        return "disabled";
    case WP_EDITS_BEHIND:
        return "behind";
    case WP_EDITS_FAILED:
        return "failed";
    case WP_EDITS_REBUILT:
        return "rebuilt";
    }
    return "(unknown)";
}

static const wp_fake_file *own_file(const run *r)
{
    const wp_fake_folder *d = wp_fake_folder_find(&r->dev, ROOT);
    return d ? wp_fake_file_find(d, OWN_LOG) : NULL;
}

static size_t own_len(const run *r)
{
    const wp_fake_file *f = own_file(r);
    return f && f->exists ? f->len : 0;
}

/* Hex of the own log from `from` on, "-" for none. */
static char *own_tail_hex(const run *r, size_t from)
{
    const wp_fake_file *f = own_file(r);
    size_t len = f && f->exists ? f->len : 0;
    if (len < from)
        vec_die("the own log got shorter");
    size_t n = len - from;
    char *out = malloc(n * 2 + 2);
    if (!out)
        vec_die("out of memory");
    if (n == 0) {
        strcpy(out, "-");
        return out;
    }
    for (size_t i = 0; i < n; i++)
        snprintf(out + 2 * i, 3, "%02x", f->data[from + i]);
    return out;
}

static void deliver_lines(wp_fake_folder *d, const char *name, const char *prefix_hex,
                          const char *lines)
{
    size_t cap = 16, len = 0;
    uint8_t *data = malloc(cap);
    if (!data)
        vec_die("out of memory");
    const char *parts[2] = {prefix_hex, lines};
    for (int i = 0; i < 2; i++) {
        if (!parts[i] || strcmp(parts[i], "-") == 0 || parts[i][0] == '\0')
            continue;
        char *copy = dup_text(parts[i]);
        for (char *p = copy; p;) {
            char *next = strchr(p, ';');
            if (next)
                *next++ = '\0';
            size_t n;
            uint8_t *bytes = unhex(p, &n);
            if (len + n > cap) {
                cap = (len + n) * 2;
                data = realloc(data, cap);
                if (!data)
                    vec_die("out of memory");
            }
            memcpy(data + len, bytes, n);
            len += n;
            free(bytes);
            p = next;
        }
        free(copy);
    }
    wp_fake_deliver(d, name, data, len);
    free(data);
}

/* The device of a row with the store started on it (1.8): other logs, the own log, the fault that
   holds from the start. */
static void run_start(run *r, const vec_file *v)
{
    memset(r, 0, sizeof *r);
    snprintf(r->path, sizeof r->path, "%s/actions_test-%ld.sqlite", cache_dir, cache_serial++);
    wp_fake_init(&r->dev, r->path, 1);
    r->dev.now_ms = vec_int(v, 4);
    wp_fake_put(&r->dev, WP_KEY_INSTALL_ID, (const uint8_t *)INSTALL, 16);
    wp_fake_folder *d = wp_fake_mkdir(&r->dev, ROOT);
    deliver_lines(d, OTHER_LOG, NULL, vec_str(v, 2));
    if (strcmp(vec_str(v, 3), "-") != 0)
        deliver_lines(d, OWN_LOG, vec_str(v, 3), NULL);
    const char *fault = vec_str(v, 5);
    if (strcmp(fault, "unavailable") == 0)
        d->available = false;
    memset(&r->a, 0, sizeof r->a);
    r->a.device = &r->dev;
    r->a.store.faults.good = BIG;
    r->a.good0 = BIG;
    app_set_faults(&r->a, 0, 0);
    wp_err e = wp_store_open(&r->a.store, wp_fake_host(&r->dev));
    r->a.alive = true;
    app_rearm(&r->a);
    if (e != WP_ERR_OK || r->a.store.exit != WP_OK)
        vec_die("%s:%ld: wp_store_open gave error %d, exit %d", v->path, v->number, (int)e,
                (int)r->a.store.exit);
    if (wp_arena_new(&r->arena) != WP_ERR_OK)
        vec_die("out of memory");
    wp_items_init(&r->items);
    r->open = true;
    /* The fault that comes after the start. */
    if (strncmp(fault, "behind:", 7) == 0) {
        r->behind_hex = dup_text(fault + 7);
        deliver_lines(d, OWN_LOG, vec_str(v, 3), r->behind_hex);
    } else if (strcmp(fault, "fail_append") == 0) {
        d->fail_append = 1;
    } else if (strcmp(fault, "fail_flush") == 0) {
        d->fail_flush = 1;
    } else if (strcmp(fault, "cache_fail") == 0) {
        app_set_faults(&r->a, 0, 1);
    }
    if (strcmp(vec_str(v, 6), "-") != 0)
        r->force = unhex(vec_str(v, 6), &r->force_len);
}

static void run_end(run *r)
{
    if (!r->open)
        return;
    wp_items_free(&r->items);
    wp_arena_free(r->arena);
    wp_store_close(&r->a.store);
    memset(&r->a.store, 0, sizeof r->a.store);
    wp_fake_cache_delete(&r->dev);
    wp_fake_free(&r->dev);
    free(r->force);
    free(r->behind_hex);
    r->open = false;
}

/* ---- Calling an action from a row ------------------------------------------------------- */

static wp_id id_of(const char *text)
{
    wp_id id;
    memset(&id, 0, sizeof id);
    if (strlen(text) != 17)
        vec_die("bad id %s in a vector", text);
    memcpy(id.text, text, 18);
    return id;
}

static wp_date date_of(const char *text)
{
    wp_date d = {2026, 12, 8};
    if (strcmp(text, "-") != 0 && !wp_day_parse((const uint8_t *)text, strlen(text), &d))
        vec_die("bad day %s in a vector", text);
    return d;
}

/* The arguments of a row, split on ',' (not in place). */
typedef struct args {
    char *copy;
    char *part[4];
    size_t n;
} args;

static void args_split(args *a, const char *text)
{
    a->copy = dup_text(text);
    a->n = 0;
    for (char *p = a->copy; p;) {
        if (a->n == 4)
            vec_die("too many arguments in a vector");
        a->part[a->n++] = p;
        char *c = strchr(p, ',');
        if (c)
            *c++ = '\0';
        p = c;
    }
}

static wp_err call_action(run *r, const vec_file *v, wp_act_result *res)
{
    wp_act a = {&r->a.store, &r->items, r->arena, wp_hlc_now(r->dev.now_ms)};
    const char *name = vec_str(v, 1);
    args g;
    args_split(&g, vec_str(v, 7));
    wp_err e = WP_ERR_OK;
#define NEED(k)                                                                                    \
    if (g.n != (k))                                                                                \
    vec_die("%s:%ld: %s takes %d arguments", v->path, v->number, name, (int)(k))
    if (strcmp(name, "create_task") == 0) {
        NEED(3);
        size_t len;
        uint8_t *text = unhex(g.part[0] + 1, &len);
        e = wp_actions_create_task(&a, text ? text : (const uint8_t *)"", len, date_of(g.part[1]),
                                   atoi(g.part[2]), res);
        free(text);
    } else if (strcmp(name, "set_title") == 0 || strcmp(name, "create_step") == 0 ||
               strcmp(name, "rename_step") == 0) {
        NEED(2);
        size_t len;
        uint8_t *text = unhex(g.part[1] + 1, &len);
        wp_id id = id_of(g.part[0]);
        const uint8_t *t = text ? text : (const uint8_t *)"";
        if (name[0] == 's')
            e = wp_actions_set_title(&a, &id, t, len, res);
        else if (name[0] == 'c')
            e = wp_actions_create_step(&a, &id, t, len, res);
        else
            e = wp_actions_rename_step(&a, &id, t, len, res);
        free(text);
    } else if (strcmp(name, "set_icon") == 0) {
        NEED(2);
        wp_id id = id_of(g.part[0]);
        e = wp_actions_set_icon(&a, &id, atoi(g.part[1]), res);
    } else if (strcmp(name, "set_priority") == 0) {
        NEED(2);
        wp_id id = id_of(g.part[0]);
        e = wp_actions_set_priority(&a, &id, atoi(g.part[1]), res);
    } else if (strcmp(name, "set_length") == 0) {
        NEED(2);
        wp_id id = id_of(g.part[0]);
        e = wp_actions_set_length(&a, &id, strtoll(g.part[1], NULL, 10), res);
    } else if (strcmp(name, "set_start") == 0) {
        NEED(2);
        wp_id id = id_of(g.part[0]);
        e = wp_actions_set_start(&a, &id, atoi(g.part[1]), res);
    } else if (strcmp(name, "put_on_day") == 0) {
        NEED(3);
        wp_id id = id_of(g.part[0]);
        e = wp_actions_put_on_day(&a, &id, date_of(g.part[1]), atoi(g.part[2]), res);
    } else if (strcmp(name, "move_step") == 0) {
        NEED(2);
        wp_id id = id_of(g.part[0]), before;
        bool has = strcmp(g.part[1], "null") != 0;
        if (has)
            before = id_of(g.part[1]);
        e = wp_actions_move_step(&a, &id, has ? &before : NULL, res);
    } else if (strcmp(name, "change_budget") == 0) {
        NEED(2);
        e = wp_actions_change_budget(&a, atoi(g.part[0]), strtoll(g.part[1], NULL, 10), res);
    } else {
        NEED(1);
        wp_id id = id_of(g.part[0]);
        wp_err (*fn)(const wp_act *, const wp_id *, wp_act_result *) = NULL;
        if (strcmp(name, "tick") == 0)
            fn = wp_actions_tick;
        else if (strcmp(name, "untick") == 0)
            fn = wp_actions_untick;
        else if (strcmp(name, "delete") == 0)
            fn = wp_actions_delete_task;
        else if (strcmp(name, "put_on_todo") == 0)
            fn = wp_actions_put_on_todo;
        else if (strcmp(name, "tick_step") == 0)
            fn = wp_actions_tick_step;
        else if (strcmp(name, "untick_step") == 0)
            fn = wp_actions_untick_step;
        else if (strcmp(name, "delete_step") == 0)
            fn = wp_actions_delete_step;
        else
            vec_die("%s:%ld: unknown action %s", v->path, v->number, name);
        e = fn(&a, &id, res);
    }
#undef NEED
    free(g.copy);
    return e;
}

/* ---- The snapshot after the action ----------------------------------------------------------- */

static void put_hex(wp_buf *b, const uint8_t *data, size_t len)
{
    if (len == 0) {
        wp_buf_append_str(b, "-");
        return;
    }
    for (size_t i = 0; i < len; i++) {
        char two[3];
        snprintf(two, sizeof two, "%02x", data[i]);
        wp_buf_append_str(b, two);
    }
}

static void put_fmt(wp_buf *b, const char *fmt, long long x)
{
    char text[64];
    snprintf(text, sizeof text, fmt, x);
    wp_buf_append_str(b, text);
}

/* The tasks, steps and budget of `it` in the form of items.tsv (WO-3.05), as gen.py's _items_dump. */
static void items_dump(const wp_items *it, wp_buf *out)
{
    for (size_t i = 0; i < it->task_count; i++) {
        const wp_task_rec *t = &it->tasks[i];
        if (i)
            wp_buf_append_str(out, ";");
        wp_buf_append_str(out, t->id.text);
        wp_buf_append_str(out, ":");
        put_hex(out, t->title, t->title_len);
        int icon = -1;
        for (int k = 0; k < WP_ICON_COUNT; k++)
            if (strcmp(wp_values_icon_name(k), t->icon) == 0)
                icon = k;
        put_fmt(out, ":%lld", t->created);
        put_fmt(out, ":%lld", icon);
        put_fmt(out, ":%lld:", t->prio);
        if (!t->place.on_day) {
            wp_buf_append_str(out, "-");
        } else {
            char day[11];
            wp_day_format(t->place.day, day);
            wp_buf_append_str(out, day);
            put_fmt(out, "/%lld", t->place.part);
            put_fmt(out, "/%lld", t->place.start);
            put_fmt(out, "/%lld", t->place.at);
        }
        put_fmt(out, ":%lld:", t->len);
        if (t->done)
            put_fmt(out, "%lld", t->done_at);
        else
            wp_buf_append_str(out, "-");
        put_fmt(out, ":%lld", t->kept);
        put_fmt(out, ":%lld", t->deleted);
        put_fmt(out, ":%lld", t->visible);
        put_fmt(out, ":%lld", (long long)t->steps_visible);
        put_fmt(out, ":%lld", (long long)t->steps_done);
    }
    if (it->task_count == 0)
        wp_buf_append_str(out, "-");
    wp_buf_append_str(out, "\t");
    for (size_t i = 0; i < it->step_count; i++) {
        const wp_step_rec *s = &it->steps[i];
        if (i)
            wp_buf_append_str(out, ";");
        wp_buf_append_str(out, s->id.text);
        wp_buf_append_str(out, ":");
        put_hex(out, s->task, s->task_len);
        wp_buf_append_str(out, ":");
        put_hex(out, s->title, s->title_len);
        put_fmt(out, ":%lld", s->pos);
        put_fmt(out, ":%lld", s->done);
        put_fmt(out, ":%lld", s->deleted);
        put_fmt(out, ":%lld:", s->visible);
        if (s->task_index == SIZE_MAX)
            wp_buf_append_str(out, "-");
        else
            put_fmt(out, "%lld", (long long)s->task_index);
    }
    if (it->step_count == 0)
        wp_buf_append_str(out, "-");
    wp_buf_append_str(out, "\t");
    for (int i = 0; i < 7; i++) {
        if (i)
            wp_buf_append_str(out, ",");
        put_fmt(out, "%lld", it->budget[i]);
    }
    wp_buf_terminate(out);
}

/* What a fresh read of the cache holds, against the three last columns of the row (the state the
   reference's App is in after the action: the edit applied, a catch-up or rebuild run). */
static void check_state(const vec_file *v, const char *what, run *r)
{
    wp_items fresh;
    wp_items_init(&fresh);
    wp_err e = wp_items_get(&fresh, &r->a.store);
    vec_check(e == WP_ERR_OK, v, "1.12", "%s: wp_items_get after the action gave %d", what, (int)e);
    if (e == WP_ERR_OK) {
        wp_buf got;
        wp_buf_init(&got);
        items_dump(&fresh, &got);
        char want[1 << 16];
        int n = snprintf(want, sizeof want, "%s\t%s\t%s", vec_str(v, 13), vec_str(v, 14),
                         vec_str(v, 15));
        vec_check(n > 0 && (size_t)n < sizeof want && strcmp((const char *)got.data, want) == 0, v,
                  "1.12", "%s: the snapshot after %s is not the reference's\n  got  %s\n  want %s",
                  what, vec_str(v, 1), (const char *)got.data, want);
        wp_buf_free(&got);
    }
    vec_check(r->a.store.due == WP_DUE_NONE && r->a.store.cache != NULL, v, "1.12",
              "%s: %s left something due (%d)", what, vec_str(v, 1), (int)r->a.store.due);
    wp_items_free(&fresh);
}

/* ---- The checks of a row --------------------------------------------------------------------- */

#define NOT_SET ((wp_edits_outcome)99)

static void check_result(const vec_file *v, const char *what, const run *r,
                         const wp_act_result *res, size_t log_before, unsigned long draws_before,
                         bool whole)
{
    const char *name = vec_str(v, 1);
    bool edited = strcmp(vec_str(v, 8), "1") == 0;
    vec_check(res->edited == edited, v, "1.12", "%s: %s edited %d, want %d", what, name,
              (int)res->edited, (int)edited);
    if (res->edited && edited)
        vec_check(strcmp(outcome_word(res->outcome), vec_str(v, 9)) == 0, v, "1.12",
                  "%s: %s ended %s, want %s", what, name, outcome_word(res->outcome),
                  vec_str(v, 9));
    char *tail = own_tail_hex(r, log_before);
    vec_check(strcmp(tail, vec_str(v, 10)) == 0, v, "1.12", "%s: %s appended %s, want %s", what,
              name, tail, vec_str(v, 10));
    free(tail);
    if (whole) {
        vec_check(r->dev.calls[WP_FAKE_CALL_BYTES] - draws_before ==
                      (unsigned long)vec_int(v, 11),
                  v, "3.2", "%s: %s drew %lu times, want %s", what, name,
                  r->dev.calls[WP_FAKE_CALL_BYTES] - draws_before, vec_str(v, 11));
        vec_check(r->a.store.unavailable == (vec_int(v, 12) == 1), v, "1.10",
                  "%s: %s left Folder unavailable %d, want %s", what, name,
                  (int)r->a.store.unavailable, vec_str(v, 12));
        vec_check(r->a.store.exit == WP_OK, v, "1.9", "%s: %s ended the app (%d)", what, name,
                  (int)r->a.store.exit);
    }
}

static void run_row(const vec_file *v, long number)
{
    static run r;
    run_start(&r, v);
    if (r.force)
        wp_fake_force(&r.dev, r.force, r.force_len);
    size_t before = own_len(&r);
    unsigned long draws = r.dev.calls[WP_FAKE_CALL_BYTES];
    wp_act_result res = {false, NOT_SET};
    wp_err e = call_action(&r, v, &res);
    app_rearm(&r.a);
    vec_check(e == WP_ERR_OK, v, "1.12", "%s gave error %d", vec_str(v, 1), (int)e);
    if (e == WP_ERR_OK) {
        check_result(v, "run", &r, &res, before, draws, true);
        check_state(v, "run", &r);
    }
    run_end(&r);

    /* Every allocation failing in turn, on a fresh device, one row in four, and only for a row
       that makes no fault: the action either did nothing before the edit, or made it. */
    if (number % 4 != 0 || strcmp(vec_str(v, 5), "-") != 0 || e != WP_ERR_OK)
        return;
    run_start(&r, v);
    before = own_len(&r);
    bool done = false;
    for (long k = 0; k < 600 && !done; k++) {
        if (r.force && r.dev.forced_count == 0)
            wp_fake_force(&r.dev, r.force, r.force_len);
        wp_arena_reset(r.arena);
        res = (wp_act_result){false, NOT_SET};
        wp_buf_fail_after(k);
        e = call_action(&r, v, &res);
        wp_buf_fail_after(-1);
        vec_check(e == WP_ERR_OK || e == WP_ERR_NO_MEMORY, v, "1.12",
                  "allocation %ld failing: error %d", k, (int)e);
        if (e == WP_ERR_OK) {
            check_result(v, "sweep", &r, &res, before, draws, false);
            check_state(v, "sweep", &r);
            done = true;
        } else if (own_len(&r) == before) {
            vec_check(!res.edited || res.outcome == NOT_SET, v, "1.12",
                      "allocation %ld failing: an edit was reported that was not made", k);
        } else {
            /* The edit stands (waypoint.h, WP_NO_MEMORY): the one line. */
            char *tail = own_tail_hex(&r, before);
            vec_check(strcmp(tail, vec_str(v, 10)) == 0, v, "1.12",
                      "allocation %ld failing: the own log holds %s, want %s", k, tail,
                      vec_str(v, 10));
            free(tail);
            if (res.outcome != NOT_SET)
                vec_check(res.edited && res.outcome == WP_EDITS_WRITTEN, v, "1.12",
                          "allocation %ld failing after the edit: result %d %d", k,
                          (int)res.edited, (int)res.outcome);
            done = true;
        }
    }
    vec_check(done, v, "1.12", "%s still fails with 600 allocations allowed", vec_str(v, 1));
    wp_buf_fail_after(-1);
    run_end(&r);
}

/* ---- Direct checks ---------------------------------------------------------------------------- */

static const char *T1 = "t0000000000000001";
static const char *S1 = "s0000000000000001";
static const char *S2 = "s0000000000000002";

/* A valid line (1.3) of writes: [item, field, JSON value] triples. */
static size_t make_line(uint8_t *out, size_t cap, int64_t l, const char *writes)
{
    char json[2048];
    int n = snprintf(json, sizeof json, "{\"l\":%" PRId64 ",\"c\":1,\"d\":\"00000000000000bb\",\"w\":[%s]}", l,
                     writes);
    if (n < 0 || (size_t)n >= sizeof json)
        vec_die("line too long");
    uint32_t crc = wp_crc32((const uint8_t *)json, (size_t)n);
    int m = snprintf((char *)out, cap, "%08" PRIx32 " %s\n", crc, json);
    if (m < 0 || (size_t)m >= cap)
        vec_die("line too long");
    return (size_t)m;
}

static void direct_start(run *r, const char *now)
{
    memset(r, 0, sizeof *r);
    snprintf(r->path, sizeof r->path, "%s/actions_test-d%ld.sqlite", cache_dir, cache_serial++);
    wp_fake_init(&r->dev, r->path, 1);
    r->dev.now_ms = strtoll(now, NULL, 10);
    wp_fake_put(&r->dev, WP_KEY_INSTALL_ID, (const uint8_t *)INSTALL, 16);
    wp_fake_folder *d = wp_fake_mkdir(&r->dev, ROOT);
    uint8_t buf[4096];
    size_t len = 0;
    char w[1024];
    snprintf(w, sizeof w,
             "[\"%s\",\"title\",\"Task\"],[\"%s\",\"place\",{\"day\":\"2026-12-08\",\"part\":1,\"start\":null,\"at\":5}]",
             T1, T1);
    len += make_line(buf + len, sizeof buf - len, 10, w);
    snprintf(w, sizeof w,
             "[\"%s\",\"task\",\"%s\"],[\"%s\",\"title\",\"a\"],[\"%s\",\"pos\",1],"
             "[\"%s\",\"task\",\"%s\"],[\"%s\",\"title\",\"b\"],[\"%s\",\"pos\",2]",
             S1, T1, S1, S1, S2, T1, S2, S2);
    len += make_line(buf + len, sizeof buf - len, 11, w);
    wp_fake_deliver(d, OTHER_LOG, buf, len);
    r->a.device = &r->dev;
    r->a.store.faults.good = BIG;
    r->a.good0 = BIG;
    app_set_faults(&r->a, 0, 0);
    if (wp_store_open(&r->a.store, wp_fake_host(&r->dev)) != WP_ERR_OK || r->a.store.exit != WP_OK)
        vec_die("direct start failed");
    r->a.alive = true;
    app_rearm(&r->a);
    if (wp_arena_new(&r->arena) != WP_ERR_OK)
        vec_die("out of memory");
    wp_items_init(&r->items);
    r->open = true;
}

/* 1.9: wp_items_get returns WP_ERR_CACHE (the entries are gone from the open cache): the action
   made no edit, the cache is rebuilt from the logs as after an edit, and nothing is left due. */
static void test_read_error(void)
{
    static const char *names[] = {"put_on_day", "set_start", "create_step", "move_step",
                                  "change_budget"};
    for (size_t k = 0; k < sizeof names / sizeof *names; k++) {
        static run r;
        direct_start(&r, "1800000000000");
        wp_items_init(&r.items);
        char *msg = NULL;
        if (sqlite3_exec(wp_cache_db(r.a.store.cache), "DROP TABLE entries", NULL, NULL, &msg) !=
            SQLITE_OK)
            vec_die("cannot drop the entries: %s", msg ? msg : "?");
        size_t before = own_len(&r);
        wp_act a = {&r.a.store, &r.items, r.arena, wp_hlc_now(r.dev.now_ms)};
        wp_id t = id_of(T1), s = id_of(S1);
        wp_act_result res = {true, WP_EDITS_WRITTEN};
        wp_err e;
        uint8_t id8[8] = {1, 2, 3, 4, 5, 6, 7, 8};
        wp_fake_force(&r.dev, id8, 8);
        if (k == 0)
            e = wp_actions_put_on_day(&a, &t, (wp_date){2026, 12, 9}, 2, &res);
        else if (k == 1)
            e = wp_actions_set_start(&a, &t, 800, &res);
        else if (k == 2)
            e = wp_actions_create_step(&a, &t, (const uint8_t *)"new", 3, &res);
        else if (k == 3)
            e = wp_actions_move_step(&a, &s, NULL, &res);
        else
            e = wp_actions_change_budget(&a, 2, 60, &res);
        vec_check(e == WP_ERR_OK && !res.edited, NULL, "1.9", "%s with a cache read error: %d %d",
                  names[k], (int)e, (int)res.edited);
        vec_check(own_len(&r) == before, NULL, "1.9", "%s with a cache read error wrote",
                  names[k]);
        vec_check(r.a.store.exit == WP_OK && r.a.store.cache != NULL &&
                      r.a.store.due == WP_DUE_NONE,
                  NULL, "1.9", "%s: the cache was not rebuilt (exit %d, due %d)", names[k],
                  (int)r.a.store.exit, (int)r.a.store.due);
        /* The rebuilt cache holds what the logs hold. */
        wp_items fresh;
        wp_items_init(&fresh);
        vec_check(wp_items_get(&fresh, &r.a.store) == WP_ERR_OK && fresh.task_count == 1 &&
                      fresh.step_count == 2,
                  NULL, "1.9", "%s: the rebuilt cache lacks the logged items", names[k]);
        wp_items_free(&fresh);
        /* And the action works afterwards. */
        wp_arena_reset(r.arena);
        wp_items_free(&r.items);
        wp_items_init(&r.items);
        res = (wp_act_result){false, NOT_SET};
        e = wp_actions_change_budget(&a, 0, 61, &res);
        vec_check(e == WP_ERR_OK && res.edited && res.outcome == WP_EDITS_WRITTEN, NULL, "1.9",
                  "%s: the action after the rebuild: %d %d", names[k], (int)e, (int)res.edited);
        run_end(&r);
    }
}

/* The reference's rules for what an action reads: a task or step the snapshot does not have reads
   as defaults, and the rule still applies (3.8, 3.3). */
static void test_unknown_items(void)
{
    static run r;
    direct_start(&r, "1800000000000");
    wp_act a = {&r.a.store, &r.items, r.arena, wp_hlc_now(r.dev.now_ms)};
    wp_id missing = id_of("t00000000000dead0");
    wp_act_result res = {false, NOT_SET};
    size_t before = own_len(&r);
    wp_err e = wp_actions_set_priority(&a, &missing, 2, &res);
    vec_check(e == WP_ERR_OK && res.edited && res.outcome == WP_EDITS_WRITTEN &&
                  own_len(&r) > before,
              NULL, "3.3", "set_priority of a task the snapshot lacks");
    before = own_len(&r);
    res = (wp_act_result){false, NOT_SET};
    e = wp_actions_set_start(&a, &missing, 5, &res);
    vec_check(e == WP_ERR_OK && !res.edited && own_len(&r) == before, NULL, "3.7",
              "set_start of a task with no place");
    run_end(&r);
}

int main(int argc, char **argv)
{
    cache_dir = argc > 2 ? argv[2] : argv[1];
    vec_file v;
    vec_open(&v, vec_path(argc, argv, "actions.tsv"));
    long rows = 0;
    while (vec_next(&v)) {
        if (strcmp(vec_str(&v, 0), "act") != 0)
            vec_die("%s:%ld: unknown row kind %s", v.path, v.number, vec_str(&v, 0));
        run_row(&v, ++rows);
    }
    vec_check(rows > 800, NULL, "3.2", "%ld rows", rows);
    test_read_error();
    test_unknown_items();
    return vec_done("actions");
}
