/* Checks of WO-3.03 (core/src/record.h and the public icon list and integer
   reader of values.h) against harness/vectors record.tsv.  Each "record" row
   is one record of a kind (task, step, budget): wp_record_*_init, then the
   fields set one after the other from JSON values that section 2 allows
   (and fields the kind does not have), and every decoded member as the
   reference's Install.value gives it.  Rows "icon" give the names of 10.6 and
   what is not one, rows "int" the integers of 0.6 below 2^53.  Every
   allocation failing in turn leaves the record as it was. */
// covers: 1.6, 2.1, 2.2, 2.5, 10.6
#include "buf.h"
#include "day.h"
#include "json.h"
#include "record.h"
#include "values.h"
#include "vec.h"

#define GARBAGE 0xA5
#define SENTINEL_INT ((int64_t)0x5a5a5a5a5a5a)

typedef struct op {
    uint8_t *field, *value;
    size_t field_len, value_len;
} op;

#define MAX_OPS 16

static const char TASK_ID[18] = "t0123456789abcdef";
static const char STEP_ID[18] = "s0123456789abcdef";

/* The ops of a row, from "fieldhex:valuehex;..." ("-": none). */
static size_t parse_ops(const vec_file *v, op ops[MAX_OPS])
{
    const char *text = vec_str(v, 2);
    size_t n = 0;
    if (strcmp(text, "-") == 0)
        return 0;
    char *copy = malloc(strlen(text) + 1);
    if (!copy)
        vec_die("out of memory");
    strcpy(copy, text);
    for (char *part = copy; part;) {
        char *next = strchr(part, ';');
        if (next)
            *next++ = '\0';
        char *colon = strchr(part, ':');
        if (!colon || n == MAX_OPS)
            vec_die("%s:%ld: bad ops", v->path, v->number);
        *colon = '\0';
        vec_file one = *v; /* vec_bytes reads a field of the row: borrow its decoder */
        char *fields[2] = {part, colon + 1};
        for (int k = 0; k < 2; k++) {
            one.field[0] = fields[k];
            one.count = 1;
            size_t len;
            uint8_t *b = vec_bytes(&one, 0, &len);
            if (k == 0) {
                ops[n].field = b;
                ops[n].field_len = len;
            } else {
                ops[n].value = b;
                ops[n].value_len = len;
            }
        }
        n++;
        part = next;
    }
    free(copy);
    return n;
}

static void free_ops(op ops[MAX_OPS], size_t n)
{
    for (size_t i = 0; i < n; i++) {
        free(ops[i].field);
        free(ops[i].value);
    }
}

static void parse_value(const op *o, wp_arena *arena, wp_json_doc *doc)
{
    bool valid = false;
    if (wp_json_parse(o->value, o->value_len, arena, &valid, doc) != WP_ERR_OK || !valid)
        vec_die("a vector value is not JSON");
}

static bool bytes_are(const uint8_t *got, size_t got_len, const uint8_t *want, size_t want_len)
{
    return got != NULL && got_len == want_len &&
           (want_len == 0 || memcmp(got, want, want_len) == 0);
}

/* ---- one row ------------------------------------------------------------------------ */

static void check_task(const vec_file *v, const wp_task_rec *t)
{
    size_t len;
    uint8_t *title = vec_bytes(v, 3, &len);
    vec_check(bytes_are(t->title, t->title_len, title, len), v, "2.1", "title (%zu bytes) is wrong",
              t->title_len);
    free(title);
    vec_check(t->created == vec_int(v, 4), v, "2.1", "created is %lld", (long long)t->created);
    int icon = (int)vec_int(v, 5);
    vec_check(t->icon != NULL && strcmp(t->icon, wp_values_icon_name(icon)) == 0, v, "10.6",
              "icon is %s, want %s", t->icon ? t->icon : "(null)", wp_values_icon_name(icon));
    vec_check(t->prio == vec_int(v, 6), v, "2.1", "prio is %d", t->prio);
    const char *place = vec_str(v, 7);
    if (strcmp(place, "-") == 0) {
        /* Requirement 2: place null is on_day false, part 0, start -1, at 0; the day is all 0. */
        vec_check(!t->place.on_day && t->place.part == 0 && t->place.start == -1 &&
                      t->place.at == 0 && t->place.day.year == 0 && t->place.day.month == 0 &&
                      t->place.day.day == 0,
                  v, "2.1", "place null: on_day %d part %d start %d at %lld", t->place.on_day,
                  t->place.part, t->place.start, (long long)t->place.at);
    } else {
        char day[11];
        int part = -9, start = -9;
        long long at = -9;
        if (sscanf(place, "%10[^/]/%d/%d/%lld", day, &part, &start, &at) != 4)
            vec_die("%s:%ld: bad place", v->path, v->number);
        wp_date want;
        if (!wp_day_parse((const uint8_t *)day, 10, &want))
            vec_die("%s:%ld: bad day", v->path, v->number);
        vec_check(t->place.on_day && wp_day_compare(t->place.day, want) == 0 &&
                      t->place.part == part && t->place.start == start && t->place.at == at,
                  v, "2.1",
                  "place is on_day %d, day %04d-%02d-%02d part %d start %d at %lld, want %s",
                  t->place.on_day, t->place.day.year, t->place.day.month, t->place.day.day,
                  t->place.part, t->place.start, (long long)t->place.at, place);
    }
    vec_check(t->len == vec_int(v, 8), v, "2.1", "len is %d", t->len);
    const char *done = vec_str(v, 9);
    if (strcmp(done, "-") == 0)
        vec_check(!t->done && t->done_at == 0, v, "2.1", "done is %d at %lld, want null", t->done,
                  (long long)t->done_at);
    else
        vec_check(t->done && t->done_at == vec_int(v, 9), v, "2.1", "done is %d at %lld", t->done,
                  (long long)t->done_at);
    vec_check(t->kept == vec_int(v, 10), v, "2.1", "kept is %d", t->kept);
    vec_check(t->deleted == (vec_int(v, 11) != 0), v, "2.1", "deleted is %d", t->deleted);
    vec_check(memcmp(t->id.text, TASK_ID, sizeof TASK_ID) == 0, v, "2.1", "id was not kept");
    vec_check(!t->visible && t->steps_visible == 0 && t->steps_done == 0, v, "2.1",
              "init: visible %d steps_visible %zu steps_done %zu", t->visible, t->steps_visible,
              t->steps_done);
}

static void check_step(const vec_file *v, const wp_step_rec *s)
{
    size_t len;
    uint8_t *task = vec_bytes(v, 3, &len);
    vec_check(bytes_are(s->task, s->task_len, task, len), v, "2.2", "task (%zu bytes) is wrong",
              s->task_len);
    free(task);
    uint8_t *title = vec_bytes(v, 4, &len);
    vec_check(bytes_are(s->title, s->title_len, title, len), v, "2.2", "title (%zu bytes) is wrong",
              s->title_len);
    free(title);
    vec_check(s->pos == vec_int(v, 5), v, "2.2", "pos is %lld", (long long)s->pos);
    vec_check(s->done == (vec_int(v, 6) != 0), v, "2.2", "done is %d", s->done);
    vec_check(s->deleted == (vec_int(v, 7) != 0), v, "2.2", "deleted is %d", s->deleted);
    vec_check(memcmp(s->id.text, STEP_ID, sizeof STEP_ID) == 0, v, "2.2", "id was not kept");
    vec_check(s->task_index == SIZE_MAX && !s->visible, v, "2.2", "init: task_index %zu visible %d",
              s->task_index, s->visible);
}

static void check_budget(const vec_file *v, const int budget[7])
{
    const char *text = vec_str(v, 3);
    char *end;
    for (int i = 0; i < 7; i++) {
        long want = strtol(text, &end, 10);
        if (end == text)
            vec_die("%s:%ld: bad budget", v->path, v->number);
        vec_check(budget[i] == want, v, "2.5", "budget[%d] is %d, want %ld", i, budget[i], want);
        text = *end == ',' ? end + 1 : end;
    }
}

typedef struct rec {
    wp_task_rec task;
    wp_step_rec step;
    int budget[7];
} rec;

static void rec_init(const char *kind, rec *r)
{
    memset(r, GARBAGE, sizeof *r);
    if (strcmp(kind, "task") == 0)
        wp_record_task_init(&r->task, TASK_ID);
    else if (strcmp(kind, "step") == 0)
        wp_record_step_init(&r->step, STEP_ID);
    else
        wp_record_budget_init(r->budget);
}

static wp_err rec_set(const char *kind, rec *r, const op *o, const wp_json_doc *doc,
                      wp_arena *arena)
{
    if (strcmp(kind, "task") == 0)
        return wp_record_task_set(&r->task, o->field, o->field_len, doc, 0, arena);
    if (strcmp(kind, "step") == 0)
        return wp_record_step_set(&r->step, o->field, o->field_len, doc, 0, arena);
    wp_record_budget_set(r->budget, doc,
                         0); /* a budget has the one field; `field` is the caller's */
    return WP_ERR_OK;
}

/* The budget's only field is `budget`: the caller picks the function by it. */
static bool budget_op_applies(const op *o)
{
    return o->field_len == 6 && memcmp(o->field, "budget", 6) == 0;
}

static size_t rec_size(const char *kind)
{
    return strcmp(kind, "task") == 0   ? sizeof(wp_task_rec)
           : strcmp(kind, "step") == 0 ? sizeof(wp_step_rec)
                                       : sizeof(int[7]);
}

static const void *rec_part(const char *kind, const rec *r)
{
    return strcmp(kind, "task") == 0   ? (const void *)&r->task
           : strcmp(kind, "step") == 0 ? (const void *)&r->step
                                       : (const void *)r->budget;
}

static void check_row(const vec_file *v, const char *kind, const rec *r)
{
    if (strcmp(kind, "task") == 0)
        check_task(v, &r->task);
    else if (strcmp(kind, "step") == 0)
        check_step(v, &r->step);
    else
        check_budget(v, r->budget);
}

static void run_row(const vec_file *v, long row_number)
{
    const char *kind = vec_str(v, 1);
    if (strcmp(kind, "task") && strcmp(kind, "step") && strcmp(kind, "budget"))
        vec_die("%s:%ld: unknown record kind %s", v->path, v->number, kind);
    op ops[MAX_OPS];
    size_t n = parse_ops(v, ops);
    wp_arena *strings = NULL, *docs = NULL;
    if (wp_arena_new(&strings) != WP_ERR_OK || wp_arena_new(&docs) != WP_ERR_OK)
        vec_die("out of memory");
    rec r;
    rec_init(kind, &r);
    bool budget = strcmp(kind, "budget") == 0;
    for (size_t i = 0; i < n; i++) {
        if (budget && !budget_op_applies(&ops[i]))
            continue; /* the settings have one field: no function to call for another */
        wp_json_doc doc;
        parse_value(&ops[i], docs, &doc);
        wp_err e = rec_set(kind, &r, &ops[i], &doc, strings);
        vec_check(e == WP_ERR_OK, v, "1.6", "set of op %zu gave error %d", i, (int)e);
    }
    wp_arena_free(docs); /* "doc may be freed afterwards": the record must not point into it */
    docs = NULL;
    check_row(v, kind, &r);
    wp_arena_free(strings);

    /* Every allocation failing in turn: NO_MEMORY changes nothing (CONV-4).  The record
       is built from the first i ops with the allocator working, then op i fails. */
    if (row_number % 4 == 0) {
        for (size_t i = 0; i < n; i++) {
            if (budget && !budget_op_applies(&ops[i]))
                continue;
            wp_arena *keep = NULL, *scratch = NULL, *doc_arena = NULL;
            if (wp_arena_new(&keep) != WP_ERR_OK || wp_arena_new(&doc_arena) != WP_ERR_OK)
                vec_die("out of memory");
            rec_init(kind, &r);
            for (size_t k = 0; k < i; k++) {
                if (budget && !budget_op_applies(&ops[k]))
                    continue;
                wp_json_doc d;
                parse_value(&ops[k], doc_arena, &d);
                rec_set(kind, &r, &ops[k], &d, keep);
            }
            wp_json_doc doc;
            parse_value(&ops[i], doc_arena, &doc);
            for (long fail = 0; fail < 16; fail++) {
                rec before = r, trial = r;
                if (wp_arena_new(&scratch) != WP_ERR_OK)
                    vec_die("out of memory");
                wp_buf_fail_after(fail);
                wp_err e = rec_set(kind, &trial, &ops[i], &doc, scratch);
                wp_buf_fail_after(-1);
                if (e == WP_ERR_NO_MEMORY)
                    vec_check(memcmp(rec_part(kind, &trial), rec_part(kind, &before),
                                     rec_size(kind)) == 0,
                              v, "1.6", "op %zu: a failed allocation (%ld) changed the record", i,
                              fail);
                else
                    vec_check(e == WP_ERR_OK, v, "1.6",
                              "op %zu: error %d with allocation %ld failing", i, (int)e, fail);
                wp_arena_free(scratch);
                scratch = NULL;
                if (e != WP_ERR_NO_MEMORY)
                    break;
            }
            wp_arena_free(keep);
            wp_arena_free(doc_arena);
        }
    }
    free_ops(ops, n);
}

/* ---- icons and integers ------------------------------------------------------------ */

static void run_icon(const vec_file *v)
{
    size_t len;
    uint8_t *name = vec_bytes(v, 1, &len);
    const uint8_t *p = name ? name : (const uint8_t *)"";
    int want = (int)vec_int(v, 2);
    int got = wp_values_icon_index(p, len);
    vec_check(got == want, v, "10.6", "icon index of a %zu byte name is %d, want %d", len, got,
              want);
    if (want >= 0) {
        const char *s = wp_values_icon_name(want);
        vec_check(s != NULL && strlen(s) == len && memcmp(s, p, len) == 0, v, "10.6",
                  "icon name %d is %s", want, s ? s : "(null)");
        vec_check(s == wp_values_icon_name(want), v, "10.6", "the icon name is not static");
    }
    free(name);
}

static void run_int(const vec_file *v)
{
    size_t len;
    uint8_t *text = vec_bytes(v, 1, &len);
    wp_arena *arena = NULL;
    wp_json_doc doc;
    bool valid = false;
    if (wp_arena_new(&arena) != WP_ERR_OK ||
        wp_json_parse(text, len, arena, &valid, &doc) != WP_ERR_OK || !valid)
        vec_die("%s:%ld: not JSON", v->path, v->number);
    int64_t got = SENTINEL_INT;
    bool ok = wp_values_int(&doc, 0, &got);
    if (strcmp(vec_str(v, 2), "-") == 0)
        vec_check(!ok && got == SENTINEL_INT, v, "0.6", "not an integer of 0.6: %d, %lld", ok,
                  (long long)got);
    else
        vec_check(ok && got == vec_int(v, 2), v, "0.6", "integer %s: %d, %lld", vec_str(v, 2), ok,
                  (long long)got);
    wp_arena_free(arena);
    free(text);
}

/* A field name the kind does not have changes nothing, also when it has the length of one it has
   and differs in one byte (record.h). */
static void run_near_names(void)
{
    static const char *const task_names[] = {"titlx", "createx", "iconx", "priox", "placx",
                                             "poz",   "lex",     "donx",  "keps",  "deletex"};
    static const char *const step_names[] = {"tasx", "titlx", "poz", "donx", "deletex"};
    wp_arena *arena = NULL;
    if (wp_arena_new(&arena) != WP_ERR_OK)
        vec_die("out of memory");
    wp_json_doc doc;
    bool valid = false;
    static const uint8_t one[] = "1";
    if (wp_json_parse(one, 1, arena, &valid, &doc) != WP_ERR_OK || !valid)
        vec_die("not JSON");
    for (size_t i = 0; i < sizeof task_names / sizeof *task_names; i++) {
        wp_task_rec was, now;
        memset(&was, GARBAGE, sizeof was);
        memset(&now, GARBAGE, sizeof now);
        wp_record_task_init(&was, TASK_ID);
        wp_record_task_init(&now, TASK_ID);
        const char *f = task_names[i];
        vec_check(wp_record_task_set(&now, (const uint8_t *)f, strlen(f), &doc, 0, arena) ==
                          WP_ERR_OK &&
                      memcmp(&was, &now, sizeof was) == 0,
                  NULL, "2.1", "task field %s changed the record", f);
    }
    for (size_t i = 0; i < sizeof step_names / sizeof *step_names; i++) {
        wp_step_rec was, now;
        memset(&was, GARBAGE, sizeof was);
        memset(&now, GARBAGE, sizeof now);
        wp_record_step_init(&was, STEP_ID);
        wp_record_step_init(&now, STEP_ID);
        const char *f = step_names[i];
        vec_check(wp_record_step_set(&now, (const uint8_t *)f, strlen(f), &doc, 0, arena) ==
                          WP_ERR_OK &&
                      memcmp(&was, &now, sizeof was) == 0,
                  NULL, "2.2", "step field %s changed the record", f);
    }
    wp_arena_free(arena);
}

/* 2.3: a segment value is null (no segment) or {task, by, start, end}. */
static void run_seg(void)
{
    static const uint8_t seg_json[] =
        "{\"task\":\"t0123456789abcdef\",\"end\":90,\"by\":\"fedcba9876543210\",\"start\":30}";
    static const uint8_t null_json[] = "null";
    wp_arena *arena = NULL;
    if (wp_arena_new(&arena) != WP_ERR_OK)
        vec_die("out of memory");
    wp_json_doc doc;
    bool valid = false;
    wp_seg_rec seg = {.task = (const uint8_t *)"keep",
                      .task_len = 4,
                      .by = (const uint8_t *)"me",
                      .by_len = 2,
                      .start = 7,
                      .end = 8};
    bool present = true;
    if (wp_json_parse(null_json, sizeof null_json - 1, arena, &valid, &doc) != WP_ERR_OK || !valid)
        vec_die("not JSON");
    vec_check(wp_record_seg_set(&seg, &present, &doc, 0, arena) == WP_ERR_OK && !present &&
                  seg.task_len == 4 && seg.by_len == 2 && seg.start == 7 && seg.end == 8,
              NULL, "2.3", "a null segment is present or changed the record");
    if (wp_json_parse(seg_json, sizeof seg_json - 1, arena, &valid, &doc) != WP_ERR_OK || !valid)
        vec_die("not JSON");
    vec_check(wp_record_seg_set(&seg, &present, &doc, 0, arena) == WP_ERR_OK && present &&
                  seg.start == 30 && seg.end == 90 && seg.task_len == 17 &&
                  memcmp(seg.task, "t0123456789abcdef", 17) == 0 && seg.by_len == 16 &&
                  memcmp(seg.by, "fedcba9876543210", 16) == 0,
              NULL, "2.3", "segment: present %d start %lld end %lld by_len %zu", present,
              (long long)seg.start, (long long)seg.end, seg.by_len);
    wp_arena_free(arena);
}

/* wp_record_member: the value node of the member of that name, or WP_JSON_NONE: also for a name
   that is the beginning of a key, or as long as one, and in an empty object. */
static void run_member(void)
{
    static const uint8_t json[] = "{\"task\":\"t\",\"start\":30,\"end\":90,\"by\":null}";
    wp_arena *arena = NULL;
    if (wp_arena_new(&arena) != WP_ERR_OK)
        vec_die("out of memory");
    wp_json_doc doc;
    bool valid = false;
    if (wp_json_parse(json, sizeof json - 1, arena, &valid, &doc) != WP_ERR_OK || !valid)
        vec_die("not JSON");
    const size_t task = wp_record_member(&doc, 0, "task"),
                 start = wp_record_member(&doc, 0, "start"), end = wp_record_member(&doc, 0, "end"),
                 by = wp_record_member(&doc, 0, "by");
    vec_check(task != WP_JSON_NONE && doc.nodes[task].kind == WP_JSON_STRING &&
                  start != WP_JSON_NONE && doc.nodes[start].kind == WP_JSON_NUMBER &&
                  end != WP_JSON_NONE && doc.nodes[end].kind == WP_JSON_NUMBER && end != start &&
                  by != WP_JSON_NONE && doc.nodes[by].kind == WP_JSON_NULL,
              NULL, "2.3", "a member that is there is not found");
    static const char *const absent[] = {"",    "t",   "tas", "tasks", "TASK", "tusk", "stark",
                                         "ent", "bye", "b",   "at",    "day",  "30",   "null"};
    for (size_t i = 0; i < sizeof absent / sizeof absent[0]; i++)
        vec_check(wp_record_member(&doc, 0, absent[i]) == WP_JSON_NONE, NULL, "2.3",
                  "the member \"%s\" is found in an object without it", absent[i]);
    if (wp_json_parse((const uint8_t *)"{}", 2, arena, &valid, &doc) != WP_ERR_OK || !valid)
        vec_die("not JSON");
    vec_check(wp_record_member(&doc, 0, "task") == WP_JSON_NONE, NULL, "2.3",
              "a member is found in an empty object");
    wp_arena_free(arena);
}

int main(int argc, char **argv)
{
    vec_file v;
    vec_open(&v, vec_path(argc, argv, "record.tsv"));
    long records = 0, icons = 0, ints = 0;
    while (vec_next(&v)) {
        const char *what = vec_str(&v, 0);
        if (strcmp(what, "record") == 0)
            run_row(&v, records++);
        else if (strcmp(what, "icon") == 0) {
            run_icon(&v);
            icons++;
        } else if (strcmp(what, "int") == 0) {
            run_int(&v);
            ints++;
        } else
            vec_die("%s:%ld: unknown row kind %s", v.path, v.number, what);
    }
    run_near_names();
    run_seg();
    run_member();
    vec_check(WP_ICON_COUNT == 12, NULL, "10.6", "WP_ICON_COUNT is %d", WP_ICON_COUNT);
    vec_check(wp_values_icon_name(0) != NULL && strcmp(wp_values_icon_name(0), "task") == 0 &&
                  strcmp(wp_values_icon_name(WP_ICON_COUNT - 1), "people") == 0,
              NULL, "10.6", "the icon list does not run from task to people");
    vec_check(records > 0 && icons >= WP_ICON_COUNT && ints > 0, NULL, "10.6",
              "vectors of every kind");
    return vec_done("record");
}
