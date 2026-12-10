/* Every icon's path parses whole, starts with a move and stays on the
   24 x 24 grid; the number reader takes SVG's compact forms. */
#include "check.h"
#include "icons.h"

#include <string.h>

typedef struct rec {
    int moves, lines, cubics, arcs, closes;
    float lo, hi;
    float x[16], y[16];
    int n;
} rec;

static void pt(rec *r, float x, float y)
{
    r->lo = x < r->lo ? x : r->lo;
    r->lo = y < r->lo ? y : r->lo;
    r->hi = x > r->hi ? x : r->hi;
    r->hi = y > r->hi ? y : r->hi;
    if (r->n < 16) {
        r->x[r->n] = x;
        r->y[r->n] = y;
        r->n++;
    }
}

static void mv(void *c, float x, float y)
{
    ((rec *)c)->moves++;
    pt(c, x, y);
}

static void ln(void *c, float x, float y)
{
    ((rec *)c)->lines++;
    pt(c, x, y);
}

static void cu(void *c, float a, float b, float d, float e, float x, float y)
{
    (void)a, (void)b, (void)d, (void)e;
    ((rec *)c)->cubics++;
    pt(c, x, y);
}

static void ar(void *c, float rx, float ry, float rot, bool large, bool sweep, float x, float y)
{
    (void)rx, (void)ry, (void)rot, (void)large, (void)sweep;
    ((rec *)c)->arcs++;
    pt(c, x, y);
}

static void cl(void *c)
{
    ((rec *)c)->closes++;
}

static rec parse(const char *d, bool *ok)
{
    rec r;
    memset(&r, 0, sizeof r);
    r.lo = 1e9f;
    r.hi = -1e9f;
    wpw_path_sink s = {&r, mv, ln, cu, ar, cl};
    *ok = wpw_svg_path(d, &s);
    return r;
}

int main(void)
{
    const char *names[] = {"task", "code", "cards",  "ask",    "run",   "home", "mail",  "phone",
                           "shop", "book", "health", "people", "check", "plus", "clock", "sunrise",
                           "sun",  "moon", "x",      "left",   "right", "down", "grip"};
    for (size_t i = 0; i < sizeof names / sizeof names[0]; i++) {
        const char *d = wpw_icon_path(names[i]);
        bool ok;
        rec r = parse(d, &ok);
        if (!ok || r.moves < 1 || r.lo < 0 || r.hi > 24) {
            fprintf(stderr, "icon %s\n", names[i]);
        }
        CHECK(ok && r.moves >= 1 && r.lo >= 0 && r.hi <= 24);
        CHECK(d[0] == 'M');
    }
    /* 10.6: an unknown name is drawn as task. */
    CHECK(wpw_icon_path("nonsense") == wpw_icon_path("task"));
    CHECK(wpw_icon_path(NULL) == wpw_icon_path("task"));

    bool ok;
    /* Relative moves, H/V, implicit lines after M, compact numbers. */
    rec r = parse("M4 8h16v11H4zM9 8V5h6v3", &ok);
    CHECK(ok && r.moves == 2 && r.lines == 6 && r.closes == 1);
    CHECK(r.x[1] == 20 && r.y[1] == 8 && r.x[2] == 20 && r.y[2] == 19);
    r = parse("M3 12h4l3-7 4 14 3-7h4", &ok);
    CHECK(ok && r.lines == 5 && r.x[2] == 10 && r.y[2] == 5 && r.x[3] == 14 && r.y[3] == 19);
    r = parse("M12 17v.01", &ok);
    CHECK(ok && r.lines == 1 && r.y[1] > 17.0f && r.y[1] < 17.02f);
    r = parse("M9 9a3 3 0 1 1 4.5 2.6c-1 .6-1.5 1.2-1.5 2.4", &ok);
    CHECK(ok && r.arcs == 1 && r.cubics == 1);
    CHECK(r.x[1] == 13.5f && r.y[1] > 11.59f && r.y[1] < 11.61f);
    CHECK(r.x[2] == 12.0f && r.y[2] > 13.99f && r.y[2] < 14.01f);
    r = parse("M1 1 2 2 3 3", &ok);
    CHECK(ok && r.moves == 1 && r.lines == 2);
    /* What it does not understand. */
    parse("M1", &ok);
    CHECK(!ok);
    parse("Q1 1 2 2", &ok);
    CHECK(!ok);
    parse("12 12", &ok);
    CHECK(!ok);
    parse("M1 1a1 1 0 2 1 3 3", &ok);
    CHECK(!ok);
    parse("M1e5 1", &ok);
    CHECK(!ok);
    parse("", &ok);
    CHECK(ok);
    CHECK_DONE();
}
