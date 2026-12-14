#include "icons.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

typedef struct icon {
    const char *name;
    const char *d;
} icon;

static const icon ICONS[] = {
    /* spec 10.6 */
    {"task", "M5 5h14v14H5zM9 12l2 2 4-4"},
    {"code", "M8 7l-5 5 5 5M16 7l5 5-5 5"},
    {"cards", "M4 8h12v12H4zM8 8V4h12v12h-4"},
    {"ask", "M12 17v.01M9 9a3 3 0 1 1 4.5 2.6c-1 .6-1.5 1.2-1.5 2.4"},
    {"run", "M3 12h4l3-7 4 14 3-7h4"},
    {"home", "M4 11l8-7 8 7M6 9.5V20h12V9.5M10 20v-5h4v5"},
    {"mail", "M3 6h18v12H3zM3 7l9 6 9-6"},
    {"phone", "M7 3h10v18H7zM11 18h2"},
    {"shop", "M5 8h14l-1 12H6zM9 8a3 3 0 0 1 6 0"},
    {"book", "M5 4h11a3 3 0 0 1 3 3v13H8a3 3 0 0 1-3-3zM5 17a3 3 0 0 1 3-3h11"},
    {"health", "M12 20C7 17 4 13 4 9a4 4 0 0 1 8-1 4 4 0 0 1 8 1c0 4-3 8-8 11z"},
    {"people", "M9 11a3 3 0 1 0 0-6 3 3 0 0 0 0 6zM3 20a6 6 0 0 1 12 0M16 5a3 3 0 0 1 0 6M18 14a5 "
               "5 0 0 1 3 6"},
    /* The shell's marks (Desktop.dc.html) */
    {"check", "M5 12l5 5 9-10"},
    {"plus", "M12 5v14M5 12h14"},
    {"clock", "M12 7v5l3 2M21 12a9 9 0 1 1-18 0 9 9 0 0 1 18 0z"},
    {"sunrise", "M3 18h18M7 18a5 5 0 0 1 10 0M12 6v3M5 10l2 2M19 10l-2 2"},
    {"sun", "M12 8a4 4 0 1 0 0 8 4 4 0 0 0 0-8zM12 2v2M12 20v2M2 12h2M20 12h2M5 5l1.5 1.5M17.5 "
            "17.5L19 19M19 5l-1.5 1.5M6.5 17.5L5 19"},
    {"moon", "M20 14A8 8 0 1 1 10 4a6 6 0 0 0 10 10z"},
    {"x", "M6 6l12 12M18 6L6 18"},
    /* A card of a repeating task (Davy's reference). */
    {"repeat", "M17 3l3 3-3 3M4 11V9a3 3 0 0 1 3-3h13M7 21l-3-3 3-3M20 13v2a3 3 0 0 1-3 3H4"},
    {"trash", "M4 7h16M10 11v6M14 11v6M6 7l1 13h10l1-13M9 7V4h6v3"}, /* delete a To-do card */
    {"prio-high", "M12 7l5 9H7zM12 9l3.5 6h-7z"},
    {"prio-medium", "M12 9a3 3 0 1 0 0 6 3 3 0 0 0 0-6zM12 11a1 1 0 1 0 0 2 1 1 0 0 0 0-2z"},
    {"prio-low", "M12 17l5-9H7zM12 15l3.5-6h-7z"},
    {"side", "M4 5h16v14H4zM9 5v14"},
    {"sliders", "M4 6h9M17 6h3M13 4v4M4 12h3M11 12h9M7 10v4M4 18h11M19 18h1M15 16v4"},
    {"left", "M15 6l-6 6 6 6"},
    {"right", "M9 6l6 6-6 6"},
    {"down", "M6 9l6 6 6-6"},
    {"up", "M6 15l6-6 6 6"}, /* an open To-do group's chevron */
    {"refresh", "M20 11a8 8 0 0 0-14.9-3M4 4v4h4M4 13a8 8 0 0 0 14.9 3M20 20v-4h-4"}, /* 4.5 */
    {"grip", "M9 6v.01M15 6v.01M9 12v.01M15 12v.01M9 18v.01M15 18v.01"}, /* drag a step (3.8) */
};

const char *wpw_icon_path(const char *name)
{
    if (name != NULL) {
        for (size_t i = 0; i < sizeof ICONS / sizeof ICONS[0]; i++) {
            if (strcmp(ICONS[i].name, name) == 0) {
                return ICONS[i].d;
            }
        }
    }
    return ICONS[0].d;
}

typedef struct reader {
    const char *p;
} reader;

static void space(reader *r)
{
    while (*r->p == ' ' || *r->p == ',' || *r->p == '\n' || *r->p == '\t') {
        r->p++;
    }
}

static bool number(reader *r, float *out)
{
    space(r);
    const char *start = r->p;
    const char *q = r->p;
    if (*q == '-' || *q == '+') {
        q++;
    }
    bool digits = false;
    while (isdigit((unsigned char)*q)) {
        q++;
        digits = true;
    }
    if (*q == '.') {
        q++;
        while (isdigit((unsigned char)*q)) {
            q++;
            digits = true;
        }
    }
    if (!digits) {
        return false;
    }
    /* strtof would also read "1e5", "inf" and a second ".": the length is
       decided above, strtof only converts it. */
    char buf[32];
    size_t n = (size_t)(q - start);
    if (n >= sizeof buf) {
        return false;
    }
    memcpy(buf, start, n);
    buf[n] = '\0';
    *out = strtof(buf, NULL);
    r->p = q;
    return true;
}

static bool flag(reader *r, bool *out)
{
    space(r);
    if (*r->p != '0' && *r->p != '1') {
        return false;
    }
    *out = *r->p == '1';
    r->p++;
    return true;
}

static bool more(reader *r)
{
    space(r);
    char ch = *r->p;
    return ch == '-' || ch == '+' || ch == '.' || isdigit((unsigned char)ch);
}

bool wpw_svg_path(const char *d, const wpw_path_sink *s)
{
    reader r = {d};
    float cx = 0, cy = 0, sx = 0, sy = 0;
    char cmd = 0;
    for (;;) {
        space(&r);
        if (*r.p == '\0') {
            return true;
        }
        if (isalpha((unsigned char)*r.p)) {
            cmd = *r.p++;
        } else if (cmd == 0 || !more(&r)) {
            return false;
        }
        /* After an M, further pairs are lines (SVG). */
        bool rel = islower((unsigned char)cmd) != 0;
        float ox = rel ? cx : 0, oy = rel ? cy : 0;
        float a, b, c2, d2, e, f;
        bool large, sweep;
        switch (cmd) {
        case 'M':
        case 'm':
            if (!number(&r, &a) || !number(&r, &b)) {
                return false;
            }
            cx = ox + a;
            cy = oy + b;
            sx = cx;
            sy = cy;
            s->move(s->ctx, cx, cy);
            cmd = rel ? 'l' : 'L';
            break;
        case 'L':
        case 'l':
            if (!number(&r, &a) || !number(&r, &b)) {
                return false;
            }
            cx = ox + a;
            cy = oy + b;
            s->line(s->ctx, cx, cy);
            break;
        case 'H':
        case 'h':
            if (!number(&r, &a)) {
                return false;
            }
            cx = ox + a;
            s->line(s->ctx, cx, cy);
            break;
        case 'V':
        case 'v':
            if (!number(&r, &a)) {
                return false;
            }
            cy = oy + a;
            s->line(s->ctx, cx, cy);
            break;
        case 'C':
        case 'c':
            if (!number(&r, &a) || !number(&r, &b) || !number(&r, &c2) || !number(&r, &d2) ||
                !number(&r, &e) || !number(&r, &f)) {
                return false;
            }
            s->cubic(s->ctx, ox + a, oy + b, ox + c2, oy + d2, ox + e, oy + f);
            cx = ox + e;
            cy = oy + f;
            break;
        case 'A':
        case 'a':
            if (!number(&r, &a) || !number(&r, &b) || !number(&r, &c2) || !flag(&r, &large) ||
                !flag(&r, &sweep) || !number(&r, &e) || !number(&r, &f)) {
                return false;
            }
            s->arc(s->ctx, a, b, c2, large, sweep, ox + e, oy + f);
            cx = ox + e;
            cy = oy + f;
            break;
        case 'Z':
        case 'z':
            s->close(s->ctx);
            cx = sx;
            cy = sy;
            cmd = 0;
            break;
        default:
            return false;
        }
    }
}
