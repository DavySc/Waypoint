/* Checks of WO-3.07 (core/src/newvalue.h) against harness/vectors newvalue.tsv, all from the
   reference: minutes (3.3, 3.9) as set_length and change_budget clamp them; put_on_day (3.6)
   as Install.put_on_day leaves the place; start (3.7) as set_start; the JSON of a place and
   of a budget (1.12 step 4) byte for byte the value bytes of line.write_line; step_pos (3.8
   create) as create_step; step_order (3.8 move) as move_step, for every (n, from, before) up to
   n = 6.  Every allocation failing in turn leaves the buffer as it was.  Rows:
     minutes V WANT
     put PLACE DAY PART NOW SAME WANT          (PLACE/WANT "-" or "day/part/start/at")
     start PLACE START WANT                    (START -1 clears)
     place_json PLACE HEX, budget_json B0,..,B6 HEX
     step_pos POS,POS,.. WANT
     step_order N FROM BEFORE WANT             (WANT "-" or the new order as indices)
     hand_order N HAND SELF BEFORE WANT        3.6 drop_on_day (HAND "1" per card in the hand
                                               list, "-" for none; WANT "-" or the new hand
                                               list as card indices, N for the task) */
// covers: 1.12, 3.3, 3.6, 3.7, 3.8, 3.9
#include "buf.h"
#include "day.h"
#include "newvalue.h"
#include "vec.h"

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

static wp_place parse_place(const vec_file *v, const char *text)
{
    wp_place p;
    memset(&p, 0, sizeof p);
    p.start = -1;
    if (strcmp(text, "-") == 0)
        return p;
    char day[11];
    int part, start;
    long long at;
    if (sscanf(text, "%10[^/]/%d/%d/%lld", day, &part, &start, &at) != 4 ||
        !wp_day_parse((const uint8_t *)day, 10, &p.day))
        vec_die("%s:%ld: bad place %s", v->path, v->number, text);
    p.on_day = true;
    p.part = part;
    p.start = start;
    p.at = at;
    return p;
}

static bool place_is(const wp_place *a, const wp_place *b)
{
    return a->on_day == b->on_day && (!a->on_day || wp_day_compare(a->day, b->day) == 0) &&
           a->part == b->part && a->start == b->start && a->at == b->at;
}

static void show(char out[64], const wp_place *p)
{
    char day[11] = "-";
    if (p->on_day)
        wp_day_format(p->day, day);
    snprintf(out, 64, "%s/%d/%d/%lld", day, p->part, p->start, (long long)p->at);
}

static uint8_t *unhex(const char *s, size_t *len)
{
    size_t n = strlen(s);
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

/* The JSON of a place or a budget appended to a buffer that already holds "xy", against the
   bytes in `hex`; and with every allocation failing in turn. */
typedef wp_err (*json_fn)(wp_buf *out, const void *value);

static wp_err place_fn(wp_buf *out, const void *value)
{
    return wp_newvalue_place_json(out, value);
}

static wp_err budget_fn(wp_buf *out, const void *value)
{
    return wp_newvalue_budget_json(out, value);
}

static void check_json(const vec_file *v, const char *rule, json_fn fn, const void *value,
                       const char *hex)
{
    size_t len;
    uint8_t *want = unhex(hex, &len);
    wp_buf out;
    wp_buf_init(&out);
    wp_buf_append_str(&out, "xy");
    wp_err e = fn(&out, value);
    vec_check(e == WP_ERR_OK && out.len == 2 + len && memcmp(out.data, "xy", 2) == 0 &&
                  memcmp(out.data + 2, want, len) == 0,
              v, rule, "json is %.*s, want %.*s", (int)(out.len > 2 ? out.len - 2 : 0),
              (const char *)out.data + 2, (int)len, (const char *)want);
    wp_buf_free(&out);
    for (long n = 0; n < 12; n++) {
        wp_buf b;
        wp_buf_init(&b);
        wp_buf_append_str(&b, "xy");
        size_t before = b.len;
        wp_buf_fail_after(n);
        e = fn(&b, value);
        wp_buf_fail_after(-1);
        if (e == WP_ERR_NO_MEMORY) {
            vec_check(b.len == before && memcmp(b.data, "xy", 2) == 0, v, rule,
                      "allocation %ld failing changed the buffer", n);
            wp_buf_free(&b);
            continue;
        }
        vec_check(e == WP_ERR_OK && b.len == 2 + len, v, rule, "allocation %ld failing: error %d",
                  n, (int)e);
        wp_buf_free(&b);
        break;
    }
    free(want);
}

static void run_put(const vec_file *v)
{
    wp_place place = parse_place(v, vec_str(v, 1));
    wp_date day;
    if (!wp_day_parse((const uint8_t *)vec_str(v, 2), 10, &day))
        vec_die("%s:%ld: bad day", v->path, v->number);
    int part = (int)vec_int(v, 3);
    int64_t now = vec_int(v, 4);
    bool want_same = vec_int(v, 5) != 0;
    bool same = !want_same;
    wp_place out;
    memset(&out, 0x5a, sizeof out);
    wp_place before = out;
    wp_newvalue_put_on_day(&place, day, part, now, &same, &out);
    vec_check(same == want_same, v, "3.6", "same is %d, want %d", same, want_same);
    if (want_same) {
        vec_check(memcmp(&out, &before, sizeof out) == 0, v, "3.6", "out written when same");
    } else {
        wp_place want = parse_place(v, vec_str(v, 6));
        char got[64], w[64];
        show(got, &out);
        show(w, &want);
        vec_check(place_is(&out, &want), v, "3.6", "place is %s, want %s", got, w);
    }
}

int main(int argc, char **argv)
{
    vec_file v;
    vec_open(&v, vec_path(argc, argv, "newvalue.tsv"));
    while (vec_next(&v)) {
        const char *kind = vec_str(&v, 0);
        if (strcmp(kind, "minutes") == 0) {
            long long got = wp_newvalue_minutes(vec_int(&v, 1));
            vec_check(got == vec_int(&v, 2), &v, "3.3", "minutes(%s) is %lld, want %s",
                      vec_str(&v, 1), got, vec_str(&v, 2));
        } else if (strcmp(kind, "put") == 0) {
            run_put(&v);
        } else if (strcmp(kind, "start") == 0) {
            wp_place place = parse_place(&v, vec_str(&v, 1));
            wp_place want = parse_place(&v, vec_str(&v, 3));
            wp_place got = wp_newvalue_start(&place, (int)vec_int(&v, 2));
            char g[64], w[64];
            show(g, &got);
            show(w, &want);
            vec_check(place_is(&got, &want), &v, "3.7", "start %s on %s gives %s, want %s",
                      vec_str(&v, 2), vec_str(&v, 1), g, w);
        } else if (strcmp(kind, "place_json") == 0) {
            wp_place place = parse_place(&v, vec_str(&v, 1));
            check_json(&v, "1.12", place_fn, &place, vec_str(&v, 2));
        } else if (strcmp(kind, "budget_json") == 0) {
            int b[7];
            char *copy = dup_text(vec_str(&v, 1)), *f[8];
            if (split(copy, ',', f, 8) != 7)
                vec_die("%s:%ld: bad budget", v.path, v.number);
            for (int i = 0; i < 7; i++)
                b[i] = atoi(f[i]);
            free(copy);
            check_json(&v, "3.9", budget_fn, b, vec_str(&v, 2));
        } else if (strcmp(kind, "step_pos") == 0) {
            int64_t pos[16];
            size_t n = 0;
            if (strcmp(vec_str(&v, 1), "-") != 0) {
                char *copy = dup_text(vec_str(&v, 1)), *f[16];
                n = (size_t)split(copy, ',', f, 16);
                for (size_t i = 0; i < n; i++)
                    pos[i] = strtoll(f[i], NULL, 10);
                free(copy);
            }
            int64_t got = wp_newvalue_step_pos(n ? pos : NULL, n);
            vec_check(got == vec_int(&v, 2), &v, "3.8", "step pos of [%s] is %lld, want %s",
                      vec_str(&v, 1), (long long)got, vec_str(&v, 2));
        } else if (strcmp(kind, "step_order") == 0) {
            size_t n = (size_t)vec_int(&v, 1), from = (size_t)vec_int(&v, 2),
                   before = (size_t)vec_int(&v, 3);
            size_t order[8];
            for (size_t i = 0; i < 8; i++)
                order[i] = 99;
            bool moved = wp_newvalue_step_order(n, from, before, order);
            const char *want = vec_str(&v, 4);
            if (strcmp(want, "-") == 0) {
                vec_check(!moved, &v, "3.8", "moving %zu before %zu of %zu changed the order", from,
                          before, n);
            } else {
                char got[64] = "";
                size_t len = 0;
                for (size_t i = 0; moved && i < n; i++)
                    len += (size_t)snprintf(got + len, sizeof got - len, "%s%zu", i ? "," : "",
                                            order[i]);
                vec_check(moved && strcmp(got, want) == 0, &v, "3.8",
                          "moving %zu before %zu of %zu gives %s (moved %d), want %s", from, before,
                          n, got, moved, want);
            }
        } else if (strcmp(kind, "hand_order") == 0) {
            size_t n = (size_t)vec_int(&v, 1), self = (size_t)vec_int(&v, 3),
                   before = (size_t)vec_int(&v, 4);
            const char *bits = vec_str(&v, 2);
            bool hand[8] = {false};
            size_t order[9];
            size_t count = 0;
            if (n > 7 || (n > 0 && strlen(bits) != n))
                vec_die("%s:%ld: bad hand_order row", v.path, v.number);
            for (size_t i = 0; i < n; i++)
                hand[i] = bits[i] == '1';
            for (size_t i = 0; i < 9; i++)
                order[i] = 99;
            bool changed = wp_newvalue_hand_order(n, hand, self, before, order, &count);
            const char *want = vec_str(&v, 5);
            if (strcmp(want, "-") == 0) {
                vec_check(!changed, &v, "3.6", "a drop before %zu of %zu (self %zu, %s) changed",
                          before, n, self, bits);
            } else {
                char got[64] = "";
                size_t len = 0;
                for (size_t i = 0; changed && i < count; i++)
                    len += (size_t)snprintf(got + len, sizeof got - len, "%s%zu", i ? "," : "",
                                            order[i]);
                vec_check(changed && strcmp(got, want) == 0, &v, "3.6",
                          "a drop before %zu of %zu (self %zu, %s) gives %s, want %s", before, n,
                          self, bits, got, want);
            }
        } else {
            vec_die("%s:%ld: unknown row kind %s", v.path, v.number, kind);
        }
    }
    /* CONV-4: the buffer's first growth failing at every position of the budget text: the error
       is reported and the buffer is as it was (the padding puts the growth at each byte). */
    static const int budget[7] = {10, 20, 30, 40, 50, 60, 70};
    static const char budget_text[] = "[10,20,30,40,50,60,70]";
    bool grew = false;
    for (size_t pad = 0; pad < 140; pad++) {
        wp_buf b;
        wp_buf_init(&b);
        for (size_t i = 0; i < pad; i++)
            if (wp_buf_append_byte(&b, 'x') != WP_ERR_OK)
                vec_die("out of memory");
        wp_buf_fail_after(0);
        wp_err e = wp_newvalue_budget_json(&b, budget);
        wp_buf_fail_after(-1);
        if (e == WP_ERR_OK) {
            vec_check(b.len == pad + sizeof budget_text - 1 &&
                          memcmp(b.data + pad, budget_text, sizeof budget_text - 1) == 0,
                      NULL, "1.12", "budget text after %zu bytes differs", pad);
        } else {
            grew = true;
            vec_check(e == WP_ERR_NO_MEMORY && b.len == pad, NULL, "CONV-4",
                      "budget_json after %zu bytes: error %d, length %zu", pad, (int)e, b.len);
        }
        wp_buf_free(&b);
    }
    vec_check(grew, NULL, "CONV-4", "the budget text never needed to grow the buffer");
    return vec_done("newvalue");
}
