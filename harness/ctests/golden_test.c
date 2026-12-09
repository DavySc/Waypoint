// covers: 1.3, 1.5, 1.6, 1.7, 1.9, 1.10, 1.11, 1.12, 1.14, S1, S3
/* Layer 6 (HARNESS.md): golden log folders and the caches they must give
   (WO-2.14).  harness/golden/golden.tsv, written by harness/golden/make.py
   from the reference (reference/storage.py App), holds folders of logs as
   bytes and, for each, what the app must then hold: entries, the pos and
   head of every log, N, (L, C), the stamp a new edit would get, the effective
   value of probed fields, and what Settings shows.  This check puts each
   folder on the C fakes, starts the core with wp_open and compares through
   the public API and the test entry points.  No Python runs here, so it also
   runs under Wine and on the emulator (harness/vectors/gen.py copies the file
   next to the other vectors).

   Each folder is checked three times: after the start that reads it; after a
   restart on the cache that start left (the cache is used, not rebuilt: the
   same state); and after the cache was deleted (1.9: a read pass rebuilds it:
   the same state again).

   golden_test VECTOR_DIR [CACHE_DIR]
   The cache files go to CACHE_DIR (default: VECTOR_DIR). */
#include "scenario.h"

#include "waypoint.h"
#include "waypoint_test.h"

#define ROOT "/private/logs"

typedef struct file {
    char *name;
    uint8_t *data;
    size_t len;
} file;

typedef struct one_entry {
    char *item, *field; /* decoded, NUL-terminated */
    int64_t l, c;
    char d[17];
    char *value_hex;
} one_entry;

typedef struct golden {
    char name[256];
    long line; /* of the "golden" row, for the messages */
    int64_t now;
    char id[17];
    file *files;
    size_t file_count;
    int64_t damaged;
    bool banner, clock;
    int64_t newest_l, newest_c;
    bool next_refused;
    int64_t next_l, next_c;
    scn_bytes_list entries;
    scn_bytes_list logs;
    one_entry *one;
    size_t one_count;
    /* value rows: item, field, JSON text (hex) */
    char **value_item, **value_field;
    uint8_t **value_json;
    size_t *value_len;
    size_t value_count;
} golden;

static const char *g_dir = "/tmp";
static const char *g_path = "";

static char *copy_str(const char *s)
{
    size_t n = strlen(s) + 1;
    char *p = malloc(n);
    if (!p)
        vec_die("out of memory");
    memcpy(p, s, n);
    return p;
}

static void golden_free(golden *g)
{
    for (size_t i = 0; i < g->file_count; i++) {
        free(g->files[i].name);
        free(g->files[i].data);
    }
    free(g->files);
    scn_list_free(&g->entries);
    scn_list_free(&g->logs);
    for (size_t i = 0; i < g->one_count; i++) {
        free(g->one[i].item);
        free(g->one[i].field);
        free(g->one[i].value_hex);
    }
    free(g->one);
    for (size_t i = 0; i < g->value_count; i++) {
        free(g->value_item[i]);
        free(g->value_field[i]);
        free(g->value_json[i]);
    }
    free(g->value_item);
    free(g->value_field);
    free(g->value_json);
    free(g->value_len);
    memset(g, 0, sizeof *g);
}

/* Bytes of a hex field as a NUL-terminated string (an item, a field, JSON text). */
static uint8_t *hex_text(const vec_file *v, int i, size_t *len)
{
    size_t n;
    uint8_t *b = vec_bytes(v, i, &n);
    uint8_t *t = malloc(n + 1);
    if (!t)
        vec_die("out of memory");
    if (n)
        memcpy(t, b, n);
    t[n] = 0;
    free(b);
    *len = n;
    return t;
}

/* ---- Reading what the app holds ---------------------------------------------------- */

static void collect_entry(void *arg, const char *item, const char *field, int64_t l, int64_t c,
                          const char d[17], const uint8_t *value, size_t value_len)
{
    scn_entry e = {(const uint8_t *)item,
                   strlen(item),
                   (const uint8_t *)field,
                   strlen(field),
                   l,
                   c,
                   d,
                   value,
                   value_len};
    scn_each_entry(arg, &e);
}

static void check_state(const golden *g, wp_core *core, wp_fake *dev, const char *phase)
{
    char what[512];
    snprintf(what, sizeof what, "%s (%s)", g->name, phase);

    scn_bytes_list got = {0};
    vec_check(wp_test_each_entry(core, collect_entry, &got) == WP_OK, NULL, "1.5",
              "%s: wp_test_each_entry failed", what);
    scn_bytes_list want = {0};
    for (size_t i = 0; i < g->entries.count; i++)
        scn_list_add(&want, g->entries.rows[i]);
    vec_file at = {.path = g_path, .number = g->line};
    scn_compare(&want, &got, &at, "entries", what);
    scn_list_free(&want);
    scn_list_free(&got);

    /* The same entries one by one: wp_test_entry gives what wp_test_each_entry gave. */
    for (size_t i = 0; i < g->one_count; i++) {
        const one_entry *e = &g->one[i];
        bool found = false;
        int64_t el = -1, ec = -1;
        char ed[17] = "";
        const uint8_t *ev = NULL;
        size_t evl = 0;
        wp_status s = wp_test_entry(core, e->item, e->field, &found, &el, &ec, ed, &ev, &evl);
        char *ehex = found ? scn_hex(ev, evl) : copy_str("");
        vec_check(s == WP_OK && found && el == e->l && ec == e->c && strcmp(ed, e->d) == 0 &&
                      strcmp(ehex, e->value_hex) == 0,
                  &at, "1.5", "%s: wp_test_entry of \"%s\" \"%s\" is wrong (status %d, found %d)",
                  what, e->item, e->field, (int)s, (int)found);
        free(ehex);
    }
    {
        bool found = true;
        int64_t l, c;
        char d[17];
        const uint8_t *v;
        size_t n;
        vec_check(wp_test_entry(core, "t00000000000000ff", "never", &found, &l, &c, d, &v, &n) ==
                          WP_OK &&
                      !found,
                  NULL, "1.5", "%s: an entry of a field nothing wrote", what);
    }

    /* 1.7: the cache's record of each log. */
    scn_bytes_list logs = {0};
    const char *path = dev->cache_path;
    bool exists = false;
    uint64_t generation = 0;
    if (strcmp(path, ":memory:") != 0) {
        vec_check(wp_test_read_cache_file(path, &exists, &generation, scn_each_log, &logs) ==
                          WP_OK &&
                      exists,
                  NULL, "1.7", "%s: the cache file cannot be read", what);
        scn_bytes_list want_logs = {0};
        for (size_t i = 0; i < g->logs.count; i++)
            scn_list_add(&want_logs, g->logs.rows[i]);
        scn_compare(&want_logs, &logs, &at, "logs", what);
        scn_list_free(&want_logs);
    }
    scn_list_free(&logs);

    /* 1.11 and 1.12 step 3. */
    int64_t l = -1, c = -1;
    vec_check(wp_test_newest_lc(core, &l, &c) == WP_OK && l == g->newest_l && c == g->newest_c, &at,
              "1.11",
              "%s: (L, C) is (%" PRId64 ", %" PRId64 "), expected (%" PRId64 ", %" PRId64 ")", what,
              l, c, g->newest_l, g->newest_c);
    bool refused = false;
    int64_t nl = -1, nc = -1;
    vec_check(wp_test_next_stamp(core, &refused, &nl, &nc) == WP_OK && refused == g->next_refused &&
                  (refused || (nl == g->next_l && nc == g->next_c)),
              &at, "1.12",
              "%s: the next stamp is %s(%" PRId64 ", %" PRId64 "), expected %s(%" PRId64
              ", %" PRId64 ")",
              what, refused ? "refused " : "", nl, nc, g->next_refused ? "refused " : "", g->next_l,
              g->next_c);

    /* 1.6: effective values. */
    for (size_t i = 0; i < g->value_count; i++) {
        const char *json = NULL;
        wp_status s = wp_test_value(core, g->value_item[i], g->value_field[i], &json);
        bool same = s == WP_OK && json && strlen(json) == g->value_len[i] &&
                    memcmp(json, g->value_json[i], g->value_len[i]) == 0;
        vec_check(same, &at, "1.6",
                  "%s: the effective value of %s %s is \"%.60s\", expected \"%.60s\"", what,
                  g->value_item[i], g->value_field[i], json ? json : "(null)",
                  (const char *)g->value_json[i]);
    }

    /* 1.9, 1.10, 1.14: what Settings shows. */
    bool unavailable = true;
    const char *damaged = NULL, *clock = NULL, *folder = NULL;
    wp_status s = wp_test_store_shown(core, &unavailable, &damaged, &clock, &folder);
    char want_text[64];
    if (g->damaged == 1)
        snprintf(want_text, sizeof want_text, "1 damaged line skipped");
    else
        snprintf(want_text, sizeof want_text, "%" PRId64 " damaged lines skipped", g->damaged);
    vec_check(s == WP_OK &&
                  (g->damaged == 0 ? damaged == NULL : damaged && strcmp(damaged, want_text) == 0),
              &at, "1.9", "%s: damaged lines \"%s\", expected \"%s\"", what,
              damaged ? damaged : "(none)", g->damaged ? want_text : "(none)");
    vec_check(s == WP_OK && unavailable == g->banner, &at, "1.10", "%s: the banner is %d", what,
              (int)unavailable);
    vec_check(s == WP_OK && (g->clock ? clock && strcmp(clock, "A device clock looks wrong") == 0
                                      : clock == NULL),
              &at, "1.14", "%s: the clock line is \"%s\", expected %s", what,
              clock ? clock : "(none)", g->clock ? "shown" : "none");
    vec_check(s == WP_OK && folder == NULL, &at, "3.10", "%s: a folder error is shown", what);
}

/* ---- Running one folder --------------------------------------------------------------- */

static wp_core *open_core(wp_fake *dev, const char *what)
{
    wp_core *core = NULL;
    wp_status s = wp_open(wp_fake_host(dev), &core);
    vec_check(s == WP_OK && core != NULL, NULL, "1.8", "%s: wp_open gave status %d", what, (int)s);
    return s == WP_OK ? core : NULL;
}

static void run_golden(const golden *g, long number)
{
    static char path[4096];
    snprintf(path, sizeof path, "%s/golden-%ld.sqlite", g_dir, number);
    wp_fake dev;
    wp_fake_init(&dev, path, 1);
    dev.now_ms = g->now;
    wp_fake_put(&dev, WP_KEY_INSTALL_ID, (const uint8_t *)g->id, strlen(g->id));
    wp_fake_folder *folder = wp_fake_mkdir(&dev, ROOT);
    for (size_t i = 0; i < g->file_count; i++)
        wp_fake_deliver(folder, g->files[i].name, g->files[i].data, g->files[i].len);

    wp_core *core = open_core(&dev, g->name);
    if (core) {
        check_state(g, core, &dev, "start");
        wp_close(core);
    }
    dev.locked = false; /* the process ended */

    /* The cache the first start left is used as it is. */
    core = open_core(&dev, g->name);
    if (core) {
        check_state(g, core, &dev, "restart");
        wp_close(core);
    }
    dev.locked = false;

    /* No cache: a read pass rebuilds it from the logs. */
    wp_fake_cache_delete(&dev);
    core = open_core(&dev, g->name);
    if (core) {
        check_state(g, core, &dev, "rebuilt");
        wp_close(core);
    }
    wp_fake_cache_delete(&dev);
    wp_fake_free(&dev);
}

/* ---- main ---------------------------------------------------------------------------- */

int main(int argc, char **argv)
{
    g_path = vec_path(argc, argv, "golden.tsv");
    g_dir = argc > 2 ? argv[2] : argv[1];
    vec_file v;
    vec_open(&v, g_path);
    golden g;
    memset(&g, 0, sizeof g);
    bool in = false;
    long cases = 0;
    while (vec_next(&v)) {
        const char *op = vec_str(&v, 0);
        if (strcmp(op, "golden") == 0) {
            if (in)
                vec_die("%s:%ld: a case inside a case", v.path, v.number);
            in = true;
            snprintf(g.name, sizeof g.name, "%s", vec_str(&v, 1));
            g.line = v.number;
        } else if (!in) {
            vec_die("%s:%ld: %s outside a case", v.path, v.number, op);
        } else if (strcmp(op, "clock") == 0) {
            g.now = vec_int(&v, 1);
        } else if (strcmp(op, "id") == 0) {
            if (strlen(vec_str(&v, 1)) != 16)
                vec_die("%s:%ld: the install id is not 16 digits", v.path, v.number);
            snprintf(g.id, sizeof g.id, "%s", vec_str(&v, 1));
        } else if (strcmp(op, "file") == 0) {
            file *p = realloc(g.files, (g.file_count + 1) * sizeof *p);
            if (!p)
                vec_die("out of memory");
            g.files = p;
            g.files[g.file_count].name = copy_str(vec_str(&v, 1));
            g.files[g.file_count].data = vec_bytes(&v, 2, &g.files[g.file_count].len);
            g.file_count++;
        } else if (strcmp(op, "x") == 0) {
            const char *what = vec_str(&v, 1);
            if (strcmp(what, "damaged") == 0) {
                g.damaged = vec_int(&v, 2);
            } else if (strcmp(what, "banner") == 0) {
                g.banner = vec_int(&v, 2) == 1;
            } else if (strcmp(what, "clock") == 0) {
                g.clock = vec_int(&v, 2) == 1;
            } else if (strcmp(what, "newest") == 0) {
                g.newest_l = vec_int(&v, 2);
                g.newest_c = vec_int(&v, 3);
            } else if (strcmp(what, "next") == 0) {
                g.next_refused = strcmp(vec_str(&v, 2), "refused") == 0;
                if (!g.next_refused) {
                    g.next_l = vec_int(&v, 2);
                    g.next_c = vec_int(&v, 3);
                }
            } else if (strcmp(what, "entry") == 0) {
                size_t n =
                    strlen(vec_str(&v, 2)) + strlen(vec_str(&v, 3)) + strlen(vec_str(&v, 7)) + 96;
                char *row = malloc(n);
                if (!row)
                    vec_die("out of memory");
                snprintf(row, n, "%s %s %s %s %s %s", vec_str(&v, 2), vec_str(&v, 3),
                         vec_str(&v, 4), vec_str(&v, 5), vec_str(&v, 6), vec_str(&v, 7));
                scn_list_add(&g.entries, row);
                free(row);
                one_entry *p = realloc(g.one, (g.one_count + 1) * sizeof *p);
                if (!p)
                    vec_die("out of memory");
                g.one = p;
                one_entry *e = &g.one[g.one_count++];
                size_t n1, n2;
                e->item = (char *)hex_text(&v, 2, &n1);
                e->field = (char *)hex_text(&v, 3, &n2);
                e->l = vec_int(&v, 4);
                e->c = vec_int(&v, 5);
                snprintf(e->d, sizeof e->d, "%s", vec_str(&v, 6));
                e->value_hex = copy_str(vec_str(&v, 7));
            } else if (strcmp(what, "log") == 0) {
                char row[1024];
                snprintf(row, sizeof row, "%s %s %s", vec_str(&v, 2), vec_str(&v, 3),
                         vec_str(&v, 4));
                scn_list_add(&g.logs, row);
            } else if (strcmp(what, "value") == 0) {
                size_t k = g.value_count++;
                g.value_item = realloc(g.value_item, g.value_count * sizeof *g.value_item);
                g.value_field = realloc(g.value_field, g.value_count * sizeof *g.value_field);
                g.value_json = realloc(g.value_json, g.value_count * sizeof *g.value_json);
                g.value_len = realloc(g.value_len, g.value_count * sizeof *g.value_len);
                if (!g.value_item || !g.value_field || !g.value_json || !g.value_len)
                    vec_die("out of memory");
                size_t n;
                g.value_item[k] = (char *)hex_text(&v, 2, &n);
                g.value_field[k] = (char *)hex_text(&v, 3, &n);
                g.value_json[k] = hex_text(&v, 4, &g.value_len[k]);
            } else {
                vec_die("%s:%ld: unknown row x %s", v.path, v.number, what);
            }
        } else if (strcmp(op, "end") == 0) {
            if (g.id[0] == 0)
                vec_die("%s:%ld: a case without an install id", v.path, v.number);
            run_golden(&g, cases++);
            golden_free(&g);
            in = false;
        } else {
            vec_die("%s:%ld: unknown row %s", v.path, v.number, op);
        }
    }
    if (in)
        vec_die("%s: the last case has no end", g_path);
    vec_check(cases >= 10, NULL, "S1", "only %ld golden folders", cases);
    printf("golden folders: %ld\n", cases);
    return vec_done("golden");
}
