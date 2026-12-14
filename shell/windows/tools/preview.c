/* A preview of the Windows shell's layout on Linux, for comparing with
   the design without a Windows machine: lays out the stub core's screens
   with ui.c, as the app does, and draws the display list with cairo and
   the bundled fonts (FreeType), close to what render.cpp draws with
   Direct2D and DirectWrite.  A development aid, not a check: text shaping
   and anti-aliasing differ a little from Windows.

     preview OUT_DIR [FONT_DIR]     writes OUT_DIR/01-day.png ...
*/
#define _POSIX_C_SOURCE 200809L
#include "drag.h"
#include "icons.h"
#include "ui.h"
#include "waypoint.h"

#include <cairo-ft.h>
#include <cairo.h>
#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_MULTIPLE_MASTERS_H

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif
static int W = 1280, H = 900;

static FT_Library ft;
static cairo_font_face_t *faces[WPW_F_COUNT];

static void load_fonts(const char *dir)
{
    FT_Init_FreeType(&ft);
    for (int f = 0; f < WPW_F_COUNT; f++) {
        char path[512];
        snprintf(path, sizeof path, "%s/%s.ttf", dir, WPW_FONTS[f].family);
        FT_Face face;
        if (FT_New_Face(ft, path, 0, &face) != 0) {
            fprintf(stderr, "preview: cannot load %s\n", path);
            exit(1);
        }
        FT_MM_Var *mm = NULL;
        if (FT_Get_MM_Var(face, &mm) == 0) {
            FT_Fixed coords[8];
            for (FT_UInt a = 0; a < mm->num_axis && a < 8; a++) {
                FT_ULong tag = mm->axis[a].tag;
                coords[a] = mm->axis[a].def;
                if (tag == FT_MAKE_TAG('w', 'g', 'h', 't')) {
                    coords[a] = (FT_Fixed)WPW_FONTS[f].weight << 16;
                } else if (tag == FT_MAKE_TAG('o', 'p', 's', 'z')) {
                    coords[a] = (FT_Fixed)(WPW_FONTS[f].size * 65536.0f);
                } else if (tag == FT_MAKE_TAG('W', 'O', 'N', 'K')) {
                    coords[a] = 0;
                }
            }
            FT_Set_Var_Design_Coordinates(face, mm->num_axis < 8 ? mm->num_axis : 8, coords);
            FT_Done_MM_Var(ft, mm);
        }
        faces[f] = cairo_ft_font_face_create_for_ft_face(face, 0);
    }
}

static cairo_t *scratch;

static void use_font(cairo_t *c, wpw_font f)
{
    cairo_set_font_face(c, faces[f]);
    cairo_set_font_size(c, WPW_FONTS[f].size);
}

static char *upper_copy(const char *s, bool upper)
{
    char *t = strdup(s);
    for (char *p = t; upper && *p; p++) {
        if (*p >= 'a' && *p <= 'z') {
            *p = (char)(*p - 32);
        }
    }
    return t;
}

/* Width of one line, letter spacing included. */
static float line_width(cairo_t *c, wpw_font f, const char *text, bool upper)
{
    use_font(c, f);
    char *t = upper_copy(text, upper);
    cairo_text_extents_t e;
    cairo_text_extents(c, t, &e);
    float w = (float)e.x_advance;
    if (WPW_FONTS[f].tracking > 0) {
        size_t chars = 0;
        for (const char *p = t; *p; p++) {
            chars += ((unsigned char)*p & 0xC0) != 0x80;
        }
        w += WPW_FONTS[f].tracking * WPW_FONTS[f].size * (float)chars;
    }
    free(t);
    return w;
}

/* Greedy word wrap: calls `each` per line; returns the line count. */
static int wrap(cairo_t *c, wpw_font f, const char *text, float width,
                void (*each)(void *arg, const char *line, int n), void *arg)
{
    char *t = strdup(text);
    char line[1024] = "";
    int lines = 0;
    for (char *word = strtok(t, " "); word != NULL; word = strtok(NULL, " ")) {
        char trial[1024];
        snprintf(trial, sizeof trial, "%s%s%s", line, line[0] ? " " : "", word);
        if (line[0] && line_width(c, f, trial, false) > width) {
            if (each) {
                each(arg, line, lines);
            }
            lines++;
            snprintf(line, sizeof line, "%s", word);
        } else {
            snprintf(line, sizeof line, "%s", trial);
        }
    }
    if (line[0] || lines == 0) {
        if (each) {
            each(arg, line, lines);
        }
        lines++;
    }
    free(t);
    return lines;
}

static float m_width(void *ctx, wpw_font f, const char *text)
{
    (void)ctx;
    return line_width(scratch, f, text, WPW_FONTS[f].tracking > 0);
}

static float m_height(void *ctx, wpw_font f, const char *text, float w)
{
    (void)ctx;
    return (float)wrap(scratch, f, text, w, NULL, NULL) * WPW_FONTS[f].line;
}

static void colour(cairo_t *c, wpw_colour k, bool dark)
{
    uint32_t v = WPW_THEME[dark][k];
    cairo_set_source_rgb(c, ((v >> 16) & 255) / 255.0, ((v >> 8) & 255) / 255.0, (v & 255) / 255.0);
}

static void rounded(cairo_t *c, wpw_rect r, float rad)
{
    if (rad > r.w / 2) {
        rad = r.w / 2;
    }
    if (rad > r.h / 2) {
        rad = r.h / 2;
    }
    if (rad <= 0) {
        cairo_rectangle(c, r.x, r.y, r.w, r.h);
        return;
    }
    cairo_new_sub_path(c);
    cairo_arc(c, r.x + r.w - rad, r.y + rad, rad, -M_PI / 2, 0);
    cairo_arc(c, r.x + r.w - rad, r.y + r.h - rad, rad, 0, M_PI / 2);
    cairo_arc(c, r.x + rad, r.y + r.h - rad, rad, M_PI / 2, M_PI);
    cairo_arc(c, r.x + rad, r.y + rad, rad, M_PI, 3 * M_PI / 2);
    cairo_close_path(c);
}

/* One line of text at (x, baseline y), letter-spaced when the font is. */
static void show(cairo_t *c, wpw_font f, const char *t, float x, float y)
{
    float track = WPW_FONTS[f].tracking * WPW_FONTS[f].size;
    if (track <= 0) {
        cairo_move_to(c, x, y);
        cairo_show_text(c, t);
        return;
    }
    char one[8];
    for (const char *p = t; *p;) {
        size_t n = 1;
        while ((p[n] & 0xC0) == 0x80) {
            n++;
        }
        memcpy(one, p, n);
        one[n] = 0;
        cairo_move_to(c, x, y);
        cairo_show_text(c, one);
        cairo_text_extents_t e;
        cairo_text_extents(c, one, &e);
        x += (float)e.x_advance + track;
        p += n;
    }
}

typedef struct text_ctx {
    cairo_t *c;
    const wpw_op *o;
    float ascent;
} text_ctx;

static void draw_line(void *arg, const char *line, int n)
{
    text_ctx *t = arg;
    const wpw_op *o = t->o;
    float lh = WPW_FONTS[o->font].line;
    float w = line_width(t->c, o->font, line, false);
    float x = o->r.x;
    if (o->flags & WPW_TEXT_CENTER) {
        x += (o->r.w - w) / 2;
    } else if (o->flags & WPW_TEXT_RIGHT) {
        x += o->r.w - w;
    }
    float y = o->r.y + (float)n * lh + (lh + t->ascent * 0.72f) / 2;
    show(t->c, o->font, line, x, y);
}

static void draw_text(cairo_t *c, const wpw_op *o)
{
    use_font(c, o->font);
    cairo_font_extents_t fe;
    cairo_font_extents(c, &fe);
    text_ctx t = {c, o, (float)fe.ascent};
    char *s = upper_copy(o->text, (o->flags & WPW_TEXT_UPPER) != 0);
    cairo_save(c);
    cairo_rectangle(c, o->r.x, o->r.y, o->r.w, o->r.h);
    cairo_clip(c);
    float lh = WPW_FONTS[o->font].line;
    if (o->flags & WPW_TEXT_WRAP) {
        wrap(c, o->font, s, o->r.w, draw_line, &t);
    } else {
        /* One line, centred in the box, cut with an ellipsis. */
        if (line_width(c, o->font, s, false) > o->r.w) {
            size_t n = strlen(s);
            char *cut = malloc(n + 4);
            while (n > 0) {
                n--;
                while (n > 0 && ((unsigned char)s[n] & 0xC0) == 0x80) {
                    n--;
                }
                snprintf(cut, n + 4, "%.*s\xE2\x80\xA6", (int)n, s);
                if (line_width(c, o->font, cut, false) <= o->r.w) {
                    break;
                }
            }
            free(s);
            s = cut;
        }
        wpw_op centred = *o;
        centred.r.y = o->r.y + (o->r.h - lh) / 2;
        t.o = &centred;
        draw_line(&t, s, 0);
        float w = line_width(c, o->font, s, false);
        float x = o->r.x;
        if (o->flags & WPW_TEXT_CENTER) {
            x += (o->r.w - w) / 2;
        } else if (o->flags & WPW_TEXT_RIGHT) {
            x += o->r.w - w;
        }
        float mid = centred.r.y + lh / 2;
        if (o->flags & WPW_TEXT_STRIKE) {
            cairo_rectangle(c, x, mid, w, 1);
            cairo_fill(c);
        }
        if (o->flags & WPW_TEXT_UNDERLINE) {
            cairo_rectangle(c, x, mid + WPW_FONTS[o->font].size * 0.55f, w, 1);
            cairo_fill(c);
        }
    }
    cairo_restore(c);
    free(s);
}

static void p_move(void *c, float x, float y)
{
    cairo_move_to(c, x, y);
}
static void p_line(void *c, float x, float y)
{
    cairo_line_to(c, x, y);
}
static void p_cubic(void *c, float a, float b, float d, float e, float x, float y)
{
    cairo_curve_to(c, a, b, d, e, x, y);
}
static void p_close(void *c)
{
    cairo_close_path(c);
}

/* An SVG arc as cairo arcs (endpoint to centre parametrisation). */
static void p_arc(void *ctx, float rx, float ry, float rot, bool large, bool sweep, float x2,
                  float y2)
{
    cairo_t *c = ctx;
    double x1, y1;
    cairo_get_current_point(c, &x1, &y1);
    (void)rot;
    if (rx == 0 || ry == 0) {
        cairo_line_to(c, x2, y2);
        return;
    }
    double dx = (x1 - x2) / 2, dy = (y1 - y2) / 2;
    double r = rx; /* the icons use circular arcs */
    double d2 = dx * dx + dy * dy;
    if (d2 > r * r) {
        r = sqrt(d2);
    }
    double q = sqrt(fmax(0, (r * r - d2) / d2));
    if (large == sweep) {
        q = -q;
    }
    double cx = (x1 + x2) / 2 - q * dy, cy = (y1 + y2) / 2 + q * dx;
    double a1 = atan2(y1 - cy, x1 - cx), a2 = atan2(y2 - cy, x2 - cx);
    if (sweep) {
        cairo_arc(c, cx, cy, r, a1, a2);
    } else {
        cairo_arc_negative(c, cx, cy, r, a1, a2);
    }
}

static void draw(const wpw_layout *l, bool dark, const char *path)
{
    cairo_surface_t *s = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, W, H);
    cairo_t *c = cairo_create(s);
    colour(c, WPW_C_BG, dark);
    cairo_paint(c);
    int clips = 0;
    for (size_t i = 0; i < l->op_count; i++) {
        const wpw_op *o = &l->ops[i];
        colour(c, o->colour, dark);
        switch (o->kind) {
        case WPW_OP_FILL:
            rounded(c, o->r, o->radius);
            cairo_fill(c);
            break;
        case WPW_OP_STROKE: {
            float in = o->width / 2;
            wpw_rect r = {o->r.x + in, o->r.y + in, o->r.w - 2 * in, o->r.h - 2 * in};
            rounded(c, r, o->radius > in ? o->radius - in : 0);
            cairo_set_line_width(c, o->width);
            double dash[2] = {4, 3};
            cairo_set_dash(c, dash, o->dashed ? 2 : 0, 0);
            cairo_stroke(c);
            cairo_set_dash(c, NULL, 0, 0);
            break;
        }
        case WPW_OP_LINE:
            cairo_move_to(c, o->r.x + 0.5, o->r.y + 0.5);
            cairo_line_to(c, o->r.x + o->r.w + 0.5, o->r.y + o->r.h + 0.5);
            cairo_set_line_width(c, o->width);
            cairo_stroke(c);
            break;
        case WPW_OP_TEXT:
            draw_text(c, o);
            break;
        case WPW_OP_ICON: {
            cairo_save(c);
            cairo_translate(c, o->r.x, o->r.y);
            cairo_scale(c, o->r.w / 24.0, o->r.w / 24.0);
            wpw_path_sink sink = {c, p_move, p_line, p_cubic, p_arc, p_close};
            cairo_new_path(c);
            wpw_svg_path(wpw_icon_path(o->text), &sink);
            cairo_restore(c);
            cairo_set_line_width(c, o->width);
            cairo_set_line_cap(c, CAIRO_LINE_CAP_ROUND);
            cairo_set_line_join(c, CAIRO_LINE_JOIN_ROUND);
            cairo_stroke(c);
            break;
        }
        case WPW_OP_CLIP:
            cairo_save(c);
            cairo_rectangle(c, o->r.x, o->r.y, o->r.w, o->r.h);
            cairo_clip(c);
            clips++;
            break;
        case WPW_OP_UNCLIP:
            if (clips > 0) {
                cairo_restore(c);
                clips--;
            }
            break;
        }
    }
    while (clips-- > 0) {
        cairo_restore(c);
    }
    cairo_surface_write_to_png(s, path);
    cairo_destroy(c);
    cairo_surface_destroy(s);
}

static int64_t now_ms(void *ctx)
{
    (void)ctx;
    return 1796601600000;
}

static void today(void *ctx, int *y, int *m, int *d)
{
    (void)ctx;
    *y = 2026;
    *m = 12;
    *d = 7;
}

static int64_t today_start(void *ctx)
{
    (void)ctx;
    return 1796601600000 - 12 * 3600000; /* 2026-12-07 00:00 UTC; now is noon */
}

static bool lock(void *ctx)
{
    (void)ctx;
    return true;
}

int main(int argc, char **argv)
{
    if (argc < 2) {
        fprintf(stderr, "usage: preview OUT_DIR [FONT_DIR]\n");
        return 2;
    }
    load_fonts(argc > 2 ? argv[2] : "shell/windows/fonts");
    cairo_surface_t *ss = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 4, 4);
    scratch = cairo_create(ss);
    wpw_measure m = {NULL, m_height, m_width};

    wp_host host;
    memset(&host, 0, sizeof host);
    host.clock.now_ms = now_ms;
    host.clock.local_date = today;
    host.clock.today_start_ms = today_start;
    host.private_storage.take_lock = lock;
    host.private_storage.default_folder = "C:\\Users\\davy\\AppData\\Local\\Waypoint\\logs";
    host.private_storage.cache_path = ":memory:";
    wp_core *core = NULL;
    if (wp_open(&host, &core) != WP_OK) {
        return 1;
    }
    wpw_layout l;
    wpw_layout_init(&l);
    wpw_ui_state st;
    memset(&st, 0, sizeof st);
    st.sidebar = true;
    snprintf(st.last_day.text, sizeof st.last_day.text, "%s", "2026-12-07");
    const char *names[] = {"day",      "task",     "panel",      "todo",
                           "settings", "day-dark", "three-dark", "agenda"};
    for (int step = 0; step < 8; step++) {
        const wp_screen *s = wp_screen_now(core);
        if (step == 1) {
            for (int p = WP_PART_COUNT - 1; p >= 0; p--) {
                if (s->days[0].parts[p].card_count > 0) {
                    wp_open_task(core, s->days[0].parts[p].cards[0].task);
                }
            }
        } else if (step == 2) {
            wp_open_panel(core, s->days[0].day);
        } else if (step == 3) {
            wp_show_view(core, WP_VIEW_TODO);
        } else if (step == 4) {
            wp_show_view(core, WP_VIEW_SETTINGS);
        } else if (step == 5) {
            wp_show_view(core, WP_VIEW_DAY);
        }
        if (step == 6) {
            wp_set_day_count(core, WPW_THREE_DAYS);
        } else if (step == 7) {
            wp_set_day_count(core, WPW_AGENDA_DAYS);
        }
        s = wp_screen_now(core);
        st.dark = step == 5 || step == 6;
        st.days_view = step == 6 ? WPW_DAYS_THREE : step == 7 ? WPW_DAYS_AGENDA : WPW_DAYS_ONE;
        wpw_layout_build(&l, s, &st, W, H, &m);
        char path[512];
        snprintf(path, sizeof path, "%s/%02d-%s.png", argv[1], step + 1, names[step]);
        draw(&l, st.dark, path);
        printf("preview: wrote %s\n", path);
    }
    /* A drag in progress (drag.h): a card over another part, and a step
       over its new place. */
    wp_show_view(core, WP_VIEW_DAY);
    for (int step = 0; step < 2; step++) {
        const wp_screen *s = wp_screen_now(core);
        st.dark = false;
        wpw_layout_build(&l, s, &st, W, H, &m);
        const wpw_drag_source *src = NULL;
        for (size_t i = 0; i < l.source_count && src == NULL; i++) {
            if (l.sources[i].step == (step == 1)) {
                src = &l.sources[i];
            }
        }
        if (src == NULL) {
            break;
        }
        float x = src->r.x + src->r.w / 2, y = src->r.y + src->r.h / 2;
        wpw_drag_press(&st.drag, &l, x, y);
        if (step == 0) {
            const wpw_drop *to = &l.drops[l.drop_count - 1];
            wpw_drag_move(&st.drag, to->r.x + to->r.w / 2 + 30, to->r.y + 50, WPW_DRAG_DISTANCE);
        } else {
            wpw_drag_move(&st.drag, x - 40, y + 2.6f * (src->whole.h + 6), WPW_DRAG_DISTANCE);
        }
        wpw_drag_overlay(&l, &st.drag);
        char path[512];
        snprintf(path, sizeof path, "%s/%02d-drag-%s.png", argv[1], 9 + step,
                 step == 0 ? "card" : "step");
        draw(&l, false, path);
        printf("preview: wrote %s\n", path);
        wpw_drag_cancel(&st.drag);
        /* Then the task view of a task with steps. */
        for (int p = 0; step == 0 && p < WP_PART_COUNT; p++) {
            for (size_t i = 0; i < s->days[0].parts[p].card_count; i++) {
                wp_open_task(core, s->days[0].parts[p].cards[i].task);
                if (wp_screen_now(core)->step_count > 1) {
                    p = WP_PART_COUNT;
                    break;
                }
            }
        }
    }
    /* The task view of the task with steps, with each of its menus open,
       then the "+" between two cards on hover and its field once clicked. */
    {
        static const char *const menus[6] = {"task-steps", "menu-icon", "menu-time",
                                             "menu-date",  "menu-prio", "menu-repeat"};
        st.days_view = WPW_DAYS_ONE;
        for (int k = 0; k < 6; k++) {
            st.menu = k;
            const wp_screen *s = wp_screen_now(core);
            wpw_layout_build(&l, s, &st, W, H, &m);
            char path[512];
            snprintf(path, sizeof path, "%s/%02d-%s.png", argv[1], 11 + k, menus[k]);
            draw(&l, false, path);
            printf("preview: wrote %s\n", path);
        }
        st.menu = WPW_MENU_NONE;
        const wp_screen *s = wp_screen_now(core);
        wp_close_task(core, s->task != NULL ? s->task->task : (wp_id){{0}});
        s = wp_screen_now(core);
        wpw_layout_build(&l, s, &st, W, H, &m);
        size_t b = 0;
        int part = -1;
        for (int p = 0; p < WP_PART_COUNT && part < 0; p++) {
            if (s->days[0].parts[p].card_count >= 2) {
                part = p;
                b += 1;
            } else {
                b += s->days[0].parts[p].card_count + 1;
            }
        }
        if (part >= 0 && b < l.band_count) {
            st.hover = true;
            st.hover_x = l.bands[b].x + l.bands[b].w / 2;
            st.hover_y = l.bands[b].y + l.bands[b].h / 2;
            wpw_layout_build(&l, s, &st, W, H, &m);
            char path[512];
            snprintf(path, sizeof path, "%s/16-hover-plus.png", argv[1]);
            draw(&l, false, path);
            printf("preview: wrote %s\n", path);
            st.hover = false;
            st.inserting = true;
            st.insert_index = part;
            st.insert_has_before = true;
            st.insert_before = s->days[0].parts[part].cards[1].task;
            wpw_layout_build(&l, s, &st, W, H, &m);
            snprintf(path, sizeof path, "%s/17-insert-field.png", argv[1]);
            draw(&l, false, path);
            printf("preview: wrote %s\n", path);
            st.inserting = false;
        }
    }
    /* The mouse over a To-do card: its "Today" and delete. */
    {
        wp_show_view(core, WP_VIEW_DAY);
        const wp_screen *s = wp_screen_now(core);
        if (s->group_count > 0) {
            st.dark = false;
            st.days_view = WPW_DAYS_ONE;
            st.todo_hovering = true;
            st.todo_hover = s->groups[0].cards[0].task;
            wpw_layout_build(&l, s, &st, W, H, &m);
            char path[512];
            snprintf(path, sizeof path, "%s/18-todo-hover.png", argv[1]);
            draw(&l, false, path);
            printf("preview: wrote %s\n", path);
            st.todo_hovering = false;
            /* A To-do task ticked: in "Done", folded, then open. */
            wp_tick(core, s->groups[s->group_count - 1].cards[0].task);
            s = wp_screen_now(core);
            st.todo_folded = WPW_TODO_FOLDED_AT_START;
            wpw_layout_build(&l, s, &st, W, H, &m);
            snprintf(path, sizeof path, "%s/19-todo-done-folded.png", argv[1]);
            draw(&l, false, path);
            st.todo_folded = 0;
            wpw_layout_build(&l, s, &st, W, H, &m);
            snprintf(path, sizeof path, "%s/20-todo-done-open.png", argv[1]);
            draw(&l, false, path);
            printf("preview: wrote 19, 20\n");
        }
    }
    /* Steps on cards (10.7): every card with steps unfolded; then the
       task view of one with the icon menu of its first step open. */
    {
        const wp_screen *s = wp_screen_now(core);
        wp_id first;
        memset(&first, 0, sizeof first);
        for (int p = 0; p < WP_PART_COUNT; p++) {
            for (size_t i = 0; i < s->days[0].parts[p].card_count; i++) {
                const wp_card *k = &s->days[0].parts[p].cards[i];
                if (k->fold == WP_FOLD_FOLDED) {
                    first = k->task;
                    wp_unfold_steps(core, k->task);
                    s = wp_screen_now(core);
                }
            }
        }
        s = wp_screen_now(core);
        wpw_layout_build(&l, s, &st, W, H, &m);
        char path[512];
        snprintf(path, sizeof path, "%s/18-steps-on-cards.png", argv[1]);
        draw(&l, false, path);
        printf("preview: wrote %s\n", path);
        if (first.text[0] != '\0') {
            wp_open_task(core, first);
            s = wp_screen_now(core);
            if (s->task != NULL && s->step_count > 0) {
                st.menu = WPW_MENU_STEP_ICON;
                st.menu_step = s->steps[0].step;
                wpw_layout_build(&l, s, &st, W, H, &m);
                snprintf(path, sizeof path, "%s/19-step-icon-menu.png", argv[1]);
                draw(&l, false, path);
                printf("preview: wrote %s\n", path);
                st.menu = WPW_MENU_NONE;
            }
            wp_close_task(core, first);
        }
    }
    /* WPW_PREVIEW_WIDTHS="400,640,900": the 3-days board and the Day view
       at each of those window widths (fit.h, the narrow top bar). */
    const char *widths = getenv("WPW_PREVIEW_WIDTHS");
    wp_show_view(core, WP_VIEW_DAY);
    if (wp_screen_now(core)->task != NULL) {
        wp_close_task(core, wp_screen_now(core)->task->task);
    }
    for (const char *p = widths; p != NULL && *p != 0;) {
        int w = atoi(p);
        for (int v = 0; v < 3 && w > 0; v++) {
            W = w;
            st.dark = false;
            st.days_view = v;
            st.drawer = false;
            const wp_screen *s = wp_screen_now(core);
            wpw_layout_build(&l, s, &st, (float)W, (float)H, &m);
            char path[512];
            snprintf(path, sizeof path, "%s/w%04d-%s.png", argv[1], w,
                     v == 0   ? "day"
                     : v == 1 ? "three"
                              : "agenda");
            draw(&l, false, path);
            printf("preview: wrote %s\n", path);
        }
        p = strchr(p, ',');
        p = p != NULL ? p + 1 : NULL;
    }
    W = 1280;
    wpw_layout_free(&l);
    wp_close(core);
    return 0;
}
