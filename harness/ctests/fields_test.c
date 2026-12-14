/* Checks of WO-3.09 (core/src/fields.h) against harness/vectors fields.tsv: the pure parts of 0.7
   on states the reference (fields.py on an Install) gives.  A `state` row sets the state the rows
   after it are asked in:
     state LINES UI DIRTY
   LINES the lines of the snapshot (hex joined by ';', "-" none), applied to a cache and read with
   wp_items_get as items_test.c does; UI "view,day,task" ("-": no task view); DIRTY the dirty
   fields "kind:item:index:contenthex" joined by ';' ("-" none), loaded into the slots of
   wp_fields.  A field is "kind:item:index" (kind title, length, step_title, budget, create_task,
   create_todo, create_step, minutes_spent; item "-" for all zero).  Rows:
     entered KIND TEXT WANT              wp_fields_entered (0.3, then the filter of 0.7)
     state LINES UI DIRTY                also: wp_fields_dirty, _existing_dirty, _clean, _copy
     plain FIELD WANT                    wp_fields_plain of a field named with unused item or index
     shown FIELD 0|1                     wp_fields_shown (question false)
     content FIELD HEX                   wp_fields_content
     equal A B 0|1                       wp_fields_equal
     is_input FIELD CONTENT BEFORE 0|1   wp_fields_is_input (BEFORE "~": none)
     input FIELD CONTENT BEFORE DIRTY    wp_fields_input: the dirty fields after
     discard task_view|gone|all DIRTY    the discards
   Then direct checks (the field of 6.5, the kinds, MEM-7) and every allocation failing in turn:
   wp_fields_copy, wp_fields_input and the functions that append leave the fields as they were. */
// covers: 0.3, 0.7
#include <inttypes.h>

#include "buf.h"
#include "cache.h"
#include "entries.h"
#include "fields.h"
#include "items.h"
#include "line.h"
#include "store.h"
#include "vec.h"

#define ID "0123456789abcdef"

static const char *kind_name[] = {"title",       "length",      "step_title",  "budget",
                                  "create_task", "create_todo", "create_step", "minutes_spent",
                                  "add_title",   "add_length",  "add_step",    "typed_minutes"};

static char *dup_text(const char *s)
{
    char *c = malloc(strlen(s) + 1);
    if (!c)
        vec_die("out of memory");
    strcpy(c, s);
    return c;
}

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

static void hex_of(const uint8_t *data, size_t len, char *out)
{
    if (len == 0) {
        strcpy(out, "-");
        return;
    }
    for (size_t i = 0; i < len; i++)
        snprintf(out + 2 * i, 3, "%02x", data[i]);
}

static bool buf_is(const wp_buf *b, const char *hex)
{
    size_t len;
    uint8_t *want = unhex(hex, &len);
    bool same = b->len == len && (len == 0 || memcmp(b->data, want, len) == 0);
    free(want);
    return same;
}

/* ---- Fields as text ----------------------------------------------------------------- */

static wp_field parse_field(const char *text)
{
    char *copy = dup_text(text);
    char *kind = copy, *item = strchr(copy, ':');
    if (!item)
        vec_die("bad field %s", text);
    *item++ = '\0';
    char *index = strchr(item, ':');
    if (!index)
        vec_die("bad field %s", text);
    *index++ = '\0';
    wp_field f;
    memset(&f, 0, sizeof f);
    bool found = false;
    for (int k = 0; k < 12; k++)
        if (strcmp(kind, kind_name[k]) == 0) {
            f.kind = (wp_field_kind)k;
            found = true;
        }
    if (!found)
        vec_die("bad field kind %s", kind);
    if (strcmp(item, "-") != 0) {
        if (strlen(item) != 17)
            vec_die("bad field item %s", item);
        memcpy(f.item.text, item, 18);
    }
    f.index = atoi(index);
    free(copy);
    return f;
}

/* The field as the tsv writes it, in `out` (at least 64 bytes). */
static void field_text(const wp_field *f, char *out)
{
    snprintf(out, 64, "%s:%s:%d", kind_name[f->kind], f->item.text[0] ? f->item.text : "-",
             f->index);
}

/* ---- The state ----------------------------------------------------------------------- */

static const char *db_path;
static wp_arena *arena;

static void apply_hex(wp_cache *cache, const uint8_t *line, size_t len, const vec_file *v)
{
    wp_edit edit;
    bool valid = false;
    wp_arena_reset(arena);
    if (wp_line_parse(line, len, arena, &valid, &edit) != WP_ERR_OK || !valid)
        vec_die("%s:%ld: a line of the row is not valid", v->path, v->number);
    if (wp_cache_begin(cache) != WP_ERR_OK || wp_entries_apply(cache, &edit) != WP_ERR_OK ||
        wp_cache_commit(cache) != WP_ERR_OK)
        vec_die("%s:%ld: cannot apply a line", v->path, v->number);
}

typedef struct state {
    wp_store store;
    wp_cache *cache;
    wp_items items;
    wp_ui ui;
    char *lines; /* the lines the snapshot was made from */
    char *dirty; /* the dirty fields of the state */
} state;

static void state_free(state *s)
{
    free(s->dirty);
    s->dirty = NULL;
    if (!s->lines)
        return;
    wp_items_free(&s->items);
    wp_cache_close(s->cache);
    free(s->lines);
    s->lines = NULL;
}

static void state_load(state *s, const char *lines, const vec_file *v)
{
    if (s->lines && strcmp(s->lines, lines) == 0)
        return;
    state_free(s);
    remove(db_path);
    memset(&s->store, 0, sizeof s->store);
    if (wp_cache_create(db_path, ID, NULL, &s->cache) != WP_ERR_OK || !s->cache)
        vec_die("cannot make the cache at %s", db_path);
    s->store.cache = s->cache;
    s->store.cache_serial = 1;
    if (strcmp(lines, "-") != 0) {
        char *copy = dup_text(lines);
        for (char *p = copy; p;) {
            char *next = strchr(p, ';');
            if (next)
                *next++ = '\0';
            size_t len;
            uint8_t *line = unhex(p, &len);
            apply_hex(s->cache, line, len, v);
            free(line);
            p = next;
        }
        free(copy);
    }
    wp_items_init(&s->items);
    if (wp_items_get(&s->items, &s->store) != WP_ERR_OK)
        vec_die("%s:%ld: wp_items_get failed", v->path, v->number);
    s->lines = dup_text(lines);
}

static void set_ui(wp_ui *ui, const char *text)
{
    char *copy = dup_text(text);
    char *view = copy, *day = strchr(copy, ','), *task;
    if (!day)
        vec_die("bad ui %s", text);
    *day++ = '\0';
    task = strchr(day, ',');
    if (!task)
        vec_die("bad ui %s", text);
    *task++ = '\0';
    memset(ui, 0, sizeof *ui);
    ui->view = strcmp(view, "day") == 0    ? WP_VIEW_DAY
               : strcmp(view, "todo") == 0 ? WP_VIEW_TODO
                                           : WP_VIEW_SETTINGS;
    if (!wp_day_parse((const uint8_t *)day, strlen(day), &ui->day))
        vec_die("bad ui day %s", day);
    if (strcmp(task, "-") != 0) {
        ui->task_open = true;
        memcpy(ui->task.text, task, 18);
    }
    free(copy);
}

/* ---- The fields as text ---------------------------------------------------------------- */

static wp_fields_slot *slot_of(wp_fields *f, wp_field field)
{
    switch (field.kind) {
    case WP_FIELD_TITLE:
    case WP_FIELD_LENGTH:
    case WP_FIELD_STEP_TITLE:
    case WP_FIELD_BUDGET:
        return &f->existing;
    case WP_FIELD_CREATE_TASK:
        return &f->create_task[field.index];
    case WP_FIELD_CREATE_TODO:
        return &f->create_todo[field.index];
    case WP_FIELD_CREATE_STEP:
        return &f->create_step;
    case WP_FIELD_MINUTES_SPENT:
        return &f->minutes_spent;
    case WP_FIELD_ADD_TITLE:
        return &f->add_title;
    case WP_FIELD_ADD_LENGTH:
        return &f->add_length;
    case WP_FIELD_ADD_STEP:
        return &f->add_step;
    case WP_FIELD_TYPED_MINUTES:
        return &f->typed_minutes;
    }
    vec_die("bad field kind");
}

/* Load "kind:item:index:hex;..." into `f`, which is fresh, straight into its slots. */
static void fields_load(wp_fields *f, const char *text)
{
    wp_fields_init(f);
    if (strcmp(text, "-") == 0)
        return;
    char *copy = dup_text(text);
    for (char *p = copy; p;) {
        char *next = strchr(p, ';');
        if (next)
            *next++ = '\0';
        char *hex = strrchr(p, ':');
        if (!hex)
            vec_die("bad dirty field %s", p);
        *hex++ = '\0';
        wp_field field = parse_field(p);
        wp_fields_slot *slot = slot_of(f, field);
        if (slot->dirty)
            vec_die("two dirty fields in one slot: %s", p);
        size_t len;
        uint8_t *content = unhex(hex, &len);
        slot->dirty = true;
        slot->field = field;
        if (len && wp_buf_append(&slot->content, content, len) != WP_ERR_OK)
            vec_die("out of memory");
        free(content);
        p = next;
    }
    free(copy);
}

static int cmp_str(const void *a, const void *b)
{
    return strcmp(*(char *const *)a, *(char *const *)b);
}

/* The dirty fields as the tsv writes them (sorted, ';'); free() it. */
static char *dump(const wp_fields *f)
{
    enum { SLOTS = WP_DAYS_MAX * WP_PART_COUNT + WP_PRIO_COUNT + 7 };
    const wp_fields_slot *slots[SLOTS];
    size_t count = 0;
    slots[count++] = &f->existing;
    for (int i = 0; i < WP_DAYS_MAX * WP_PART_COUNT; i++)
        slots[count++] = &f->create_task[i];
    for (int i = 0; i < WP_PRIO_COUNT; i++)
        slots[count++] = &f->create_todo[i];
    slots[count++] = &f->create_step;
    slots[count++] = &f->minutes_spent;
    slots[count++] = &f->add_title;
    slots[count++] = &f->add_length;
    slots[count++] = &f->add_step;
    slots[count++] = &f->typed_minutes;
    char *rows[SLOTS];
    size_t n = 0, total = 2;
    for (size_t i = 0; i < count; i++) {
        if (!slots[i]->dirty)
            continue;
        size_t cap = 64 + 2 * slots[i]->content.len + 2;
        char *row = malloc(cap);
        if (!row)
            vec_die("out of memory");
        field_text(&slots[i]->field, row);
        size_t at = strlen(row);
        row[at++] = ':';
        hex_of(slots[i]->content.data, slots[i]->content.len, row + at);
        rows[n++] = row;
        total += strlen(row) + 1;
    }
    char *out = malloc(total);
    if (!out)
        vec_die("out of memory");
    out[0] = '\0';
    qsort(rows, n, sizeof rows[0], cmp_str);
    for (size_t i = 0; i < n; i++) {
        if (i)
            strcat(out, ";");
        strcat(out, rows[i]);
        free(rows[i]);
    }
    if (n == 0)
        strcpy(out, "-");
    return out;
}

static bool dump_is(const wp_fields *f, const char *want)
{
    char *got = dump(f);
    bool same = strcmp(got, want) == 0;
    free(got);
    return same;
}

/* Every dirty slot holds its field in the slot of its kind, and content only when dirty. */
static void check_slots(const vec_file *v, const wp_fields *f)
{
    vec_check(f->existing.dirty ? wp_fields_existing(f->existing.field.kind) : true, v, "0.7",
              "the existing slot holds a field that does not edit an existing value");
    for (int p = 0; p < 4; p++)
        vec_check(!f->create_task[p].dirty ||
                      (f->create_task[p].field.kind == WP_FIELD_CREATE_TASK &&
                       f->create_task[p].field.index == p),
                  v, "0.7", "create_task slot %d holds another field", p);
    for (int q = 0; q < WP_PRIO_COUNT; q++)
        vec_check(!f->create_todo[q].dirty ||
                      (f->create_todo[q].field.kind == WP_FIELD_CREATE_TODO &&
                       f->create_todo[q].field.index == q),
                  v, "0.7", "create_todo slot %d holds another field", q);
    vec_check(!f->create_step.dirty || f->create_step.field.kind == WP_FIELD_CREATE_STEP, v, "0.7",
              "the create_step slot holds another field");
    vec_check(!f->minutes_spent.dirty || f->minutes_spent.field.kind == WP_FIELD_MINUTES_SPENT, v,
              "0.7", "the minutes_spent slot holds another field");
}

/* ---- The rows -------------------------------------------------------------------------- */

static wp_field mk(wp_field_kind kind, const char *item, int index);

static bool number_kind(wp_field_kind k)
{
    return k == WP_FIELD_LENGTH || k == WP_FIELD_BUDGET || k == WP_FIELD_MINUTES_SPENT ||
           k == WP_FIELD_ADD_LENGTH || k == WP_FIELD_TYPED_MINUTES;
}

static wp_field_kind kind_of_name(const char *name, const vec_file *v)
{
    for (int k = 0; k < 12; k++)
        if (strcmp(name, kind_name[k]) == 0)
            return (wp_field_kind)k;
    vec_die("%s:%ld: bad kind %s", v->path, v->number, name);
}

#define SWEEP_MAX 600

/* wp_fields_dirty, wp_fields_existing_dirty and wp_fields_clean on the dirty fields of the row. */
static void check_dirty_queries(const vec_file *v, wp_fields *f, const char *want)
{
    wp_field in[8];
    char *entry[8];
    size_t n = 0;
    char *copy = dup_text(want);
    if (strcmp(want, "-") != 0)
        for (char *p = copy; p && n < 8;) {
            char *next = strchr(p, ';');
            if (next)
                *next++ = '\0';
            entry[n] = p;
            char *hex = strrchr(p, ':');
            char *name = dup_text(p);
            name[hex - p] = '\0';
            in[n++] = parse_field(name);
            free(name);
            p = next;
        }
    for (size_t i = 0; i < n; i++) {
        const wp_fields_slot *slot = wp_fields_dirty(f, in[i]);
        vec_check(slot != NULL && slot->dirty && wp_fields_equal(slot->field, in[i]), v, "0.7",
                  "wp_fields_dirty does not find %s", entry[i]);
        if (!slot)
            continue;
        char row[4096], text[64];
        field_text(&slot->field, text);
        size_t at = (size_t)snprintf(row, sizeof row, "%s:", text);
        if (at + 2 * slot->content.len + 2 < sizeof row)
            hex_of(slot->content.data, slot->content.len, row + at);
        vec_check(strcmp(row, entry[i]) == 0, v, "0.7", "the dirty field is %s, want %s", row,
                  entry[i]);
        /* Another field of the same kind is not it. */
        wp_field other[2];
        size_t m = 0;
        if (in[i].kind == WP_FIELD_BUDGET || in[i].kind == WP_FIELD_CREATE_TASK) {
            other[m] = in[i];
            other[m++].index = (in[i].index + 1) % (in[i].kind == WP_FIELD_BUDGET ? 7 : 4);
        }
        if (in[i].kind == WP_FIELD_STEP_TITLE) {
            other[m] = in[i];
            memcpy(other[m++].item.text, "s0000000000000fff", 18);
        }
        if (in[i].kind == WP_FIELD_TITLE || in[i].kind == WP_FIELD_LENGTH ||
            in[i].kind == WP_FIELD_CREATE_STEP) {
            other[m] = in[i];
            memcpy(other[m++].item.text, "t0000000000000fff", 18);
        }
        for (size_t k = 0; k < m; k++) {
            bool listed = false;
            for (size_t j = 0; j < n; j++)
                listed = listed || wp_fields_equal(in[j], other[k]);
            vec_check((wp_fields_dirty(f, other[k]) != NULL) == listed, v, "0.7",
                      "wp_fields_dirty of a neighbour of %s", entry[i]);
        }
    }
    for (int k = 0; k < 12; k++) {
        wp_field plain = mk((wp_field_kind)k, NULL, 0);
        bool listed = false;
        for (size_t j = 0; j < n; j++)
            listed = listed || wp_fields_equal(in[j], plain);
        vec_check((wp_fields_dirty(f, plain) != NULL) == listed, v, "0.7",
                  "wp_fields_dirty of the plain %s field", kind_name[k]);
    }
    wp_field e;
    memset(&e, 0xA5, sizeof e);
    bool has = wp_fields_existing_dirty(f, &e);
    vec_check(has == f->existing.dirty, v, "0.7", "wp_fields_existing_dirty says %d", (int)has);
    if (has)
        vec_check(wp_fields_equal(e, f->existing.field), v, "0.7",
                  "wp_fields_existing_dirty gave another field");
    /* Clean each dirty field: it is no longer dirty, and its buffer keeps its memory (MEM-7). */
    enum { ALL = WP_DAYS_MAX * WP_PART_COUNT + WP_PRIO_COUNT + 7 };
    wp_fields_slot *all[ALL];
    size_t count = 0;
    all[count++] = &f->existing;
    for (int i = 0; i < WP_DAYS_MAX * WP_PART_COUNT; i++)
        all[count++] = &f->create_task[i];
    for (int i = 0; i < WP_PRIO_COUNT; i++)
        all[count++] = &f->create_todo[i];
    all[count++] = &f->create_step;
    all[count++] = &f->minutes_spent;
    all[count++] = &f->add_title;
    all[count++] = &f->add_length;
    all[count++] = &f->add_step;
    all[count++] = &f->typed_minutes;
    for (size_t i = 0; i < count; i++) {
        if (!all[i]->dirty)
            continue;
        wp_field field = all[i]->field;
        size_t cap = all[i]->content.cap;
        wp_fields_clean(f, field);
        vec_check(!all[i]->dirty && wp_fields_dirty(f, field) == NULL, v, "0.7",
                  "a cleaned field is still dirty");
        vec_check(all[i]->content.cap == cap, v, "0.7", "a cleaned field gave up its buffer");
    }
    vec_check(dump_is(f, "-"), v, "0.7", "dirty fields left after wp_fields_clean");
    /* Cleaning a field that is not dirty changes nothing. */
    wp_fields_clean(f, mk(WP_FIELD_CREATE_TODO, NULL, 0));
    vec_check(dump_is(f, "-"), v, "0.7", "wp_fields_clean of a clean field");
    free(copy);
}

/* The copy: equal, and independent. */
static void check_copy(const vec_file *v, const wp_fields *f, const char *want)
{
    for (long k = 0; k <= SWEEP_MAX; k++) {
        if (k == SWEEP_MAX)
            vec_die("%s:%ld: wp_fields_copy still fails with allocation %ld failing", v->path,
                    v->number, k);
        wp_fields copy;
        memset(&copy, 0xA5, sizeof copy);
        wp_buf_fail_after(k);
        wp_err e = wp_fields_copy(&copy, f);
        wp_buf_fail_after(-1);
        if (e == WP_ERR_NO_MEMORY) {
            vec_check(dump_is(&copy, "-"), v, "0.7", "a failed copy is not initialised and empty");
            wp_fields_free(&copy);
            vec_check(dump_is(f, want), v, "0.7", "a failed copy changed the original");
            continue;
        }
        vec_check(e == WP_ERR_OK, v, "0.7", "wp_fields_copy gave %d", (int)e);
        vec_check(dump_is(&copy, want), v, "0.7", "the copy differs from the original");
        /* Independent: cleaning the original leaves the copy. */
        wp_fields mine;
        fields_load(&mine, want);
        wp_fields_discard_all(&mine);
        vec_check(dump_is(&copy, want), v, "0.7", "the copy changed with another fields");
        wp_fields_free(&mine);
        wp_fields_free(&copy);
        break;
    }
}

static void expect_shown(const vec_file *v, const state *s, wp_field field, bool want)
{
    vec_check(wp_fields_shown(field, &s->ui, &s->items, false, false) == want, v, "0.7",
              "shown(%s) is not %d", vec_str(v, 1), (int)want);
}

static wp_err content_of(wp_buf *out, const wp_fields *f, wp_field field, const state *s)
{
    return wp_fields_content(out, f, field, &s->ui, &s->items);
}

/* The functions that only append or read leave `f` as it was when memory runs out, and give the
   same result when it does not. */
static void sweep_content(const vec_file *v, const wp_fields *f, wp_field field, const state *s,
                          const char *want)
{
    for (long k = 0; k <= SWEEP_MAX; k++) {
        if (k == SWEEP_MAX)
            vec_die("%s:%ld: wp_fields_content still fails with allocation %ld failing", v->path,
                    v->number, k);
        wp_buf out;
        wp_buf_init(&out);
        char *before = dump(f);
        wp_buf_fail_after(k);
        wp_err e = content_of(&out, f, field, s);
        wp_buf_fail_after(-1);
        vec_check(dump_is(f, before), v, "0.7",
                  "wp_fields_content with allocation %ld failing changed the fields", k);
        free(before);
        if (e == WP_ERR_NO_MEMORY) {
            wp_buf_free(&out);
            continue;
        }
        vec_check(e == WP_ERR_OK && buf_is(&out, want), v, "0.7",
                  "content after the sweep differs");
        wp_buf_free(&out);
        break;
    }
}

static void run_row(const vec_file *v, state *s, long number)
{
    const char *kind = vec_str(v, 0);
    if (strcmp(kind, "entered") == 0) {
        wp_field_kind k = kind_of_name(vec_str(v, 1), v);
        size_t len;
        uint8_t *text = unhex(vec_str(v, 2), &len);
        wp_buf out;
        wp_buf_init(&out);
        wp_err e = wp_fields_entered(&out, k, text, len);
        vec_check(e == WP_ERR_OK && buf_is(&out, vec_str(v, 3)), v, "0.7",
                  "entered(%s) is not %s (error %d)", vec_str(v, 1), vec_str(v, 3), (int)e);
        wp_buf_free(&out);
        /* Out of memory: error or the same result. */
        for (long n = 0; n < 40; n++) {
            wp_buf_init(&out);
            wp_buf_fail_after(n);
            e = wp_fields_entered(&out, k, text, len);
            wp_buf_fail_after(-1);
            vec_check(e == WP_ERR_NO_MEMORY || (e == WP_ERR_OK && buf_is(&out, vec_str(v, 3))), v,
                      "0.7", "entered with allocation %ld failing", n);
            wp_buf_free(&out);
            if (e == WP_ERR_OK)
                break;
        }
        free(text);
        return;
    }
    const char *row = vec_str(v, 0);
    if (strcmp(row, "state") == 0) {
        state_load(s, vec_str(v, 1), v);
        set_ui(&s->ui, vec_str(v, 2));
        free(s->dirty);
        s->dirty = dup_text(vec_str(v, 3));
    }
    if (!s->dirty)
        vec_die("%s:%ld: a row before the first state", v->path, v->number);
    const char *dirty0 = s->dirty;
    wp_fields f;
    fields_load(&f, dirty0);
    check_slots(v, &f);
    if (strcmp(row, "state") == 0) {
        vec_check(dump_is(&f, dirty0), v, "0.7", "the state does not round trip");
        check_copy(v, &f, dirty0);
        check_dirty_queries(v, &f, dirty0);
    } else if (strcmp(row, "plain") == 0) {
        wp_field in = parse_field(vec_str(v, 1));
        wp_field got = wp_fields_plain(in, &s->ui);
        char text[64];
        field_text(&got, text);
        vec_check(strcmp(text, vec_str(v, 2)) == 0, v, "0.7", "plain(%s) is %s, want %s",
                  vec_str(v, 1), text, vec_str(v, 2));
    } else if (strcmp(row, "shown") == 0) {
        expect_shown(v, s, parse_field(vec_str(v, 1)), vec_int(v, 2) == 1);
    } else if (strcmp(row, "content") == 0) {
        wp_field field = parse_field(vec_str(v, 1));
        wp_buf out;
        wp_buf_init(&out);
        wp_err e = content_of(&out, &f, field, s);
        vec_check(e == WP_ERR_OK && buf_is(&out, vec_str(v, 2)), v, "0.7",
                  "content(%s) differs from %s (error %d)", vec_str(v, 1), vec_str(v, 2), (int)e);
        wp_buf_free(&out);
        if (number % 6 == 0)
            sweep_content(v, &f, field, s, vec_str(v, 2));
    } else if (strcmp(row, "equal") == 0) {
        bool got = wp_fields_equal(parse_field(vec_str(v, 1)), parse_field(vec_str(v, 2)));
        vec_check(got == (vec_int(v, 3) == 1), v, "0.7", "equal(%s, %s) is %d", vec_str(v, 1),
                  vec_str(v, 2), (int)got);
    } else if (strcmp(row, "is_input") == 0 || strcmp(row, "input") == 0) {
        wp_field field = parse_field(vec_str(v, 1));
        size_t len, before_len = 0;
        uint8_t *content = unhex(vec_str(v, 2), &len);
        bool has_before = strcmp(vec_str(v, 3), "~") != 0;
        uint8_t *before = has_before ? unhex(vec_str(v, 3), &before_len) : NULL;
        const uint8_t *cp = content ? content : (const uint8_t *)"";
        const uint8_t *bp = before ? before : (const uint8_t *)"";
        bool shown = wp_fields_shown(field, &s->ui, &s->items, false, false);
        if (strcmp(row, "is_input") == 0) {
            for (long k = 0; k <= SWEEP_MAX; k++) {
                if (k == SWEEP_MAX)
                    vec_die("%s:%ld: is_input still fails with allocation %ld failing", v->path,
                            v->number, k);
                bool input = !(vec_int(v, 4) == 1);
                wp_arena_reset(arena);
                wp_buf_fail_after(number % 5 == 0 ? k : -1);
                wp_err e = wp_fields_is_input(&f, field, cp, len, has_before, bp, before_len, shown,
                                              &s->ui, &s->items, arena, &input);
                wp_buf_fail_after(-1);
                if (e == WP_ERR_NO_MEMORY) {
                    vec_check(dump_is(&f, dirty0), v, "0.7", "is_input changed the fields");
                    continue;
                }
                vec_check(e == WP_ERR_OK && input == (vec_int(v, 4) == 1), v, "0.7",
                          "is_input(%s, %s) is %d, want %s", vec_str(v, 1), vec_str(v, 2),
                          (int)input, vec_str(v, 4));
                break;
            }
        } else {
            for (long k = 0; k <= SWEEP_MAX; k++) {
                if (k == SWEEP_MAX)
                    vec_die("%s:%ld: input still fails with allocation %ld failing", v->path,
                            v->number, k);
                wp_arena_reset(arena);
                wp_buf_fail_after(k);
                wp_err e = wp_fields_input(&f, field, cp, len, has_before, bp, before_len, &s->ui,
                                           &s->items, arena);
                wp_buf_fail_after(-1);
                if (e == WP_ERR_NO_MEMORY) {
                    vec_check(dump_is(&f, dirty0), v, "0.7",
                              "input with allocation %ld failing changed the fields", k);
                    continue;
                }
                vec_check(e == WP_ERR_OK, v, "0.7", "wp_fields_input gave %d", (int)e);
                vec_check(dump_is(&f, vec_str(v, 4)), v, "0.7",
                          "after input in %s the dirty fields are not %s", vec_str(v, 1),
                          vec_str(v, 4));
                check_slots(v, &f);
                break;
            }
        }
        free(content);
        free(before);
    } else if (strcmp(row, "discard") == 0) {
        const char *op = vec_str(v, 1);
        if (strcmp(op, "task_view") == 0)
            wp_fields_discard_task_view(&f);
        else if (strcmp(op, "gone") == 0)
            wp_fields_discard_gone(&f, &s->ui, &s->items, false, false);
        else
            wp_fields_discard_all(&f);
        vec_check(dump_is(&f, vec_str(v, 2)), v, "0.7", "after discard %s: %s, want %s", op,
                  "(dump)", vec_str(v, 2));
        check_slots(v, &f);
    } else {
        vec_die("%s:%ld: unknown row kind %s", v->path, v->number, row);
    }
    wp_fields_free(&f);
}

/* ---- Direct checks ----------------------------------------------------------------------- */

static wp_field mk(wp_field_kind kind, const char *item, int index)
{
    wp_field f;
    memset(&f, 0, sizeof f);
    f.kind = kind;
    if (item)
        memcpy(f.item.text, item, 18);
    f.index = index;
    return f;
}

static void make_dirty(wp_fields *f, wp_field field, const char *content)
{
    wp_fields_slot *slot = slot_of(f, field);
    slot->dirty = true;
    slot->field = field;
    wp_buf_clear(&slot->content);
    if (wp_buf_append(&slot->content, content, strlen(content)) != WP_ERR_OK)
        vec_die("out of memory");
}

static void test_kinds(void)
{
    static const bool existing[12] = {true,  true,  true,  true,  false, false,
                                      false, false, false, false, false, false};
    static const bool number[12] = {false, true, false, true, false, false,
                                    false, true, false, true, false, true};
    for (int k = 0; k < 12; k++) {
        vec_check(wp_fields_existing((wp_field_kind)k) == existing[k], NULL, "0.7",
                  "wp_fields_existing(%s)", kind_name[k]);
        vec_check(wp_fields_number((wp_field_kind)k) == number[k] &&
                      number_kind((wp_field_kind)k) == number[k],
                  NULL, "0.7", "wp_fields_number(%s)", kind_name[k]);
    }
    wp_fields f;
    memset(&f, 0xA5, sizeof f);
    wp_fields_init(&f);
    vec_check(dump_is(&f, "-") && wp_fields_dirty(&f, mk(WP_FIELD_CREATE_TODO, NULL, 0)) == NULL,
              NULL, "0.7", "a new wp_fields has a dirty field");
    wp_field e;
    vec_check(!wp_fields_existing_dirty(&f, &e), NULL, "0.7",
              "an empty wp_fields has an existing dirty field");
    wp_fields_free(&f);
}

/* 6.6, 0.7: the typed field is shown in the open task view of a task untimed today (`typed`)
   only, for the task view open now (its item all zero, or that task's id), and discarded when it
   stops being shown. */
static void test_typed(state *s, const vec_file *v)
{
    state_load(s, "-", v);
    set_ui(&s->ui, "day,2026-12-08,-");
    const wp_field m = mk(WP_FIELD_TYPED_MINUTES, NULL, 0);
    vec_check(!wp_fields_shown(m, &s->ui, &s->items, false, true), NULL, "6.6",
              "the typed field shown without a task view");
    set_ui(&s->ui, "day,2026-12-08,t0000000000000001");
    vec_check(wp_fields_shown(m, &s->ui, &s->items, false, true) &&
                  !wp_fields_shown(m, &s->ui, &s->items, true, false),
              NULL, "6.6", "the typed field not shown as `typed` says");
    vec_check(!wp_fields_shown(mk(WP_FIELD_TYPED_MINUTES, "t0000000000000002", 0), &s->ui,
                               &s->items, false, true),
              NULL, "6.6", "the typed field of another task view shown");
    wp_fields f;
    wp_fields_init(&f);
    make_dirty(&f, m, "25");
    wp_fields_discard_gone(&f, &s->ui, &s->items, false, true);
    vec_check(dump_is(&f, "typed_minutes:-:0:3235"), NULL, "0.7", "the typed field dropped");
    wp_fields_discard_gone(&f, &s->ui, &s->items, false, false);
    vec_check(dump_is(&f, "-"), NULL, "0.7", "the typed field kept when it is not shown");
    wp_fields_free(&f);
}

/* 0.7: the field of 6.5 is shown when the question is, and discarded when it stops. */
static void test_question(state *s, const vec_file *v)
{
    state_load(s, "-", v);
    set_ui(&s->ui, "day,2026-12-08,-");
    wp_field m = mk(WP_FIELD_MINUTES_SPENT, NULL, 0);
    vec_check(!wp_fields_shown(m, &s->ui, &s->items, false, false), NULL, "0.7",
              "minutes_spent shown without the question");
    vec_check(wp_fields_shown(m, &s->ui, &s->items, true, false), NULL, "0.7",
              "minutes_spent not shown with the question");
    wp_fields f;
    wp_fields_init(&f);
    make_dirty(&f, m, "12");
    make_dirty(&f, mk(WP_FIELD_CREATE_STEP, NULL, 0), "x");
    wp_fields_discard_gone(&f, &s->ui, &s->items, true, false);
    vec_check(dump_is(&f, "create_step:-:0:78;minutes_spent:-:0:3132"), NULL, "0.7",
              "discard_gone with the question dropped a field");
    wp_fields_discard_gone(&f, &s->ui, &s->items, false, false);
    vec_check(dump_is(&f, "create_step:-:0:78"), NULL, "0.7",
              "discard_gone without the question kept the field of 6.5");
    /* The question itself does not change what the other fields are. */
    set_ui(&s->ui, "settings,2026-12-08,-");
    vec_check(
        wp_fields_shown(mk(WP_FIELD_BUDGET, NULL, 6), &s->ui, &s->items, true, false) &&
            !wp_fields_shown(mk(WP_FIELD_CREATE_TODO, NULL, 0), &s->ui, &s->items, true, false) &&
            !wp_fields_shown(mk(WP_FIELD_CREATE_TASK, NULL, 2), &s->ui, &s->items, true, false),
        NULL, "0.7", "shown in Settings");
    wp_fields_free(&f);
}

/* wp_fields_input in a field that edits an existing value: the dirty content is swapped in as one
   piece, and a field that is dirty stays dirty whatever its new content. */
static void test_input_direct(state *s, const vec_file *v)
{
    state_load(s, "-", v);
    set_ui(&s->ui, "settings,2026-12-08,-");
    wp_fields f;
    wp_fields_init(&f);
    wp_field budget = mk(WP_FIELD_BUDGET, NULL, 2);
    /* Only letters in a number field: input, the content stays, the field is not made dirty. */
    wp_arena_reset(arena);
    bool input = false;
    wp_err e = wp_fields_is_input(&f, budget, (const uint8_t *)"480x", 4, false, NULL, 0, true,
                                  &s->ui, &s->items, arena, &input);
    vec_check(e == WP_ERR_OK && input, NULL, "0.7", "480x in a budget field of 480 is input");
    e = wp_fields_input(&f, budget, (const uint8_t *)"480x", 4, false, NULL, 0, &s->ui, &s->items,
                        arena);
    vec_check(e == WP_ERR_OK && dump_is(&f, "-"), NULL, "0.7",
              "input that leaves the content makes the field dirty");
    /* Input that changes it: dirty with the filtered content. */
    e = wp_fields_input(&f, budget, (const uint8_t *)"4a8", 3, false, NULL, 0, &s->ui, &s->items,
                        arena);
    vec_check(e == WP_ERR_OK && dump_is(&f, "budget:-:2:3438"), NULL, "0.7", "4a8 gives 48");
    /* Back to the value it had: still dirty. */
    e = wp_fields_input(&f, budget, (const uint8_t *)"480", 3, false, NULL, 0, &s->ui, &s->items,
                        arena);
    vec_check(e == WP_ERR_OK && dump_is(&f, "budget:-:2:343830"), NULL, "0.7",
              "a dirty field stays dirty with the old value");
    /* Letters only in a dirty field: input whose characters are all dropped, content stays. */
    e = wp_fields_input(&f, budget, (const uint8_t *)"480q", 4, false, NULL, 0, &s->ui, &s->items,
                        arena);
    vec_check(e == WP_ERR_OK && dump_is(&f, "budget:-:2:343830"), NULL, "0.7",
              "a dirty field after input of a letter");
    /* Input that waited: `was` is the entered form of `before`, whatever the field shows. */
    wp_fields g;
    wp_fields_init(&g);
    e = wp_fields_input(&g, budget, (const uint8_t *)"480", 3, true, (const uint8_t *)"47", 2,
                        &s->ui, &s->items, arena);
    vec_check(e == WP_ERR_OK && dump_is(&g, "budget:-:2:343830"), NULL, "0.7",
              "input that waited, 47 then 480");
    wp_fields_free(&g);
    wp_fields_init(&g);
    e = wp_fields_input(&g, budget, (const uint8_t *)"480", 3, true, (const uint8_t *)"4x80", 4,
                        &s->ui, &s->items, arena);
    vec_check(e == WP_ERR_OK && dump_is(&g, "-"), NULL, "0.7",
              "input that waited, 4x80 then 480: the same as was");
    wp_fields_free(&g);
    wp_fields_free(&f);
}

/* The index of a create or budget field outside its range is not on the screen, is not dirty and
   shows nothing (3.2, 3.9, 10.2): the bounds of each kind, in each view. */
static void test_indexes(state *s, const vec_file *v)
{
    state_load(s, "-", v);
    wp_date days[WP_DAYS_MAX];
    set_ui(&s->ui, "day,2026-12-08,-");
    s->ui.day_count = 2;
    const int n = (int)wp_views_days(&s->ui, days) * WP_PART_COUNT;
    vec_check(n == 2 * WP_PART_COUNT, NULL, "10.2", "%d create places for two days", n);
    for (int view = 0; view < 3; view++) {
        const char *name[3] = {"day,2026-12-08,-", "todo,2026-12-08,-", "settings,2026-12-08,-"};
        set_ui(&s->ui, name[view]);
        s->ui.day_count = 2;
        const bool day = view == 0, todo = view <= 1, settings = view == 2;
        vec_check(wp_fields_shown(mk(WP_FIELD_CREATE_TASK, NULL, 0), &s->ui, &s->items, false,
                                  false) == day &&
                      wp_fields_shown(mk(WP_FIELD_CREATE_TASK, NULL, n - 1), &s->ui, &s->items,
                                      false, false) == day &&
                      !wp_fields_shown(mk(WP_FIELD_CREATE_TASK, NULL, -1), &s->ui, &s->items, false,
                                       false) &&
                      !wp_fields_shown(mk(WP_FIELD_CREATE_TASK, NULL, n), &s->ui, &s->items, false,
                                       false),
                  NULL, "10.2", "create_task shown, view %d", view);
        vec_check(wp_fields_shown(mk(WP_FIELD_CREATE_TODO, NULL, 0), &s->ui, &s->items, false,
                                  false) == todo &&
                      wp_fields_shown(mk(WP_FIELD_CREATE_TODO, NULL, 3), &s->ui, &s->items, false,
                                      false) == todo &&
                      !wp_fields_shown(mk(WP_FIELD_CREATE_TODO, NULL, -1), &s->ui, &s->items, false,
                                       false) &&
                      !wp_fields_shown(mk(WP_FIELD_CREATE_TODO, NULL, 4), &s->ui, &s->items, false,
                                       false),
                  NULL, "4.1", "create_todo shown, view %d", view);
        vec_check(
            wp_fields_shown(mk(WP_FIELD_BUDGET, NULL, 0), &s->ui, &s->items, false, false) ==
                    settings &&
                wp_fields_shown(mk(WP_FIELD_BUDGET, NULL, 6), &s->ui, &s->items, false, false) ==
                    settings &&
                !wp_fields_shown(mk(WP_FIELD_BUDGET, NULL, -1), &s->ui, &s->items, false, false) &&
                !wp_fields_shown(mk(WP_FIELD_BUDGET, NULL, 7), &s->ui, &s->items, false, false),
            NULL, "3.9", "budget shown, view %d", view);
    }

    /* Dirty queries with an index outside the range: never dirty, whatever else is dirty. */
    wp_fields f;
    wp_fields_init(&f);
    make_dirty(&f, mk(WP_FIELD_CREATE_TASK, NULL, 0), "a");
    make_dirty(&f, mk(WP_FIELD_CREATE_TODO, NULL, 0), "b");
    make_dirty(&f, mk(WP_FIELD_TITLE, NULL, 0), "c");
    const int bad[3] = {-1, WP_DAYS_MAX * WP_PART_COUNT, 99};
    for (size_t i = 0; i < 3; i++) {
        vec_check(wp_fields_dirty(&f, mk(WP_FIELD_CREATE_TASK, NULL, bad[i])) == NULL &&
                      wp_fields_dirty(&f, mk(WP_FIELD_CREATE_TODO, NULL, bad[i])) == NULL &&
                      wp_fields_dirty(&f, mk(WP_FIELD_TITLE, NULL, bad[i])) == NULL,
                  NULL, "0.7", "an index %d is dirty", bad[i]);
    }
    vec_check(wp_fields_dirty(&f, mk(WP_FIELD_CREATE_TASK, NULL, 0)) != NULL &&
                  wp_fields_dirty(&f, mk(WP_FIELD_CREATE_TODO, NULL, 0)) != NULL &&
                  wp_fields_dirty(&f, mk(WP_FIELD_CREATE_TODO, NULL, WP_PRIO_COUNT - 1)) == NULL &&
                  wp_fields_dirty(
                      &f, mk(WP_FIELD_CREATE_TASK, NULL, WP_DAYS_MAX * WP_PART_COUNT - 1)) == NULL,
              NULL, "0.7", "the dirty create fields");
    /* The budget of a weekday that does not exist shows nothing. */
    set_ui(&s->ui, "settings,2026-12-08,-");
    for (int i = 0; i < 2; i++) {
        wp_buf out;
        wp_buf_init(&out);
        wp_err e = wp_fields_content(&out, &f, mk(WP_FIELD_BUDGET, NULL, i == 0 ? -1 : 7), &s->ui,
                                     &s->items);
        vec_check(e == WP_ERR_OK && out.len == 0, NULL, "3.9",
                  "content of budget %d: %d, %zu bytes", i == 0 ? -1 : 7, (int)e, out.len);
        wp_buf_free(&out);
    }
    wp_fields_free(&f);
}

int main(int argc, char **argv)
{
    static char path[4096];
    const char *dir = vec_path(argc, argv, "");
    snprintf(path, sizeof path, "%sfields_test.db", dir);
    db_path = path;
    if (wp_arena_new(&arena) != WP_ERR_OK)
        vec_die("out of memory");
    vec_file v;
    vec_open(&v, vec_path(argc, argv, "fields.tsv"));
    static state s;
    long rows = 0;
    while (vec_next(&v))
        run_row(&v, &s, ++rows);
    vec_check(rows > 1000, NULL, "0.7", "%ld rows", rows);
    test_kinds();
    vec_file none;
    memset(&none, 0, sizeof none);
    none.path = "(direct)";
    test_question(&s, &none);
    test_typed(&s, &none);
    test_input_direct(&s, &none);
    test_indexes(&s, &none);
    state_free(&s);
    wp_arena_free(arena);
    remove(db_path);
    return vec_done("fields");
}
