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
   WO-4.05 adds two columns: PRE the operations that come first on the same device ("-" for none; joined
   by '|': "act/NAME/ARGS/FORCE" one action as in this row, "deliver/HEX" another install's log gets
   that line, "pass" a read pass), run before FAULT is set; and SLOTS the undo slots the reference
   holds after the action ("task,field,before,after,l,c,d" joined by ';', before and after as hex of
   their JSON text, "-" for none).  Two more actions: move (ARGS "task,day": 5.6) and undo (ARGS
   "task,place|len|deleted": 7.3).  All of that needs the slots of WO-4.05 (WP_HAS_UNDO_SLOTS, set by
   CMake once actions.h shows them); until then the rows that have PRE, move or undo are skipped and the
   SLOTS column is not read.
   Then every allocation failing in turn on one row in four (the action either did nothing, or made
   its edit and the own log holds the same line), and the direct checks: a cache read error during
   wp_items_get (1.9), and one action for each rule that must not touch what it need not.
   actions_test VECTOR_DIR [CACHE_DIR] */
// covers: 1.12, 3.1, 3.2, 3.3, 3.4, 3.5, 3.6, 3.7, 3.8, 3.9, 5.6, 6.1, 6.2, 6.3, 6.5, 7.1, 7.3
#include <inttypes.h>
#include <sqlite3.h>

#include "scenario.h"
#include "sqfail.h"
#include "sqhook.h"

#include "app_model.h"
#include "actions.h"
#include "crc32.h"
#include "hlc.h"
#include "entries.h"
#include "json.h"
#include "line.h"
#include "json_equal.h"
#include "ownrun.h"
#include "repeat.h"
#include "timer.h"
#include "values.h"
#ifdef WP_HAS_UNDO_SLOTS
#include "undo.h"
#endif

#define OWN_LOG "00000000000000aa.log"
#define OTHER_LOG "00000000000000bb.log"
#define INSTALL "00000000000000aa"
#define OTHER_ID "00000000000000bb" /* the install of OTHER_LOG */

static const char *cache_dir;
static char cache_tag[24] = ""; /* "-p1": the cache files of part 1 (vec_parts) */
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
    wp_arena *pass; /* the last step of a read pass (6.3) */
    char path[4096];
    bool open;
    uint8_t *force;
    size_t force_len;
#ifdef WP_HAS_UNDO_SLOTS
    wp_undo_slots undo;
#endif
} run;

static void pass_step(void *ctx, int64_t now);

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

#ifdef WP_HAS_UNDO_SLOTS
/* The local date of the device's clock (0.1), as the core reads it. */
static wp_date local_today(const run *r)
{
    int y, m, d;
    const wp_clock *c = &r->a.store.host.clock;
    c->local_date(c->ctx, &y, &m, &d);
    return wp_day_today(y, m, d);
}
#endif

/* The device of a row with the store started on it (1.8): other logs, the own log, the fault that
   holds from the start. */
static void run_start(run *r, const vec_file *v)
{
    memset(r, 0, sizeof *r);
    snprintf(r->path, sizeof r->path, "%s/actions_test%s-%ld.sqlite", cache_dir, cache_tag,
             cache_serial++);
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
    /* 6.3 is the last step of every read pass, the startup's included (ui.c wp_ui_last_step). */
    if (wp_arena_new(&r->arena) != WP_ERR_OK || wp_arena_new(&r->pass) != WP_ERR_OK)
        vec_die("out of memory");
    wp_items_init(&r->items);
    r->a.store.last_step = pass_step;
    r->a.store.last_step_ctx = r;
    wp_err e = wp_store_open(&r->a.store, wp_fake_host(&r->dev));
    r->a.alive = true;
    app_rearm(&r->a);
    if (e != WP_ERR_OK || r->a.store.exit != WP_OK)
        vec_die("%s:%ld: wp_store_open gave error %d, exit %d", v->path, v->number, (int)e,
                (int)r->a.store.exit);
    r->open = true;
#ifdef WP_HAS_UNDO_SLOTS
    wp_undo_init(&r->undo, local_today(r));
#endif
}

/* The fault that comes after the start and the operations that come first, and the random bytes
   of the action. */
static void run_arm(run *r, const vec_file *v)
{
    wp_fake_folder *d = wp_fake_folder_find(&r->dev, ROOT);
    const char *fault = vec_str(v, 5);
    if (strncmp(fault, "behind:", 7) == 0) {
        const wp_fake_file *f = wp_fake_file_find(d, OWN_LOG);
        size_t n, have = f && f->exists ? f->len : 0;
        uint8_t *line = unhex(fault + 7, &n);
        uint8_t *all = malloc(have + n + 1);
        if (!all)
            vec_die("out of memory");
        if (have)
            memcpy(all, f->data, have);
        memcpy(all + have, line, n);
        wp_fake_deliver(d, OWN_LOG, all, have + n);
        free(all);
        free(line);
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
    wp_arena_free(r->pass);
    r->pass = NULL;
#ifdef WP_HAS_UNDO_SLOTS
    wp_undo_free(&r->undo);
#endif
    wp_store_close(&r->a.store);
    memset(&r->a.store, 0, sizeof r->a.store);
    wp_fake_cache_delete(&r->dev);
    wp_fake_free(&r->dev);
    free(r->force);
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

/* What an action works with (wp_act of actions.h; the slots and today from WO-4.05 on). */
static wp_act mk_act(run *r)
{
    wp_act a;
    memset(&a, 0, sizeof a);
    a.store = &r->a.store;
    a.items = &r->items;
    a.arena = r->arena;
    a.now = wp_hlc_now(r->dev.now_ms);
    /* The start of today (0.1), as the core reads it: the To-do list a drop lands in (4.1). */
    const wp_clock *c = &r->a.store.host.clock;
    a.today_start = wp_hlc_now(c->today_start_ms(c->ctx));
#ifdef WP_HAS_UNDO_SLOTS
    a.undo = &r->undo;
    a.today = local_today(r);
#endif
    return a;
}

/* 6.3 as the core runs it (ui.c wp_ui_last_step): the last step of a read pass, in an arena of
   its own, at the pass's "now". */
static void pass_step(void *ctx, int64_t now)
{
    run *r = ctx;
    wp_store *store = &r->a.store;
    wp_act a = mk_act(r);
    wp_arena_reset(r->pass);
    a.arena = r->pass;
    a.now = now;
    wp_act_result res = {false, WP_EDITS_DROPPED};
    wp_err e = wp_actions_after_read_pass(&a, &res);
    if (e == WP_ERR_NO_MEMORY) {
        store->last_step_no_memory = true;
    } else if (e == WP_ERR_CACHE) {
        if (store->rebuilding)
            store->exit = WP_EXIT_NO_LOCAL_DATA;
        else
            store->due = WP_DUE_REBUILD;
    }
}

/* 6.5 "Save" as the reference's save_minutes: only while the question is shown (no snooze in
   these rows; not in "Folder unavailable" mode, 1.10). */
static wp_err save_minutes(run *r, const wp_act *a, int64_t m, wp_act_result *res)
{
    static const wp_snooze none = {true, false, 0, 0};
    bool running = false;
    const uint8_t *task = NULL;
    size_t task_len = 0;
    int64_t start = 0;
    wp_err e = wp_items_get(&r->items, &r->a.store);
    if (e == WP_ERR_OK)
        e = wp_ownrun_get(&r->a.store, r->arena, &running, &task, &task_len, &start);
    if (e != WP_ERR_OK)
        return e;
    res->edited = false;
    res->outcome = WP_EDITS_DROPPED;
    if (!running || r->a.store.unavailable)
        return WP_ERR_OK;
    const size_t t = wp_items_task(&r->items, task, task_len);
    if (!wp_timer_question(start, t == SIZE_MAX ? 0 : r->items.tasks[t].len, &none, a->now))
        return WP_ERR_OK;
    return wp_actions_save_minutes(a, m, res);
}

/* One action of a row, or of one of its first operations: NAME and ARGS as the columns hold them. */
static wp_err call_action(run *r, const vec_file *v, const char *name, const char *argtext,
                          wp_act_result *res)
{
    wp_act a = mk_act(r);
    args g;
    args_split(&g, argtext);
    wp_err e = WP_ERR_OK;
#define NEED(k)                                                                                    \
    if (g.n != (k))                                                                                \
    vec_die("%s:%ld: %s takes %d arguments", v->path, v->number, name, (int)(k))
    if (strcmp(name, "create_task") == 0) {
        NEED(3);
        size_t len;
        uint8_t *text = unhex(g.part[0] + 1, &len);
        e = wp_actions_create_task(&a, text ? text : (const uint8_t *)"", len, date_of(g.part[1]),
                                   atoi(g.part[2]), 0, res);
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
    } else if (strcmp(name, "set_step_icon") == 0) {
        NEED(2);
        wp_id id = id_of(g.part[0]);
        e = wp_actions_set_step_icon(&a, &id, atoi(g.part[1]), res);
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
    } else if (strcmp(name, "drop_on_day") == 0 || strcmp(name, "drop_on_todo") == 0) {
        const bool on_day = name[8] == 'd';
        NEED(on_day ? 4 : 2);
        wp_id id = id_of(g.part[0]);
        wp_id before = id;
        const char *b = g.part[on_day ? 3 : 1];
        bool has = strcmp(b, "null") != 0;
        if (has)
            before = id_of(b);
        wp_actions_target to = {on_day, {0, 0, 0}, 0};
        if (on_day) {
            to.day = date_of(g.part[1]);
            to.part = atoi(g.part[2]);
        }
        e = wp_actions_put(&a, &id, &to, true, has ? &before : NULL, res);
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
    } else if (strcmp(name, "stop_timer") == 0) {
        NEED(1); /* "-" */
        e = wp_actions_stop_timer(&a, res);
    } else if (strcmp(name, "save_typed") == 0) { /* 6.6 */
        NEED(2);
        wp_id id = id_of(g.part[0]);
        e = wp_actions_save_typed(&a, &id, strtoll(g.part[1], NULL, 10), res);
    } else if (strcmp(name, "save_minutes") == 0) {
        NEED(1);
        e = save_minutes(r, &a, strtoll(g.part[0], NULL, 10), res);
#ifdef WP_HAS_UNDO_SLOTS
    } else if (strcmp(name, "move") == 0) {
        NEED(2);
        wp_id id = id_of(g.part[0]);
        e = wp_actions_move_to_next_day(&a, &id, date_of(g.part[1]), res);
    } else if (strcmp(name, "undo") == 0) {
        NEED(2);
        wp_id id = id_of(g.part[0]);
        wp_undo_field field = strcmp(g.part[1], "place") == 0 ? WP_UNDO_PLACE
                              : strcmp(g.part[1], "len") == 0 ? WP_UNDO_LENGTH
                              : strcmp(g.part[1], "seg") == 0 ? WP_UNDO_SEGMENT
                                                              : WP_UNDO_DELETED;
        if (field == WP_UNDO_DELETED && strcmp(g.part[1], "deleted") != 0)
            vec_die("%s:%ld: bad undo field %s", v->path, v->number, g.part[1]);
        e = wp_actions_undo(&a, &id, field, res);
#endif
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
        else if (strcmp(name, "start_timer") == 0)
            fn = wp_actions_start_timer;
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
        vec_check(r->dev.calls[WP_FAKE_CALL_BYTES] - draws_before == (unsigned long)vec_int(v, 11),
                  v, "3.2", "%s: %s drew %lu times, want %s", what, name,
                  r->dev.calls[WP_FAKE_CALL_BYTES] - draws_before, vec_str(v, 11));
        vec_check(r->a.store.unavailable == (vec_int(v, 12) == 1), v, "1.10",
                  "%s: %s left Folder unavailable %d, want %s", what, name,
                  (int)r->a.store.unavailable, vec_str(v, 12));
        vec_check(r->a.store.exit == WP_OK, v, "1.9", "%s: %s ended the app (%d)", what, name,
                  (int)r->a.store.exit);
    }
}

#ifdef WP_HAS_UNDO_SLOTS
/* ---- The undo slots (7.1) against the reference's ------------------------------------------- */

#define MAX_WANT 64

typedef struct want_slot {
    char task[18];
    wp_undo_field field;
    uint8_t *before, *after;
    size_t before_len, after_len;
    wp_stamp stamp;
} want_slot;

typedef struct want {
    want_slot s[MAX_WANT];
    size_t n;
} want;

static wp_undo_field field_of(const char *name)
{
    if (strcmp(name, "place") == 0)
        return WP_UNDO_PLACE;
    if (strcmp(name, "len") == 0)
        return WP_UNDO_LENGTH;
    if (strcmp(name, "deleted") == 0)
        return WP_UNDO_DELETED;
    if (strcmp(name, "seg") == 0)
        return WP_UNDO_SEGMENT;
    vec_die("bad undo field %s", name);
}

/* The SLOTS column. */
static void want_parse(const vec_file *v, const char *text, want *w)
{
    w->n = 0;
    if (strcmp(text, "-") == 0)
        return;
    char *copy = dup_text(text);
    for (char *p = copy; p;) {
        char *next = strchr(p, ';');
        if (next)
            *next++ = '\0';
        char *f[7];
        size_t k = 0;
        for (char *q = p; q && k < 7;) {
            f[k++] = q;
            char *c = strchr(q, ',');
            if (c)
                *c++ = '\0';
            q = c;
        }
        if (k != 7 || w->n == MAX_WANT || strlen(f[0]) != 17 || strlen(f[6]) != 16)
            vec_die("%s:%ld: bad slots column", v->path, v->number);
        want_slot *s = &w->s[w->n++];
        memset(s, 0, sizeof *s);
        memcpy(s->task, f[0], 18);
        s->field = field_of(f[1]);
        s->before = unhex(f[2], &s->before_len);
        s->after = unhex(f[3], &s->after_len);
        s->stamp.l = strtoll(f[4], NULL, 10);
        s->stamp.c = strtoll(f[5], NULL, 10);
        memcpy(s->stamp.d, f[6], 16);
        p = next;
    }
    free(copy);
}

static void want_free(want *w)
{
    for (size_t i = 0; i < w->n; i++) {
        free(w->s[i].before);
        free(w->s[i].after);
    }
    w->n = 0;
}

static const want_slot *want_find(const want *w, const wp_id *task, wp_undo_field field)
{
    for (size_t i = 0; i < w->n; i++)
        if (strcmp(w->s[i].task, task->text) == 0 && w->s[i].field == field)
            return &w->s[i];
    return NULL;
}

/* Two JSON texts that are equal by 0.6 (the slot keeps the cache's text, the reference writes its
   own). */
static bool json_same(const uint8_t *a, size_t alen, const uint8_t *b, size_t blen)
{
    wp_arena *arena = NULL;
    if (wp_arena_new(&arena) != WP_ERR_OK)
        vec_die("out of memory");
    wp_json_doc da, db;
    bool va = false, vb = false, eq = false;
    wp_err e = wp_json_parse(a, alen, arena, &va, &da);
    if (e == WP_ERR_OK)
        e = wp_json_parse(b, blen, arena, &vb, &db);
    if (e == WP_ERR_OK && va && vb)
        e = wp_json_equal(&da, 0, &db, 0, &eq);
    wp_arena_free(arena);
    if (e != WP_ERR_OK)
        vec_die("out of memory comparing slots");
    return va && vb && eq;
}

static bool slot_matches(const wp_undo_slot *s, const want_slot *w)
{
    return strcmp(s->task.text, w->task) == 0 && s->field == w->field && s->stamp.l == w->stamp.l &&
           s->stamp.c == w->stamp.c && memcmp(s->stamp.d, w->stamp.d, 16) == 0 &&
           s->before_len <= s->value.len &&
           json_same(s->value.data, s->before_len, w->before, w->before_len) &&
           json_same(s->value.data + s->before_len, s->value.len - s->before_len, w->after,
                     w->after_len);
}

static bool slot_same_bytes(const wp_undo_slot *a, const wp_undo_slot *b)
{
    return a->before_len == b->before_len && a->value.len == b->value.len &&
           a->stamp.l == b->stamp.l && a->stamp.c == b->stamp.c &&
           memcmp(a->stamp.d, b->stamp.d, 16) == 0 &&
           (a->value.len == 0 || memcmp(a->value.data, b->value.data, a->value.len) == 0);
}

/* 7.1: the slots after the action are the reference's: the same pairs, the same values and stamps. */
static void check_slots(const vec_file *v, const char *what, const run *r)
{
    want w;
    want_parse(v, vec_str(v, 17), &w);
    const wp_undo_slots *u = &r->undo;
    vec_check(u->count == w.n, v, "7.1", "%s: %s left %zu slots, want %zu", what, vec_str(v, 1),
              u->count, w.n);
    for (size_t i = 0; i < w.n; i++) {
        wp_id task = id_of(w.s[i].task);
        const wp_undo_slot *s = wp_undo_find(u, &task, w.s[i].field);
        vec_check(s != NULL && slot_matches(s, &w.s[i]), v, "7.1", "%s: %s: the slot of %s %s %s",
                  what, vec_str(v, 1), w.s[i].task, wp_undo_field_name(w.s[i].field),
                  s ? "differs from the reference's" : "is empty");
    }
    want_free(&w);
}

/* After an action that ran out of memory and did make its edit: every pair that the action changed
   in the reference is empty or as the reference has it (the slot of a write that failed to be noted
   is emptied, D-M4-5, never the old one), every other pair as it was before.  `strict`: memory ran
   out in SQLite, so in step 6 (which counts as WRITTEN for the slots) or after it, never in a note:
   every pair the reference has is set. */
static void check_slots_stands(const vec_file *v, long k, const run *r, const wp_undo_slots *pre,
                               bool strict)
{
    want w;
    want_parse(v, vec_str(v, 17), &w);
    const wp_undo_slots *u = &r->undo;
    size_t total = w.n + pre->count + u->count;
    for (size_t i = 0; i < total; i++) {
        wp_id task;
        wp_undo_field field;
        if (i < w.n) {
            task = id_of(w.s[i].task);
            field = w.s[i].field;
        } else {
            const wp_undo_slot *x =
                (const wp_undo_slot *)(i < w.n + pre->count ? pre->slots.data : u->slots.data);
            x += i < w.n + pre->count ? i - w.n : i - w.n - pre->count;
            task = x->task;
            field = x->field;
        }
        const want_slot *want_s = want_find(&w, &task, field);
        const wp_undo_slot *was = wp_undo_find(pre, &task, field);
        const wp_undo_slot *now = wp_undo_find(u, &task, field);
        bool unchanged = (want_s == NULL && was == NULL) ||
                         (want_s != NULL && was != NULL && slot_matches(was, want_s));
        bool ok;
        if (unchanged)
            ok = (now == NULL && was == NULL) || (now && was && slot_same_bytes(now, was));
        else if (strict)
            ok = (want_s == NULL && now == NULL) ||
                 (want_s != NULL && now && slot_matches(now, want_s));
        else
            ok = now == NULL || (want_s != NULL && slot_matches(now, want_s));
        vec_check(ok, v, "7.1",
                  "allocation %ld failing after the edit: the slot of %s %s is %s (%s)", k,
                  task.text, wp_undo_field_name(field), now ? "set" : "empty",
                  unchanged ? "it was not to change" : "it was to change");
    }
    want_free(&w);
}

/* The slots before the sweep's action; free with wp_undo_free. */
static void slots_copy(const run *r, wp_undo_slots *to)
{
    wp_undo_init(to, r->undo.day);
    if (wp_undo_copy(&r->undo, to) != WP_ERR_OK)
        vec_die("out of memory");
}

/* The same pairs and bytes as before: the action did not get to the edit. */
static void check_slots_kept(const vec_file *v, long k, const run *r, const wp_undo_slots *pre)
{
    const wp_undo_slots *u = &r->undo;
    bool same = u->count == pre->count;
    const wp_undo_slot *a = (const wp_undo_slot *)u->slots.data;
    const wp_undo_slot *b = (const wp_undo_slot *)pre->slots.data;
    for (size_t i = 0; same && i < u->count; i++)
        same = strcmp(a[i].task.text, b[i].task.text) == 0 && a[i].field == b[i].field &&
               slot_same_bytes(&a[i], &b[i]);
    vec_check(same, v, "7.1", "allocation %ld failing, no edit: the slots changed", k);
}
#endif

/* ---- The operations that come first (column 16) -------------------------------------------- */

static void run_pre(run *r, const vec_file *v)
{
    const char *pre = vec_str(v, 16);
    if (strcmp(pre, "-") == 0)
        return;
    char *copy = dup_text(pre);
    for (char *p = copy; p;) {
        char *next = strchr(p, '|');
        if (next)
            *next++ = '\0';
        if (strncmp(p, "act/", 4) == 0) {
            char *name = p + 4, *argtext = strchr(name, '/');
            if (!argtext)
                vec_die("%s:%ld: bad operation %s", v->path, v->number, p);
            *argtext++ = '\0';
            char *force = strchr(argtext, '/');
            if (!force)
                vec_die("%s:%ld: bad operation %s", v->path, v->number, p);
            *force++ = '\0';
            if (strcmp(force, "-") != 0) {
                size_t n;
                uint8_t *bytes = unhex(force, &n);
                wp_fake_force(&r->dev, bytes, n);
                free(bytes);
            }
            wp_arena_reset(r->arena);
            wp_act_result res = {false, NOT_SET};
            wp_err e = call_action(r, v, name, argtext, &res);
            /* Bytes the operation did not draw are not the next one's. */
            while (r->dev.forced_count > 0)
                free(r->dev.forced[--r->dev.forced_count].data);
            app_rearm(&r->a);
            if (e != WP_ERR_OK || r->a.store.exit != WP_OK)
                vec_die("%s:%ld: the first operation %s gave error %d", v->path, v->number, name,
                        (int)e);
        } else if (strncmp(p, "deliver/", 8) == 0) {
            wp_fake_folder *d = wp_fake_folder_find(&r->dev, ROOT);
            const wp_fake_file *f = wp_fake_file_find(d, OTHER_LOG);
            size_t have = f && f->exists ? f->len : 0, n;
            uint8_t *line = unhex(p + 8, &n);
            uint8_t *all = malloc(have + n + 1);
            if (!all)
                vec_die("out of memory");
            if (have)
                memcpy(all, f->data, have);
            memcpy(all + have, line, n);
            wp_fake_deliver(d, OTHER_LOG, all, have + n);
            free(all);
            free(line);
        } else if (strncmp(p, "clock/", 6) == 0) {
            r->dev.now_ms = strtoll(p + 6, NULL, 10);
#ifdef WP_HAS_UNDO_SLOTS
            /* 7.4 as the core does it before anything is shown (ui.c). */
            wp_undo_expire(&r->undo, local_today(r));
            wp_undo_expire_old(&r->undo, wp_hlc_now(r->dev.now_ms));
#endif
        } else if (strcmp(p, "pass") == 0) {
            wp_err e = wp_store_folder_changed(&r->a.store);
            if (e == WP_ERR_OK)
                e = wp_store_after_action(&r->a.store);
            app_rearm(&r->a);
            if (e != WP_ERR_OK || r->a.store.exit != WP_OK)
                vec_die("%s:%ld: the read pass gave error %d", v->path, v->number, (int)e);
        } else {
            vec_die("%s:%ld: unknown first operation %s", v->path, v->number, p);
        }
        p = next;
    }
    free(copy);
}

#ifndef WP_HAS_UNDO_SLOTS
/* Rows that need the slots of WO-4.05 (until then nothing of them is run). */
static bool row_needs_slots(const vec_file *v)
{
    const char *name = vec_str(v, 1);
    return strcmp(vec_str(v, 16), "-") != 0 || strcmp(name, "move") == 0 ||
           strcmp(name, "undo") == 0;
}
#endif

static void arm_fault(bool in_sqlite, long k)
{
    if (in_sqlite)
        sq_fail_after(k);
    else
        wp_buf_fail_after(k);
}

/* A fresh device with the row's first operations done and its fault set. */
static void sweep_start(run *r, const vec_file *v, bool in_sqlite, size_t *before
#ifdef WP_HAS_UNDO_SLOTS
                        ,
                        wp_undo_slots *pre_slots
#endif
)
{
    run_start(r, v);
    run_pre(r, v);
    run_arm(r, v);
    *before = own_len(r);
#ifdef WP_HAS_UNDO_SLOTS
    slots_copy(r, pre_slots);
#endif
    if (in_sqlite) {
        /* The snapshot is read before the count starts: what runs out of memory is what comes
           after it, ending with step 6. */
        wp_err e = wp_items_get(&r->items, &r->a.store);
        if (e != WP_ERR_OK)
            vec_die("%s:%ld: the snapshot of the sweep: %d", v->path, v->number, (int)e);
    }
}

/* Every allocation failing in turn on fresh devices: the action either did nothing before the edit,
   or made it, never half.  `in_sqlite`: SQLite's allocations in turn, not the core's. */
static void sweep_row(const vec_file *v, bool in_sqlite)
{
    static run r;
    size_t before;
    unsigned long draws = 0;
#ifdef WP_HAS_UNDO_SLOTS
    wp_undo_slots pre_slots;
    sweep_start(&r, v, in_sqlite, &before, &pre_slots);
#else
    sweep_start(&r, v, in_sqlite, &before);
#endif
    bool done = false, grown_any = false;
    for (long k = 0; k < 600 && !done; k++) {
        if (r.force && r.dev.forced_count == 0)
            wp_fake_force(&r.dev, r.force, r.force_len);
        wp_arena_reset(r.arena);
        wp_act_result res = {false, NOT_SET};
        arm_fault(in_sqlite, k);
        wp_err e = call_action(&r, v, vec_str(v, 1), vec_str(v, 7), &res);
        arm_fault(in_sqlite, -1);
        vec_check(e == WP_ERR_OK || e == WP_ERR_NO_MEMORY, v, "1.12",
                  "%s allocation %ld failing: error %d", in_sqlite ? "SQLite" : "core", k, (int)e);
        bool grown = own_len(&r) != before;
        if (e == WP_ERR_OK) {
            check_result(v, "sweep", &r, &res, before, draws, false);
            check_state(v, "sweep", &r);
#ifdef WP_HAS_UNDO_SLOTS
            check_slots(v, "sweep", &r);
#endif
            done = true;
        } else if (!grown) {
            vec_check(!res.edited || res.outcome == NOT_SET, v, "1.12",
                      "allocation %ld failing: an edit was reported that was not made", k);
#ifdef WP_HAS_UNDO_SLOTS
            check_slots_kept(v, k, &r, &pre_slots);
#endif
        } else {
            /* The edit stands (waypoint.h, WP_NO_MEMORY): the one line.  D-M3-5: the result says
               it was edited, WRITTEN, wherever memory ran out after the line reached the log,
               step 6 included (the line is then not applied: the next read pass does). */
            char *tail = own_tail_hex(&r, before);
            vec_check(strcmp(tail, vec_str(v, 10)) == 0, v, "1.12",
                      "allocation %ld failing: the own log holds %s, want %s", k, tail,
                      vec_str(v, 10));
            free(tail);
            vec_check(
                res.edited && res.outcome == WP_EDITS_WRITTEN, v, "1.12",
                "%s allocation %ld failing after the edit: result %d %d, want edited, written",
                in_sqlite ? "SQLite" : "core", k, (int)res.edited, (int)res.outcome);
            grown_any = true;
#ifdef WP_HAS_UNDO_SLOTS
            check_slots_stands(v, k, &r, &pre_slots, in_sqlite);
#endif
        }
        if (!done && (grown || in_sqlite)) {
            /* The device has the edit, or SQLite was left in the middle of something: the next
               allocation is tried on a fresh one. */
            run_end(&r);
#ifdef WP_HAS_UNDO_SLOTS
            wp_undo_free(&pre_slots);
            sweep_start(&r, v, in_sqlite, &before, &pre_slots);
#else
            if (!in_sqlite) {
                done = true; /* as before WO-4.05: one failure after the edit is enough */
                break;
            }
            sweep_start(&r, v, in_sqlite, &before);
#endif
        }
    }
    vec_check(done || (!in_sqlite && grown_any), v, "1.12",
              "%s still fails with 600 allocations allowed", vec_str(v, 1));
    arm_fault(in_sqlite, -1);
#ifdef WP_HAS_UNDO_SLOTS
    wp_undo_free(&pre_slots);
#endif
    run_end(&r);
}

static void run_row(const vec_file *v, long number)
{
    static run r;
#ifndef WP_HAS_UNDO_SLOTS
    if (row_needs_slots(v))
        return;
#endif
    run_start(&r, v);
    run_pre(&r, v);
    run_arm(&r, v);
    if (r.force)
        wp_fake_force(&r.dev, r.force, r.force_len);
    size_t before = own_len(&r);
    unsigned long draws = r.dev.calls[WP_FAKE_CALL_BYTES];
    wp_act_result res = {false, NOT_SET};
    wp_arena_reset(r.arena);
    wp_err e = call_action(&r, v, vec_str(v, 1), vec_str(v, 7), &res);
    app_rearm(&r.a);
    vec_check(e == WP_ERR_OK, v, "1.12", "%s gave error %d", vec_str(v, 1), (int)e);
    if (e == WP_ERR_OK) {
        check_result(v, "run", &r, &res, before, draws, true);
        check_state(v, "run", &r);
#ifdef WP_HAS_UNDO_SLOTS
        check_slots(v, "run", &r);
#endif
    }
    run_end(&r);

    /* Every allocation failing in turn, one row in four (one in two of the rows with operations
       first), and only for a row that makes no fault; and SQLite's allocations in turn, where the
       slots are (one row in twenty: with SQLite's lookaside off every row has some 400 allocations). */
    if (strcmp(vec_str(v, 5), "-") != 0 || e != WP_ERR_OK)
        return;
    bool pre = strcmp(vec_str(v, 16), "-") != 0;
    if (number % (pre ? 2 : 4) == 0)
        sweep_row(v, false);
#ifdef WP_HAS_UNDO_SLOTS
    if (number % 20 == 0)
        sweep_row(v, true);
#endif
}

/* ---- Direct checks ---------------------------------------------------------------------------- */

static const char *T1 = "t0000000000000001";
static const char *S1 = "s0000000000000001";
static const char *S2 = "s0000000000000002";

/* A valid line (1.3) of writes: [item, field, JSON value] triples. */
static size_t make_line(uint8_t *out, size_t cap, int64_t l, const char *writes)
{
    char json[2048];
    int n =
        snprintf(json, sizeof json,
                 "{\"l\":%" PRId64 ",\"c\":1,\"d\":\"00000000000000bb\",\"w\":[%s]}", l, writes);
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
    snprintf(r->path, sizeof r->path, "%s/actions_test%s-d%ld.sqlite", cache_dir, cache_tag,
             cache_serial++);
    wp_fake_init(&r->dev, r->path, 1);
    r->dev.now_ms = strtoll(now, NULL, 10);
    wp_fake_put(&r->dev, WP_KEY_INSTALL_ID, (const uint8_t *)INSTALL, 16);
    wp_fake_folder *d = wp_fake_mkdir(&r->dev, ROOT);
    uint8_t buf[4096];
    size_t len = 0;
    char w[1024];
    snprintf(w, sizeof w,
             "[\"%s\",\"title\",\"Task\"],[\"%s\",\"place\",{\"day\":\"2026-12-08\",\"part\":1,"
             "\"start\":null,\"at\":5}]",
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
#ifdef WP_HAS_UNDO_SLOTS
    wp_undo_init(&r->undo, local_today(r));
#endif
}

/* 1.9: wp_items_get returns WP_ERR_CACHE (the entries are gone from the open cache): the action
   made no edit, the cache is rebuilt from the logs as after an edit, and nothing is left due. */
static void test_read_error(void)
{
    static const char *names[] = {"put_on_day",    "set_start",   "create_step", "move_step",
                                  "change_budget", "create_task", "start_timer", "move_to_next_day",
                                  "save_typed",    "set_title",   "set_icon",    "set_priority",
                                  "tick_step_of",  "set_repeat"};
    for (size_t k = 0; k < sizeof names / sizeof *names; k++) {
        static run r;
        direct_start(&r, "1800000000000");
        wp_items_init(&r.items);
        char *msg = NULL;
        if (sqlite3_exec(wp_cache_db(r.a.store.cache), "DROP TABLE entries", NULL, NULL, &msg) !=
            SQLITE_OK)
            vec_die("cannot drop the entries: %s", msg ? msg : "?");
        size_t before = own_len(&r);
        wp_act a = mk_act(&r);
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
        else if (k == 4)
            e = wp_actions_change_budget(&a, 2, 60, &res);
        else if (k == 5) /* 3.2: the read is the snapshot's, for the U of the title's key */
            e = wp_actions_create_task(&a, (const uint8_t *)"new", 3, (wp_date){2026, 12, 9}, -1, 0,
                                       &res);
        else if (k == 6)
            e = wp_actions_start_timer(&a, &t, &res);
        else if (k == 7)
            e = wp_actions_move_to_next_day(&a, &t, (wp_date){2026, 12, 9}, &res);
        else if (k == 8) /* 6.6 */
            e = wp_actions_save_typed(&a, &t, 25, &res);
        else if (k == 9)
            e = wp_actions_set_title(&a, &t, (const uint8_t *)"new", 3, &res);
        else if (k == 10)
            e = wp_actions_set_icon(&a, &t, 1, &res);
        else if (k == 11)
            e = wp_actions_set_priority(&a, &t, 2, &res);
        else if (k == 12) /* 2.7: whether T1 is an occurrence is read first */
            e = wp_actions_tick_step_of(&a, &t, &s, true, &res);
        else
            e = wp_actions_set_repeat(&a, &t, WP_REPEAT_DAY, &res);
        vec_check(e == WP_ERR_OK && !res.edited, NULL, "1.9", "%s with a cache read error: %d %d",
                  names[k], (int)e, (int)res.edited);
        vec_check(own_len(&r) == before, NULL, "1.9", "%s with a cache read error wrote", names[k]);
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
    wp_act a = mk_act(&r);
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

/* 3.13: Set the repeat does nothing for a task the snapshot lacks, for Never on a task that does
   not repeat, or for a task of the To-do list (the shell shows no control for them). */
static void test_repeat_nothing(void)
{
    static run r;
    direct_start(&r, "1800000000000");
    char w[256];
    uint8_t line[512];
    snprintf(w, sizeof w, "[\"t00000000000000f3\",\"title\",\"Listed\"]");
    size_t n = make_line(line, sizeof line, 12, w);
    bool valid = false;
    wp_edit edit;
    wp_arena_reset(r.arena);
    if (wp_line_parse(line, n, r.arena, &valid, &edit) != WP_ERR_OK || !valid ||
        wp_cache_begin(r.a.store.cache) != WP_ERR_OK ||
        wp_entries_apply(r.a.store.cache, &edit) != WP_ERR_OK ||
        wp_cache_commit(r.a.store.cache) != WP_ERR_OK)
        vec_die("cannot apply the line of a To-do task");
    wp_act a = mk_act(&r);
    const wp_id missing = id_of("t00000000000dead0"), t = id_of(T1),
                listed = id_of("t00000000000000f3");
    const size_t before = own_len(&r);
    wp_act_result res = {true, WP_EDITS_WRITTEN};
    wp_err e = wp_actions_set_repeat(&a, &missing, WP_REPEAT_DAY, &res);
    vec_check(e == WP_ERR_OK && !res.edited, NULL, "3.13", "Set the repeat of a missing task");
    res = (wp_act_result){true, WP_EDITS_WRITTEN};
    e = wp_actions_set_repeat(&a, &t, WP_REPEAT_NEVER, &res);
    vec_check(e == WP_ERR_OK && !res.edited, NULL, "3.13", "Never on a task that does not repeat");
    res = (wp_act_result){true, WP_EDITS_WRITTEN};
    e = wp_actions_set_repeat(&a, &listed, WP_REPEAT_DAY, &res);
    vec_check(e == WP_ERR_OK && !res.edited, NULL, "3.13", "Set the repeat of a To-do task");
    vec_check(own_len(&r) == before, NULL, "3.13", "Set the repeat that does nothing wrote");
    /* 2.7: an item whose `occ` names it as an occurrence of a task that is no series (a line from
       elsewhere) is no occurrence the actions write as one: a step's tick goes to the step. */
    wp_id occ;
    wp_repeat_occ_id(&listed, (wp_date){2026, 12, 8}, &occ);
    snprintf(w, sizeof w,
             "[\"%s\",\"occ\",{\"task\":\"t00000000000000f3\",\"day\":\"2026-12-08\"}]", occ.text);
    n = make_line(line, sizeof line, 13, w);
    wp_arena_reset(r.arena);
    if (wp_line_parse(line, n, r.arena, &valid, &edit) != WP_ERR_OK || !valid ||
        wp_cache_begin(r.a.store.cache) != WP_ERR_OK ||
        wp_entries_apply(r.a.store.cache, &edit) != WP_ERR_OK ||
        wp_cache_commit(r.a.store.cache) != WP_ERR_OK)
        vec_die("cannot apply the line of an occurrence");
    const wp_id s1 = id_of(S1);
    res = (wp_act_result){false, WP_EDITS_WRITTEN};
    e = wp_actions_tick_step_of(&a, &occ, &s1, true, &res);
    vec_check(e == WP_ERR_OK && res.edited && own_len(&r) > before, NULL, "2.7",
              "a step's tick on an occurrence of no series");
    run_end(&r);
}

#ifdef WP_HAS_UNDO_SLOTS
/* ---- Direct checks of the failure paths ------------------------------------------------------ */

static const char *T2 = "t0000000000000002";
static const char *T3 = "t0000000000000003";
static const char *T4 = "t0000000000000004";
static const char *T5 = "t0000000000000005";
static const char *S3 = "s0000000000000003";
#define NOW_TUE "1796731200000" /* 2026-12-08 12:00 UTC, a Tuesday */

/* A device whose Tuesday 2026-12-08 is over budget (T1, T2 of 30 minutes, budget 40), the To-do
   list holding T3 and T4 (priority 2, hand positions 1 and 0) and T5 (priority 1), T1 having three
   steps. Today is that Tuesday. */
static void rich_start_with(run *r, const char *extra)
{
    memset(r, 0, sizeof *r);
    snprintf(r->path, sizeof r->path, "%s/actions_test%s-r%ld.sqlite", cache_dir, cache_tag,
             cache_serial++);
    wp_fake_init(&r->dev, r->path, 1);
    r->dev.now_ms = strtoll(NOW_TUE, NULL, 10);
    wp_fake_put(&r->dev, WP_KEY_INSTALL_ID, (const uint8_t *)INSTALL, 16);
    wp_fake_folder *d = wp_fake_mkdir(&r->dev, ROOT);
    uint8_t buf[8192];
    size_t len = 0;
    char w[3072];
    snprintf(w, sizeof w,
             "[\"settings\",\"budget\",[480,40,480,480,480,480,480]],"
             "[\"%s\",\"title\",\"One\"],[\"%s\",\"len\",30],"
             "[\"%s\",\"place\",{\"day\":\"2026-12-08\",\"part\":1,\"start\":null,\"at\":5}],"
             "[\"%s\",\"title\",\"Two\"],[\"%s\",\"len\",30],"
             "[\"%s\",\"place\",{\"day\":\"2026-12-08\",\"part\":1,\"start\":null,\"at\":6}],"
             "[\"%s\",\"title\",\"Three\"],[\"%s\",\"prio\",2],[\"%s\",\"pos\",1],"
             "[\"%s\",\"title\",\"Four\"],[\"%s\",\"prio\",2],"
             "[\"%s\",\"title\",\"Five\"],[\"%s\",\"prio\",1]",
             T1, T1, T1, T2, T2, T2, T3, T3, T3, T4, T4, T5, T5);
    len += make_line(buf + len, sizeof buf - len, 10, w);
    snprintf(w, sizeof w,
             "[\"%s\",\"task\",\"%s\"],[\"%s\",\"title\",\"a\"],[\"%s\",\"pos\",1],"
             "[\"%s\",\"task\",\"%s\"],[\"%s\",\"title\",\"b\"],[\"%s\",\"pos\",2],"
             "[\"%s\",\"task\",\"%s\"],[\"%s\",\"title\",\"c\"],[\"%s\",\"pos\",3]",
             S1, T1, S1, S1, S2, T1, S2, S2, S3, T1, S3, S3);
    len += make_line(buf + len, sizeof buf - len, 11, w);
    if (extra)
        len += make_line(buf + len, sizeof buf - len, 12, extra);
    wp_fake_deliver(d, OTHER_LOG, buf, len);
    r->a.device = &r->dev;
    r->a.store.faults.good = BIG;
    r->a.good0 = BIG;
    app_set_faults(&r->a, 0, 0);
    if (wp_store_open(&r->a.store, wp_fake_host(&r->dev)) != WP_ERR_OK || r->a.store.exit != WP_OK)
        vec_die("rich start failed");
    r->a.alive = true;
    app_rearm(&r->a);
    if (wp_arena_new(&r->arena) != WP_ERR_OK)
        vec_die("out of memory");
    wp_items_init(&r->items);
    r->open = true;
    wp_undo_init(&r->undo, local_today(r));
    if (wp_items_get(&r->items, &r->a.store) != WP_ERR_OK)
        vec_die("the snapshot of the rich start");
}

static void rich_start(run *r)
{
    rich_start_with(r, NULL);
}

typedef wp_err (*thunk)(const wp_act *a, wp_act_result *res);

static wp_err th_set_length(const wp_act *a, wp_act_result *res)
{
    wp_id t = id_of(T3);
    return wp_actions_set_length(a, &t, 45, res);
}

static wp_err th_create_todo(const wp_act *a, wp_act_result *res)
{
    return wp_actions_create_task(a, (const uint8_t *)"A new task", 10, (wp_date){2026, 12, 8}, -1,
                                  3, res);
}

static wp_err th_create_day(const wp_act *a, wp_act_result *res)
{
    return wp_actions_create_task(a, (const uint8_t *)"A new task", 10, (wp_date){2026, 12, 8}, 2,
                                  0, res);
}

static wp_err th_suggestion(const wp_act *a, wp_act_result *res)
{
    wp_id id;
    return wp_actions_add_suggestion(a, (const uint8_t *)"Suggested", 9, "task", 25, &id, res);
}

static wp_err th_delete_tasks(const wp_act *a, wp_act_result *res)
{
    wp_id t[3] = {id_of(T3), id_of(T4), id_of(T5)};
    return wp_actions_delete_tasks(a, t, 3, res);
}

static wp_err th_put_todo_end(const wp_act *a, wp_act_result *res)
{
    wp_id t = id_of(T1);
    wp_actions_target to = {false, {0, 0, 0}, 0};
    return wp_actions_put(a, &t, &to, true, NULL, res);
}

static wp_err th_put_day_before(const wp_act *a, wp_act_result *res)
{
    wp_id t = id_of(T3), before = id_of(T2);
    wp_actions_target to = {true, {2026, 12, 8}, 1};
    return wp_actions_put(a, &t, &to, true, &before, res);
}

static wp_err th_put_todo_before(const wp_act *a, wp_act_result *res)
{
    wp_id t = id_of(T5), before = id_of(T3);
    wp_actions_target to = {false, {0, 0, 0}, 0};
    return wp_actions_put(a, &t, &to, true, &before, res);
}

static wp_err th_create_step(const wp_act *a, wp_act_result *res)
{
    wp_id t = id_of(T1);
    return wp_actions_create_step(a, &t, (const uint8_t *)"a step", 6, res);
}

static wp_err th_move_step(const wp_act *a, wp_act_result *res)
{
    wp_id s = id_of(S3), before = id_of(S1);
    return wp_actions_move_step(a, &s, &before, res);
}

static wp_err th_move_next(const wp_act *a, wp_act_result *res)
{
    wp_id t = id_of(T1);
    return wp_actions_move_to_next_day(a, &t, (wp_date){2026, 12, 8}, res);
}

/* Each action with the arena of the action holding only `room` bytes (the first block of the arena
   is nearly full), and the failing allocation in turn: every allocation of the actions that comes
   from the arena, the buffers of their values, and the lists they ask for, runs out of memory
   alone; the action then did nothing, or its edit stands as the own log holds it (1.12). */
static void sweep_arena_rooms(void)
{
    static const struct {
        const char *name;
        thunk call;
        long rooms;
    } cases[] = {
        {"set_length", th_set_length, 400},
        {"create_task (To-do)", th_create_todo, 600},
        {"create_task (day)", th_create_day, 600},
        {"add_suggestion", th_suggestion, 600},
        {"delete_tasks", th_delete_tasks, 600},
        {"put at the end of the To-do list", th_put_todo_end, 1500},
        {"put before a card of a day", th_put_day_before, 1500},
        {"put before a card of the To-do list", th_put_todo_before, 1500},
        {"create_step", th_create_step, 800},
        {"move_step", th_move_step, 800},
        {"move_to_next_day", th_move_next, 1500},
    };
    for (size_t c = 0; c < sizeof cases / sizeof cases[0]; c++) {
        static run r;
        rich_start(&r);
        size_t before = own_len(&r);
        long edits = 0, fails = 0;
        for (long room = 0; room <= cases[c].rooms; room += 8) {
            for (long k = 0; k < 14; k++) {
                wp_arena_free(r.arena); /* a new one: reset keeps its later blocks, with room */
                if (wp_arena_new(&r.arena) != WP_ERR_OK)
                    vec_die("out of memory");
                if (wp_arena_alloc(r.arena, (size_t)(65536 - room)) == NULL)
                    vec_die("out of memory");
                uint8_t id8[8] = {1, 2, 3, 4, 5, 6, 7, (uint8_t)k};
                wp_fake_force(&r.dev, id8, 8);
                wp_act a = mk_act(&r);
                wp_act_result res = {false, NOT_SET};
                wp_buf_fail_after(k);
                wp_err e = cases[c].call(&a, &res);
                wp_buf_fail_after(-1);
                const bool grown = own_len(&r) != before;
                vec_check(e == WP_ERR_OK || e == WP_ERR_NO_MEMORY, NULL, "1.12",
                          "%s, room %ld, allocation %ld failing: error %d", cases[c].name, room, k,
                          (int)e);
                if (e == WP_ERR_NO_MEMORY) {
                    fails++;
                    vec_check(grown ? res.edited : !res.edited || res.outcome == NOT_SET, NULL,
                              "1.12",
                              "%s, room %ld, allocation %ld failing: edited %d, log grown %d",
                              cases[c].name, room, k, (int)res.edited, (int)grown);
                }
                if (grown) { /* the edit stands: the next try is on a fresh device */
                    edits++;
                    run_end(&r);
                    rich_start(&r);
                    before = own_len(&r);
                }
                if (e == WP_ERR_OK)
                    break;
            }
        }
        vec_check(fails > 20, NULL, "1.12", "%s: only %ld failing runs", cases[c].name, fails);
        (void)edits;
        run_end(&r);
    }
}
/* The buffers of the values: a title of every length from 1 to 100 bytes puts the end of the 64 byte
   buffer at each of the writes of the value (the created time, the title, the priority, the step's
   task, title and position), and the failing allocation runs over the first dozen. */
static void sweep_value_buffers(void)
{
    for (int which = 0; which < 3; which++) {
        long fails = 0;
        for (int l = 1; l <= 100; l++) {
            char text[128];
            memset(text, 'x', sizeof text);
            for (long k = 0; k < 12; k++) {
                static run r;
                rich_start(&r);
                size_t before = own_len(&r);
                uint8_t id8[8] = {1, 2, 3, 4, 5, 6, 7, 8};
                wp_fake_force(&r.dev, id8, 8);
                wp_act a = mk_act(&r);
                wp_act_result res = {false, NOT_SET};
                wp_id t = id_of(T1), sg;
                wp_buf_fail_after(k);
                wp_err e;
                if (which == 0)
                    e = wp_actions_create_task(&a, (const uint8_t *)text, (size_t)l,
                                               (wp_date){2026, 12, 8}, -1, 3, &res);
                else if (which == 1)
                    e = wp_actions_add_suggestion(&a, (const uint8_t *)text, (size_t)l, "task", 25,
                                                  &sg, &res);
                else
                    e = wp_actions_create_step(&a, &t, (const uint8_t *)text, (size_t)l, &res);
                wp_buf_fail_after(-1);
                const bool grown = own_len(&r) != before;
                vec_check(e == WP_ERR_OK || e == WP_ERR_NO_MEMORY, NULL, "1.12",
                          "value buffers %d, title of %d, allocation %ld failing: error %d", which,
                          l, k, (int)e);
                if (e == WP_ERR_NO_MEMORY) {
                    fails++;
                    vec_check(grown ? res.edited : !res.edited || res.outcome == NOT_SET, NULL,
                              "1.12", "value buffers %d, title of %d, allocation %ld failing",
                              which, l, k);
                }
                run_end(&r);
                if (e == WP_ERR_OK)
                    break;
            }
        }
        vec_check(fails > 100, NULL, "1.12", "value buffers %d: only %ld failing runs", which,
                  fails);
    }
}

/* delete_tasks of no task does nothing (3.5). */
static void test_delete_none(void)
{
    static run r;
    rich_start(&r);
    wp_act a = mk_act(&r);
    wp_act_result res = {true, WP_EDITS_WRITTEN};
    size_t before = own_len(&r);
    wp_id none = id_of(T1);
    wp_err e = wp_actions_delete_tasks(&a, &none, 0, &res);
    vec_check(e == WP_ERR_OK && !res.edited && own_len(&r) == before, NULL, "3.5",
              "delete_tasks of none: %d, edited %d", (int)e, (int)res.edited);
    run_end(&r);
}

static void raw_value(run *r, const char *item, const char *field, const char *value_hex)
{
    char hi[64], hf[64], sql[512];
    size_t n = 0;
    for (const char *p = item; *p; p++)
        n += (size_t)snprintf(hi + n, sizeof hi - n, "%02x", (unsigned)(uint8_t)*p);
    n = 0;
    for (const char *p = field; *p; p++)
        n += (size_t)snprintf(hf + n, sizeof hf - n, "%02x", (unsigned)(uint8_t)*p);
    snprintf(sql, sizeof sql,
             "INSERT OR REPLACE INTO entries VALUES(X'%s', X'%s', 1, 1, '0123456789abcdef', X'%s')",
             hi, hf, value_hex);
    char *msg = NULL;
    if (sqlite3_exec(wp_cache_db(r->a.store.cache), sql, NULL, NULL, &msg) != SQLITE_OK)
        vec_die("cannot store a raw value: %s", msg ? msg : "?");
}

/* 1.9 at the reads an action makes after its snapshot: a stored value that is not JSON text when
   the old value of a field is read (7.1), and the cache entries gone when the run of this install
   is read (5.6) or an Undo is checked (7.2): no edit, the cache rebuilt from the logs. */
static void test_cache_errors(void)
{
    static run r;
    for (int which = 0; which < 3; which++) {
        rich_start(&r);
        wp_act a = mk_act(&r);
        wp_id t3 = id_of(T3);
        wp_act_result res = {true, WP_EDITS_WRITTEN};
        wp_err e;
        size_t before;
        if (which == 0) {
            raw_value(&r, T3, "len", "7b");
            before = own_len(&r);
            e = wp_actions_set_length(&a, &t3, 45, &res);
        } else if (which == 1) {
            char *msg = NULL;
            before = own_len(&r);
            if (sqlite3_exec(wp_cache_db(r.a.store.cache), "DROP TABLE entries", NULL, NULL,
                             &msg) != SQLITE_OK)
                vec_die("cannot drop the entries: %s", msg ? msg : "?");
            wp_id t1 = id_of(T1);
            e = wp_actions_move_to_next_day(&a, &t1, (wp_date){2026, 12, 8}, &res);
        } else {
            wp_act_result first = {false, NOT_SET};
            vec_check(wp_actions_set_length(&a, &t3, 45, &first) == WP_ERR_OK && first.edited, NULL,
                      "7.1", "setup: a length with a slot");
            before = own_len(&r);
            char *msg = NULL;
            if (sqlite3_exec(wp_cache_db(r.a.store.cache), "DROP TABLE entries", NULL, NULL,
                             &msg) != SQLITE_OK)
                vec_die("cannot drop the entries: %s", msg ? msg : "?");
            e = wp_actions_undo(&a, &t3, WP_UNDO_LENGTH, &res);
        }
        vec_check(e == WP_ERR_OK && !res.edited && own_len(&r) == before, NULL, "1.9",
                  "cache error %d: error %d, edited %d", which, (int)e, (int)res.edited);
        vec_check(r.a.store.exit == WP_OK && r.a.store.cache != NULL &&
                      r.a.store.due == WP_DUE_NONE,
                  NULL, "1.9", "cache error %d: the cache was not rebuilt (exit %d, due %d)", which,
                  (int)r.a.store.exit, (int)r.a.store.due);
        run_end(&r);
    }
}

/* One run of test_lost_stamp: a length set to 45 (a slot), then to 60 with SQLite's allocation
   number `k1` failing and the `k2`-th statement preparation after it denied (k2 < 0: none). */
typedef struct lost_run {
    wp_err e;
    bool grown, fired, slot, edited, cache_ok, len60;
} lost_run;

static lost_run lost_once(long k1, long k2)
{
    static run r;
    rich_start(&r);
    wp_act a = mk_act(&r);
    wp_id t3 = id_of(T3);
    wp_act_result first = {false, NOT_SET};
    vec_check(wp_actions_set_length(&a, &t3, 45, &first) == WP_ERR_OK && first.edited &&
                  wp_undo_find(&r.undo, &t3, WP_UNDO_LENGTH) != NULL,
              NULL, "7.1", "setup: a length with a slot");
    const size_t before = own_len(&r);
    sqlite3 *db = wp_cache_db(r.a.store.cache);
    const uint64_t serial = r.a.store.cache_serial;
    wp_act_result res = {false, NOT_SET};
    sq_fail_after(k1);
    if (k2 >= 0)
        sqh_arm(db, SQH_DENY, k2);
    lost_run out = {.e = wp_actions_set_length(&a, &t3, 60, &res)};
    sq_fail_after(-1);
    out.fired = k2 >= 0 && sqh_fired();
    if (r.a.store.cache_serial == serial) /* else the cache was made again: db is closed */
        sqh_unarm(db);
    out.grown = own_len(&r) > before;
    out.edited = res.edited && res.outcome == WP_EDITS_WRITTEN;
    out.slot = wp_undo_find(&r.undo, &t3, WP_UNDO_LENGTH) != NULL;
    out.cache_ok =
        r.a.store.exit == WP_OK && r.a.store.cache != NULL && r.a.store.due == WP_DUE_NONE;
    /* the next read of the cache: what the catch-up of 1.12 step 2 made of the line */
    wp_items_free(&r.items);
    wp_items_init(&r.items);
    size_t t = SIZE_MAX;
    if (out.cache_ok && wp_items_get(&r.items, &r.a.store) == WP_ERR_OK)
        t = wp_items_task(&r.items, (const uint8_t *)t3.text, 17);
    out.len60 = t != SIZE_MAX && r.items.tasks[t].len == 60;
    run_end(&r);
    return out;
}

/* 1.12 step 6 ran out of memory after the line was in the log, and the stamp is then read back
   from the cache (7.1): when that read fails too the stamp is not known, so no slot may stand for
   the field and the line stays; the catch-up (1.12 step 2) brings the cache to len 60. */
static void test_lost_stamp(void)
{
    long lost = 0, kept = 0;
    for (long k1 = 0; k1 < 800; k1++) {
        lost_run once = lost_once(k1, -1);
        if (once.e != WP_ERR_NO_MEMORY || !once.grown)
            continue;
        vec_check(once.edited && once.slot && once.cache_ok && once.len60, NULL, "1.12",
                  "allocation %ld failing in step 6: edited %d, slot %d, caught up %d, len 60 %d",
                  k1, (int)once.edited, (int)once.slot, (int)once.cache_ok, (int)once.len60);
        kept++;
        for (long k2 = 0; k2 < 400; k2++) {
            lost_run run2 = lost_once(k1, k2);
            if (!run2.fired)
                break;
            if (run2.e != WP_ERR_NO_MEMORY || !run2.grown || run2.slot)
                continue;
            vec_check(run2.edited && run2.cache_ok && run2.len60, NULL, "1.12",
                      "failures %ld, %ld: edited %d, caught up %d, len 60 %d", k1, k2,
                      (int)run2.edited, (int)run2.cache_ok, (int)run2.len60);
            lost++;
        }
        if (lost > 0)
            break; /* the first allocation that reaches the second failure is enough */
    }
    vec_check(kept > 0 && lost > 0, NULL, "7.1",
              "no run kept the slot (%ld), none lost the stamp (%ld)", kept, lost);
}

/* After 1.9's rebuild ran out of memory there is no cache (store.c): an Undo or an edit then makes
   it again (wp_store_ensure_cache); when that runs out of memory too the action did nothing and
   says so; with the core given up (exit) it does nothing at all. */
static void test_no_cache(void)
{
    for (int which = 0; which < 4; which++) {
        long fails = 0;
        for (long k = 0; k < 400; k++) {
            static run r;
            rich_start(&r);
            wp_act a = mk_act(&r);
            wp_id t3 = id_of(T3);
            wp_act_result first = {false, NOT_SET};
            if (which != 3)
                vec_check(wp_actions_set_length(&a, &t3, 45, &first) == WP_ERR_OK && first.edited,
                          NULL, "7.1", "setup: a length with a slot");
            size_t before = own_len(&r);
            wp_cache_close(r.a.store.cache);
            r.a.store.cache = NULL;
            r.a.store.cache_serial++;
            if (which >= 2)
                r.a.store.exit = WP_EXIT_NO_LOCAL_DATA;
            wp_act_result res = {true, WP_EDITS_WRITTEN};
            if (k % 2)
                sq_fail_after(k / 2);
            else
                wp_buf_fail_after(k / 2);
            wp_err e = which % 2 == 0 ? wp_actions_undo(&a, &t3, WP_UNDO_LENGTH, &res)
                                      : wp_actions_set_length(&a, &t3, 60, &res);
            wp_buf_fail_after(-1);
            sq_fail_after(-1);
            vec_check(e == WP_ERR_OK || e == WP_ERR_NO_MEMORY, NULL, "1.12",
                      "no cache %d, failure %ld: error %d", which, k, (int)e);
            if (which == 2)
                vec_check(e == WP_ERR_OK && !res.edited && own_len(&r) == before, NULL, "1.9",
                          "undo after the exit: error %d, edited %d", (int)e, (int)res.edited);
            else if (which == 3 && e == WP_ERR_OK)
                vec_check(res.outcome == WP_EDITS_DISABLED && own_len(&r) == before, NULL, "1.9",
                          "an edit after the exit: outcome %d", (int)res.outcome);
            else if (e == WP_ERR_NO_MEMORY && own_len(&r) == before)
                fails++;
            r.a.store.exit = WP_OK; /* run_end closes the store the way it was opened */
            run_end(&r);
        }
        if (which < 2)
            vec_check(fails > 0, NULL, "1.12", "no cache %d: no failing run", which);
    }
}

/* ---- The timer, directly (section 6) ----------------------------------------------------- */

#define MIN INT64_C(60000)

typedef struct timer_now {
    bool running;
    char task[64];
    size_t task_len;
    int64_t start;
} timer_now;

/* This install's run as the cache holds it (2.4). */
static timer_now timer_of(run *r)
{
    timer_now t;
    memset(&t, 0, sizeof t);
    const uint8_t *task = NULL;
    if (wp_ownrun_get(&r->a.store, r->arena, &t.running, &task, &t.task_len, &t.start) != WP_ERR_OK)
        vec_die("cannot read the run");
    if (t.running && t.task_len < sizeof t.task)
        memcpy(t.task, task, t.task_len);
    return t;
}

static bool timer_on(run *r, const char *task, int64_t start)
{
    timer_now t = timer_of(r);
    return t.running && t.task_len == strlen(task) && memcmp(t.task, task, t.task_len) == 0 &&
           t.start == start;
}

/* How often `text` is in the own log from `from` on. */
static int tail_count(const run *r, size_t from, const char *text)
{
    const wp_fake_file *f = own_file(r);
    const size_t n = strlen(text);
    int count = 0;
    for (size_t i = from; f && f->exists && i + n <= f->len; i++)
        count += memcmp(f->data + i, text, n) == 0;
    return count;
}

/* The segment write of 6.2 as 1.12 step 4 writes it. */
static int tail_segs(const run *r, size_t from, const char *task, int64_t start, int64_t end)
{
    char text[256];
    snprintf(text, sizeof text,
             "\"seg\",{\"task\":\"%s\",\"by\":\"" INSTALL "\",\"start\":%" PRId64
             ",\"end\":%" PRId64 "}]",
             task, start, end);
    return tail_count(r, from, text);
}

#define RUN_NULL "[\"r" INSTALL "\",\"run\",null]"

static void timer_begin(run *r, const char *task)
{
    wp_act a = mk_act(r);
    wp_id t = id_of(task);
    wp_act_result res = {false, NOT_SET};
    if (wp_actions_start_timer(&a, &t, &res) != WP_ERR_OK || !res.edited ||
        !timer_on(r, task, a.now))
        vec_die("cannot start the timer on %s", task);
}

/* 6.5 "Save": only a value m with 0 <= m <= the elapsed minutes at that moment ends the timer, at
   run.start + m minutes; without a timer nothing is done. */
static void test_timer_save_minutes(void)
{
    static run r;
    const int64_t t0 = strtoll(NOW_TUE, NULL, 10);
    rich_start(&r);
    wp_act a = mk_act(&r);
    wp_act_result res = {true, WP_EDITS_WRITTEN};
    size_t before = own_len(&r);
    wp_err e = wp_actions_save_minutes(&a, 0, &res);
    vec_check(e == WP_ERR_OK && !res.edited && own_len(&r) == before && !timer_of(&r).running, NULL,
              "6.5", "save with no timer: error %d, edited %d", (int)e, (int)res.edited);

    timer_begin(&r, T1);
    r.dev.now_ms = t0 + 10 * MIN + 59999; /* 10 elapsed minutes */
    a = mk_act(&r);
    before = own_len(&r);
    static const int64_t refused[] = {
        -1, 11, 12, -1000000, 1000000, INT64_MIN, INT64_MAX, -INT64_MAX, INT64_C(153722867280912)};
    for (size_t i = 0; i < sizeof refused / sizeof refused[0]; i++) {
        res = (wp_act_result){true, WP_EDITS_WRITTEN};
        e = wp_actions_save_minutes(&a, refused[i], &res);
        vec_check(e == WP_ERR_OK && !res.edited && own_len(&r) == before && timer_on(&r, T1, t0),
                  NULL, "6.5", "save of %lld at 10 elapsed minutes: error %d, edited %d",
                  (long long)refused[i], (int)e, (int)res.edited);
    }
    res = (wp_act_result){false, NOT_SET};
    e = wp_actions_save_minutes(&a, 10, &res);
    vec_check(e == WP_ERR_OK && res.edited && res.outcome == WP_EDITS_WRITTEN &&
                  !timer_of(&r).running && tail_segs(&r, before, T1, t0, t0 + 10 * MIN) == 1 &&
                  tail_count(&r, before, "\"seg\"") == 1 && tail_count(&r, before, RUN_NULL) == 1,
              NULL, "6.5", "save of 10 at 10 elapsed minutes: error %d, edited %d, %d segments",
              (int)e, (int)res.edited, tail_count(&r, before, "\"seg\""));
    run_end(&r);

    /* m = 0: e = run.start, so no segment (6.2), and the run is null */
    rich_start(&r);
    timer_begin(&r, T1);
    r.dev.now_ms = t0 + 3 * MIN;
    a = mk_act(&r);
    before = own_len(&r);
    res = (wp_act_result){false, NOT_SET};
    e = wp_actions_save_minutes(&a, 0, &res);
    vec_check(e == WP_ERR_OK && res.edited && !timer_of(&r).running &&
                  tail_count(&r, before, "\"seg\"") == 0 && tail_count(&r, before, RUN_NULL) == 1,
              NULL, "6.5", "save of 0: error %d, edited %d, %d segments", (int)e, (int)res.edited,
              tail_count(&r, before, "\"seg\""));
    run_end(&r);

    /* 1.9: the run cannot be read: no edit, the cache rebuilt from the logs, the timer still on */
    rich_start(&r);
    timer_begin(&r, T1);
    r.dev.now_ms = t0 + 3 * MIN;
    a = mk_act(&r);
    before = own_len(&r);
    char *msg = NULL;
    if (sqlite3_exec(wp_cache_db(r.a.store.cache), "DROP TABLE entries", NULL, NULL, &msg) !=
        SQLITE_OK)
        vec_die("cannot drop the entries: %s", msg ? msg : "?");
    res = (wp_act_result){true, WP_EDITS_WRITTEN};
    e = wp_actions_save_minutes(&a, 2, &res);
    vec_check(e == WP_ERR_OK && !res.edited && own_len(&r) == before && r.a.store.exit == WP_OK &&
                  r.a.store.cache != NULL && r.a.store.due == WP_DUE_NONE && timer_on(&r, T1, t0),
              NULL, "1.9", "save with a cache that cannot be read: error %d, edited %d, exit %d",
              (int)e, (int)res.edited, (int)r.a.store.exit);
    run_end(&r);

    /* every allocation failing in turn: nothing, or the edit as the own log holds it */
    long fails = 0;
    bool reached_end = false;
    for (long k = 0; k < 200 && !reached_end; k++) {
        rich_start(&r);
        timer_begin(&r, T1);
        r.dev.now_ms = t0 + 3 * MIN;
        a = mk_act(&r);
        before = own_len(&r);
        res = (wp_act_result){false, NOT_SET};
        wp_buf_fail_after(k);
        e = wp_actions_save_minutes(&a, 2, &res);
        wp_buf_fail_after(-1);
        const bool grown = own_len(&r) != before;
        vec_check(e == WP_ERR_OK || e == WP_ERR_NO_MEMORY, NULL, "1.12",
                  "save, allocation %ld failing: error %d", k, (int)e);
        if (e == WP_ERR_NO_MEMORY) {
            fails++;
            vec_check(grown ? res.edited && tail_segs(&r, before, T1, t0, t0 + 2 * MIN) == 1
                            : !res.edited || res.outcome == NOT_SET,
                      NULL, "1.12", "save, allocation %ld failing: edited %d, log grown %d", k,
                      (int)res.edited, (int)grown);
        } else {
            reached_end = true;
            vec_check(res.edited && tail_segs(&r, before, T1, t0, t0 + 2 * MIN) == 1 &&
                          !timer_of(&r).running,
                      NULL, "6.5", "save after %ld failing allocations", k);
        }
        run_end(&r);
    }
    vec_check(reached_end && fails > 3, NULL, "1.12", "save: %ld failing runs", fails);
}

/* 3.5 with several tasks (3.11 "Take it back"): the timer rule ends the timer on one of them in the
   same edit: after the task's write, the segment, then run = null.  A timer on another task,
   or on a string that is no task id (2.4, D-M5-8), is left alone. */
static void test_timer_delete_tasks(void)
{
    static run r;
    const int64_t t0 = strtoll(NOW_TUE, NULL, 10);
    for (int which = 0; which < 4; which++) {
        char extra[256];
        /* a run of this install on a string of 1 byte, and on one of 17 bytes that is no id */
        snprintf(extra, sizeof extra,
                 "[\"r" INSTALL "\",\"run\",{\"task\":\"%s\",\"start\":%" PRId64 "}]",
                 which == 2 ? "x" : "t000000000000000x", t0 - MIN);
        rich_start_with(&r, which >= 2 ? extra : NULL);
        if (which < 2)
            timer_begin(&r, which == 1 ? T1 : T4);
        r.dev.now_ms = t0 + 5 * MIN;
        wp_act a = mk_act(&r);
        const size_t before = own_len(&r);
        wp_id three[3] = {id_of(T3), id_of(T4), id_of(T5)};
        wp_act_result res = {false, NOT_SET};
        wp_err e = wp_actions_delete_tasks(&a, three, 3, &res);
        vec_check(e == WP_ERR_OK && res.edited && res.outcome == WP_EDITS_WRITTEN &&
                      tail_count(&r, before, "\"deleted\",true]") == 3,
                  NULL, "3.5", "delete_tasks %d: error %d, edited %d", which, (int)e,
                  (int)res.edited);
        if (which == 0) {
            char order[256];
            snprintf(order, sizeof order, "[\"%s\",\"deleted\",true],[\"g", T4);
            vec_check(!timer_of(&r).running && tail_segs(&r, before, T4, t0, t0 + 5 * MIN) == 1 &&
                          tail_count(&r, before, "\"seg\"") == 1 &&
                          tail_count(&r, before, RUN_NULL) == 1 &&
                          tail_count(&r, before, order) == 1 &&
                          tail_count(&r, before, "}]," RUN_NULL) == 1,
                      NULL, "3.5", "delete_tasks %d with the timer on one: %d segments, %d run",
                      which, tail_count(&r, before, "\"seg\""), tail_count(&r, before, RUN_NULL));
        } else {
            vec_check(timer_of(&r).running && tail_count(&r, before, "\"seg\"") == 0 &&
                          tail_count(&r, before, "\"run\"") == 0,
                      NULL, "3.5", "delete_tasks %d ended a timer that is on none of the tasks",
                      which);
        }
        run_end(&r);
    }
}

/* 6.1 with this install's run on a string that is no task (2.4, D-M5-8): a start on a task ends
   it in the same edit (its segment, no run = null) and the new run starts now. */
static void test_timer_start_over_a_string(void)
{
    static run r;
    const int64_t t0 = strtoll(NOW_TUE, NULL, 10);
    static const char *const names[] = {"x", "t000000000000000x", ""};
    for (size_t i = 0; i < sizeof names / sizeof names[0]; i++) {
        char extra[256];
        snprintf(extra, sizeof extra,
                 "[\"r" INSTALL "\",\"run\",{\"task\":\"%s\",\"start\":%" PRId64 "}]", names[i],
                 t0 - MIN);
        rich_start_with(&r, extra);
        vec_check(timer_on(&r, names[i], t0 - MIN), NULL, "2.4", "setup: a run on \"%s\"",
                  names[i]);
        r.dev.now_ms = t0 + 5 * MIN;
        wp_act a = mk_act(&r);
        const size_t before = own_len(&r);
        wp_id t1 = id_of(T1);
        wp_act_result res = {false, NOT_SET};
        wp_err e = wp_actions_start_timer(&a, &t1, &res);
        vec_check(e == WP_ERR_OK && res.edited && timer_on(&r, T1, t0 + 5 * MIN) &&
                      tail_segs(&r, before, names[i], t0 - MIN, t0 + 5 * MIN) == 1 &&
                      tail_count(&r, before, "\"seg\"") == 1 &&
                      tail_count(&r, before, "\"run\"") == 1 &&
                      tail_count(&r, before, RUN_NULL) == 0,
                  NULL, "6.1", "a start over a run on \"%s\": error %d, edited %d, %d segments",
                  names[i], (int)e, (int)res.edited, tail_count(&r, before, "\"seg\""));
        run_end(&r);
    }
}

/* A device whose install has a timer on T1 since `t0` and another install a run with a greater
   stamp that started 2 minutes later: rule 3 of 6.3 holds at the next pass. */
static void rule3_start(run *r, int64_t t0)
{
    char extra[512];
    snprintf(extra, sizeof extra,
             "[\"r" INSTALL "\",\"run\",{\"task\":\"%s\",\"start\":%" PRId64 "}]", T1, t0);
    rich_start_with(r, extra);
    wp_fake_folder *d = wp_fake_folder_find(&r->dev, ROOT);
    uint8_t line[1024];
    snprintf(extra, sizeof extra,
             "[\"r00000000000000cc\",\"run\",{\"task\":\"%s\",\"start\":%" PRId64 "}]", T2,
             t0 + 2 * MIN);
    size_t len = make_line(line, sizeof line, 13, extra);
    wp_fake_deliver(d, "00000000000000cc.log", line, len);
    r->dev.now_ms = t0 + 5 * MIN;
    if (wp_store_read_pass(&r->a.store) != WP_ERR_OK || r->a.store.exit != WP_OK ||
        !timer_on(r, T1, t0))
        vec_die("the pass of the rule 3 start");
}

/* 6.3 rule 3 as the last step of a pass, and what fails in it: out of memory and a cache that
   cannot be read are returned with no edit made (the caller applies 1.9); else the timer ended at
   the other run's start. */
static void test_timer_rule3_errors(void)
{
    static run r;
    const int64_t t0 = strtoll(NOW_TUE, NULL, 10);
    for (int kind = 0; kind < 2; kind++) {
        long fails = 0, ends = 0;
        for (long k = 0; k < 20000; k++) {
            rule3_start(&r, t0);
            wp_act a = mk_act(&r);
            const size_t before = own_len(&r);
            sqlite3 *db = wp_cache_db(r.a.store.cache);
            const uint64_t serial = r.a.store.cache_serial;
            wp_act_result res = {false, NOT_SET};
            /* A whole load of the snapshot: a patch that fails is followed by one (items.h), which
               would meet the failure's one shot. */
            r.items.loaded = false;
            if (kind == 0)
                wp_buf_fail_after(k);
            else
                sqh_arm(db, SQH_INTERRUPT, k);
            wp_err e = wp_actions_after_read_pass(&a, &res);
            wp_buf_fail_after(-1);
            const bool fired = kind == 1 && sqh_fired();
            if (kind == 1 && r.a.store.cache_serial == serial)
                sqh_unarm(db);
            const bool grown = own_len(&r) != before;
            vec_check(e == WP_ERR_OK || e == (kind == 0 ? WP_ERR_NO_MEMORY : WP_ERR_CACHE), NULL,
                      "6.3", "rule 3, failure %d.%ld: error %d", kind, k, (int)e);
            if (e != WP_ERR_OK && !grown) {
                fails++;
                vec_check(!res.edited, NULL, "6.3", "rule 3, failure %d.%ld: no edit, but edited",
                          kind, k);
            }
            if (grown) {
                ends++;
                vec_check(tail_segs(&r, before, T1, t0, t0 + 2 * MIN) == 1 &&
                              tail_count(&r, before, RUN_NULL) == 1,
                          NULL, "6.3",
                          "rule 3, failure %d.%ld: the edit is not the end at the "
                          "other run's start",
                          kind, k);
            }
            const bool done = grown || (kind == 0 ? e == WP_ERR_OK : !fired);
            run_end(&r);
            if (done)
                break;
        }
        vec_check(fails > 2 && ends == 1, NULL, "6.3",
                  "rule 3, failures of kind %d: %ld runs failed, %ld ended the timer", kind, fails,
                  ends);
    }
}

/* With no cache (1.9's rebuild ran out of memory) "stop" and "Save" make it again first (a start
   reads the snapshot, so its caller has made it); when that
   runs out of memory the action did nothing; with the core given up (exit) no timer runs and
   nothing is written. */
static void test_timer_no_cache(void)
{
    const int64_t t0 = strtoll(NOW_TUE, NULL, 10);
    for (int which = 0; which < 4; which++) {
        long fails = 0, ends = 0;
        for (long k = 0; k < 400; k++) {
            static run r;
            rich_start(&r);
            timer_begin(&r, T1);
            r.dev.now_ms = t0 + 5 * MIN;
            wp_act a = mk_act(&r);
            const size_t before = own_len(&r);
            wp_cache_close(r.a.store.cache);
            r.a.store.cache = NULL;
            r.a.store.cache_serial++;
            if (which >= 2)
                r.a.store.exit = WP_EXIT_NO_LOCAL_DATA;
            wp_act_result res = {false, NOT_SET};
            if (k % 2)
                sq_fail_after(k / 2);
            else
                wp_buf_fail_after(k / 2);
            wp_err e = which % 2 == 0 ? wp_actions_stop_timer(&a, &res)
                                      : wp_actions_save_minutes(&a, 4, &res);
            wp_buf_fail_after(-1);
            sq_fail_after(-1);
            const bool grown = own_len(&r) != before;
            vec_check(e == WP_ERR_OK || e == WP_ERR_NO_MEMORY, NULL, "1.12",
                      "timer with no cache %d, failure %ld: error %d", which, k, (int)e);
            if (which >= 2)
                vec_check(e == WP_ERR_OK && !grown && r.a.store.cache == NULL &&
                              (!res.edited || res.outcome == WP_EDITS_DISABLED),
                          NULL, "1.9", "timer action %d after the exit: error %d, edited %d", which,
                          (int)e, (int)res.edited);
            else if (e == WP_ERR_NO_MEMORY && !grown)
                fails++;
            else if (e == WP_ERR_OK && grown) {
                ends++;
                const int64_t end = which == 1 ? t0 + 4 * MIN : t0 + 5 * MIN;
                vec_check(res.edited && tail_segs(&r, before, T1, t0, end) == 1, NULL, "6.2",
                          "timer with no cache %d, failure %ld: the segment", which, k);
            }
            r.a.store.exit = WP_OK; /* run_end closes the store the way it was opened */
            run_end(&r);
        }
        if (which < 2)
            vec_check(fails > 0 && ends > 0, NULL, "1.12",
                      "timer with no cache %d: %ld failing runs, %ld ends", which, fails, ends);
    }
}

/* 3.2, 8.2, 8.3: a task created with a title whose key has a "usually" gets its length U, also
   with every allocation failing in turn: nothing, or the whole edit.  Three done tasks of the
   title (30, 30 and 31 minutes measured, 8.2), titles of 40 to 50 bytes, so that some write of
   the length is the one that needs more room for the values (1.12 step 4). */
static void test_create_usual_memory(void)
{
    static run r;
    const int64_t t0 = strtoll(NOW_TUE, NULL, 10);
    long fails = 0;
    for (int l = 40; l <= 50; l++) {
        char title[64];
        memset(title, 'Y', (size_t)l);
        title[l] = '\0';
        char extra[3072];
        size_t n = 0;
        static const int took[3] = {30, 30, 31};
        for (int i = 0; i < 3; i++) {
            const int64_t start = t0 - (int64_t)(10 - 2 * i) * 60 * MIN;
            n += (size_t)snprintf(
                extra + n, sizeof extra - n,
                "%s[\"t00000000000000e%d\",\"title\",\"%s\"],[\"t00000000000000e%d\",\"done\","
                "%" PRId64 "],[\"g00000000000000e%d\",\"seg\",{\"task\":\"t00000000000000e%d\","
                "\"by\":\"" OTHER_ID "\",\"start\":%" PRId64 ",\"end\":%" PRId64 "}]",
                i ? "," : "", i, title, i, start + took[i] * MIN, i, i, start,
                start + took[i] * MIN);
        }
        bool reached_end = false;
        for (long k = 0; k < 200 && !reached_end; k++) {
            rich_start_with(&r, extra);
            wp_act a = mk_act(&r);
            const size_t before = own_len(&r);
            wp_act_result res = {false, NOT_SET};
            wp_buf_fail_after(k);
            wp_err e = wp_actions_create_task(&a, (const uint8_t *)title, (size_t)l,
                                              (wp_date){2026, 12, 8}, -1, 0, &res);
            wp_buf_fail_after(-1);
            const bool grown = own_len(&r) != before;
            vec_check(e == WP_ERR_OK || e == WP_ERR_NO_MEMORY, NULL, "1.12",
                      "create with a usual, title of %d, allocation %ld failing: error %d", l, k,
                      (int)e);
            if (e == WP_ERR_NO_MEMORY && !grown)
                fails++;
            if (e == WP_ERR_OK) {
                reached_end = true;
                vec_check(res.edited && tail_count(&r, before, "\"len\",30]") == 1, NULL, "3.2",
                          "create with a usual, title of %d: the length U is not written", l);
            }
            run_end(&r);
        }
        vec_check(reached_end, NULL, "1.12", "create with a usual, title of %d: still failing", l);
    }
    vec_check(fails > 11, NULL, "1.12", "create with a usual: only %ld failing runs", fails);
}
#endif

int main(int argc, char **argv)
{
    sq_install();
    sqlite3_config(SQLITE_CONFIG_LOOKASIDE, 0,
                   0); /* small allocations go to the hooked allocator too */
    /* Five parts in ctest (CMakeLists.txt): the direct cases, and the rows in four (under the
       sanitizers all of it took 12 minutes in one process). */
    argc = vec_parts(argc, argv);
    if (vec_part > 0)
        snprintf(cache_tag, sizeof cache_tag, "-p%ld", vec_part);
    cache_dir = argc > 2 ? argv[2] : argv[1];
    vec_file v;
    vec_open(&v, vec_path(argc, argv, "actions.tsv"));
    long rows = 0;
    while (vec_next(&v)) {
        if (strcmp(vec_str(&v, 0), "act") != 0)
            vec_die("%s:%ld: unknown row kind %s", v.path, v.number, vec_str(&v, 0));
        if (vec_mine(++rows))
            run_row(&v, rows);
    }
    if (vec_part > 0) {
        vec_check(rows > 800, NULL, "3.2", "%ld rows", rows);
        return vec_done("actions");
    }
    if (vec_nparts == 1)
        vec_check(rows > 800, NULL, "3.2", "%ld rows", rows);
    test_read_error();
    test_repeat_nothing();
    test_unknown_items();
#ifdef WP_HAS_UNDO_SLOTS
    sweep_arena_rooms();
    sweep_value_buffers();
    test_delete_none();
    test_cache_errors();
    test_no_cache();
    test_lost_stamp();
    test_timer_save_minutes();
    test_timer_delete_tasks();
    test_timer_start_over_a_string();
    test_timer_rule3_errors();
    test_timer_no_cache();
    test_create_usual_memory();
#endif
    return vec_done("actions");
}
