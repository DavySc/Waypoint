#include "core_thread.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define THIRTY_SECONDS 30000

/* Enter in the field of a "+" between two cards (ui.h): 3.2 creates the
   task at the end of its part, then 3.6 drops it before the card the "+"
   was over.  The drop is in the task's own part of its own day, so it
   writes only `pos` and leaves no undo offer (7.1).  The new task is the
   card of that part that was not there before. */
static wp_status create_before(wp_core *core, const wpw_action *a)
{
    int d = a->field.index / WP_PART_COUNT, p = a->field.index % WP_PART_COUNT;
    const wp_screen *s = wp_screen_now(core);
    if (s == NULL || s->view != WP_VIEW_DAY || d < 0 || (size_t)d >= s->day_count ||
        a->field.index < 0) {
        return wp_field_enter(core, a->field);
    }
    wp_day day = s->days[d].day;
    size_t n = s->days[d].parts[p].card_count;
    wp_id *old = malloc((n + 1) * sizeof *old);
    if (old == NULL) {
        return WP_NO_MEMORY;
    }
    for (size_t i = 0; i < n; i++) {
        old[i] = s->days[d].parts[p].cards[i].task;
    }
    wp_status st = wp_field_enter(core, a->field);
    s = st == WP_OK ? wp_screen_now(core) : NULL;
    const wp_id *made = NULL;
    size_t found = 0;
    if (s != NULL && (size_t)d < s->day_count && strcmp(s->days[d].day.text, day.text) == 0) {
        const wp_part *pt = &s->days[d].parts[p];
        for (size_t i = 0; i < pt->card_count; i++) {
            bool seen = false;
            for (size_t j = 0; j < n && !seen; j++) {
                seen = strcmp(old[j].text, pt->cards[i].task.text) == 0;
            }
            if (!seen) {
                made = &pt->cards[i].task;
                found++;
            }
        }
    }
    if (found == 1) {
        wp_id task = *made;
        st = wp_drop_on_day(core, task, day, p, &a->id2);
    }
    free(old);
    return st;
}

wp_status wpw_core_apply(wp_core *core, const wpw_action *a)
{
    switch (a->kind) {
    case WPW_ACT_FIELD_CHANGED:
        return wp_field_changed(core, a->field, a->text != NULL ? a->text : "", a->text2);
    case WPW_ACT_FIELD_ENTER:
        if (a->field.kind == WP_FIELD_CREATE_TASK && a->flag) {
            return create_before(core, a);
        }
        return wp_field_enter(core, a->field);
    case WPW_ACT_SHOW_VIEW:
        return wp_show_view(core, (wp_view)a->n);
    case WPW_ACT_PREVIOUS_DAY:
        return wp_show_previous_day(core);
    case WPW_ACT_NEXT_DAY:
        return wp_show_next_day(core);
    case WPW_ACT_TODAY:
        return wp_show_today(core);
    case WPW_ACT_OPEN_TASK:
        return wp_open_task(core, a->id);
    case WPW_ACT_CLOSE_TASK:
        return wp_close_task(core, a->id);
    case WPW_ACT_OPEN_PANEL:
        return wp_open_panel(core, a->day);
    case WPW_ACT_SET_DAY_COUNT:
        return wp_set_day_count(core, a->n);
    case WPW_ACT_CLOSE_PANEL:
        return wp_close_panel(core);
    case WPW_ACT_OPEN_NOTE:
        return wp_open_note(core, a->id, a->flag);
    case WPW_ACT_CLOSE_NOTE:
        return wp_close_note(core, a->id);
    case WPW_ACT_SET_ICON:
        return wp_set_icon(core, a->id, a->text != NULL ? a->text : "");
    case WPW_ACT_SET_PRIORITY:
        return wp_set_priority(core, a->id, a->n);
    case WPW_ACT_TICK:
        return wp_tick(core, a->id);
    case WPW_ACT_UNTICK:
        return wp_untick(core, a->id);
    case WPW_ACT_DELETE_TASK:
        return wp_delete_task(core, a->id);
    case WPW_ACT_PUT_ON_TODO:
        return wp_put_on_todo(core, a->id);
    case WPW_ACT_PUT_ON_DAY:
        return wp_put_on_day(core, a->id, a->day, a->n);
    case WPW_ACT_DROP_ON_TODO:
        return wp_drop_on_todo(core, a->id, a->flag ? &a->id2 : NULL);
    case WPW_ACT_DROP_ON_DAY:
        return wp_drop_on_day(core, a->id, a->day, a->n, a->flag ? &a->id2 : NULL);
    case WPW_ACT_SET_START:
        return wp_set_start(core, a->id, a->n);
    case WPW_ACT_CLEAR_START:
        return wp_clear_start(core, a->id);
    case WPW_ACT_TICK_STEP:
        return wp_tick_step(core, a->id);
    case WPW_ACT_UNTICK_STEP:
        return wp_untick_step(core, a->id);
    case WPW_ACT_DELETE_STEP:
        return wp_delete_step(core, a->id);
    case WPW_ACT_MOVE_STEP:
        return wp_move_step(core, a->id, a->flag ? &a->id2 : NULL);
    case WPW_ACT_CHANGE_FOLDER_TAPPED:
        return wp_change_folder_tapped(core);
    case WPW_ACT_CHANGE_FOLDER:
        return wp_change_folder(core, a->text != NULL ? a->text : "");
    case WPW_ACT_MOVE_TO_NEXT_DAY:
        return wp_move_to_next_day(core, a->id);
    case WPW_ACT_START_TIMER:
        return wp_start_timer(core, a->id);
    case WPW_ACT_STOP_TIMER:
        return wp_stop_timer(core, a->id);
    case WPW_ACT_STILL_WORKING:
        return wp_still_working(core);
    case WPW_ACT_STOP_NOW:
        return wp_stop_now(core);
    case WPW_ACT_SAVE_MINUTES_SPENT:
        return wp_save_minutes_spent(core);
    case WPW_ACT_UNDO:
        return wp_undo(core, a->id, a->undo_field, a->stamp);
    case WPW_ACT_USE_USUAL:
        return wp_use_usual(core, a->id, a->n);
    case WPW_ACT_KEEP_LENGTH:
        return wp_keep_length(core, a->id);
    case WPW_ACT_ADD_SUGGESTION:
        return wp_add_suggestion(core, a->text != NULL ? a->text : "",
                                 a->text2 != NULL ? a->text2 : "");
    case WPW_ACT_TAKE_BACK_SUGGESTION:
        return wp_take_back_suggestion(core, a->text != NULL ? a->text : "",
                                       a->text2 != NULL ? a->text2 : "");
    case WPW_ACT_SHOW_OTHER_SUGGESTIONS:
        return wp_show_other_suggestions(core);
    case WPW_ACT_FOLD_STEPS:
        return wp_fold_steps(core, a->id);
    case WPW_ACT_UNFOLD_STEPS:
        return wp_unfold_steps(core, a->id);
    case WPW_ACT_SET_STEP_ICON:
        return wp_set_step_icon(core, a->id, a->text != NULL ? a->text : "");
    case WPW_ACT_PREVIOUS_MONTH:
        return wp_show_previous_month(core);
    case WPW_ACT_NEXT_MONTH:
        return wp_show_next_month(core);
    case WPW_ACT_THIS_MONTH:
        return wp_show_this_month(core);
    case WPW_ACT_SHOW_DAY:
        return wp_show_day(core, a->day);
    case WPW_ACT_OPEN_ADD:
        return wp_open_add(core, a->flag ? &a->day : NULL, a->n);
    case WPW_ACT_ADD_SET_ICON:
        return wp_add_set_icon(core, a->text != NULL ? a->text : "");
    case WPW_ACT_ADD_SET_PRIORITY:
        return wp_add_set_priority(core, a->n);
    case WPW_ACT_ADD_PUT_ON_TODO:
        return wp_add_put_on_todo(core);
    case WPW_ACT_ADD_PUT_ON_DAY:
        return wp_add_put_on_day(core, a->day, a->n);
    case WPW_ACT_ADD_SET_START:
        return wp_add_set_start(core, a->n);
    case WPW_ACT_ADD_CLEAR_START:
        return wp_add_clear_start(core);
    case WPW_ACT_ADD_DELETE_STEP:
        return wp_add_delete_step(core, a->n);
    case WPW_ACT_ADD_SAVE:
        return wp_add_save(core);
    case WPW_ACT_ADD_CANCEL:
        return wp_add_cancel(core);
    case WPW_ACT_SAVE_TYPED_MINUTES:
        return wp_save_typed_minutes(core, a->id, a->stamp.l);
    case WPW_ACT_PUT_ON_TODAY: /* made a PUT_ON_DAY by the core thread (on_today) */
    case WPW_ACT_EXPORT:       /* carried out by the core thread (export_to) */
        break;
    case WPW_ACT_FOLDER_CHANGED:
        return wp_folder_changed(core);
    case WPW_ACT_TIME_PASSED:
        return wp_time_passed(core);
    case WPW_ACT_QUIT:
    case WPW_ACT_COUNT:
        break;
    }
    return WP_OK;
}

static bool ends(wp_status s)
{
    return s == WP_EXIT_ALREADY_RUNNING || s == WP_EXIT_NO_LOCAL_DATA || s == WP_RESTART;
}

typedef struct state {
    wpw_core_thread *t;
    wp_core *core;
    uint64_t seq;        /* last action applied */
    int64_t last_pass;   /* monotonic ms when the last read pass ended */
    int64_t next_change; /* of the last screen, core clock */
    bool ticking;        /* the last screen shows seconds (10.4) */
    int date[3];         /* local date at the last look */
    uint64_t export_seq; /* the last export (snapshot.h) */
    bool export_ok;
} state;

static int64_t min_timeout(int64_t a, int64_t b)
{
    if (a < 0) {
        return b;
    }
    if (b < 0) {
        return a;
    }
    return a < b ? a : b;
}

static void publish(state *st)
{
    const wp_screen *s = wp_screen_now(st->core);
    if (s == NULL) {
        return; /* out of memory: the UI keeps the last screen */
    }
    st->next_change = s->next_change;
    st->ticking = false;
    if (s->task != NULL && s->task->timer_display != NULL) {
        st->ticking = true;
    }
    for (size_t d = 0; d < s->day_count && !st->ticking; d++) {
        const wp_part *parts = s->days[d].parts;
        for (size_t p = 0; p < WP_PART_COUNT; p++) {
            for (size_t i = 0; i < parts[p].card_count; i++) {
                if (parts[p].cards[i].timer_display != NULL) {
                    st->ticking = true;
                }
            }
        }
    }
    const char *watch = st->t->watch_folder != NULL ? st->t->watch_folder(st->t->ctx) : NULL;
    wpw_snapshot *snap = wpw_snapshot_copy_watch(s, st->seq, watch);
    if (snap != NULL) {
        snap->export_seq = st->export_seq;
        snap->export_ok = st->export_ok;
    }
    wpw_bridge_put_screen(st->t->bridge, snap);
}

/* 12.1: the export text, written where the user chose. */
static void export_to(state *st, const wpw_action *a, uint64_t seq)
{
    if (a->kind != WPW_ACT_EXPORT) {
        return;
    }
    size_t len = 0;
    const char *text = wp_export_text(st->core, &len);
    st->export_seq = seq;
    st->export_ok = text != NULL && a->text != NULL && st->t->write_file != NULL &&
                    st->t->write_file(st->t->ctx, a->text, text, len);
}

static void read_date(state *st, int out[3])
{
    const wp_clock *c = &st->t->host.clock;
    c->local_date(c->ctx, &out[0], &out[1], &out[2]);
}

/* WPW_ACT_PUT_ON_TODAY becomes WPW_ACT_PUT_ON_DAY on today's Anytime,
   today as the host's clock reads it now. */
static void on_today(state *st, wpw_action *a)
{
    /* 3.12: "Add task" of the Month view opens the sheet on today (a day left empty). */
    bool add = a->kind == WPW_ACT_OPEN_ADD && a->flag && a->day.text[0] == '\0';
    if (a->kind != WPW_ACT_PUT_ON_TODAY && !add) {
        return;
    }
    int d[3];
    read_date(st, d);
    if (d[0] < 1970 || d[0] > 9999 || d[1] < 1 || d[1] > 12 || d[2] < 1 || d[2] > 31) {
        a->flag = false; /* the sheet: on the To-do list; a put: left as it is, does nothing */
        return;
    }
    snprintf(a->day.text, sizeof a->day.text, "%04d-%02d-%02d", d[0], d[1], d[2]);
    if (add) {
        return;
    }
    a->n = WP_PART_ANYTIME;
    a->kind = WPW_ACT_PUT_ON_DAY;
}

/* Opens the core.  False when it cannot run: an exit screen was put. */
static bool open_core(state *st)
{
    wp_status s = wp_open(&st->t->host, &st->core);
    if (s != WP_OK) {
        st->core = NULL;
        wpw_bridge_put_screen(st->t->bridge, wpw_snapshot_exit(s, wp_exit_message(s), st->seq));
        return false;
    }
    if (st->t->device_name[0] != '\0') {
        /* 1.15: not a user action; out of memory leaves it for the next start. */
        wp_status n = wp_set_device_name(st->core, st->t->device_name);
        if (ends(n)) {
            wp_close(st->core);
            st->core = NULL;
            wpw_bridge_put_screen(st->t->bridge, wpw_snapshot_exit(n, wp_exit_message(n), st->seq));
            return false;
        }
    }
    st->last_pass = wpw_monotonic_ms();
    read_date(st, st->date);
    publish(st);
    return true;
}

/* After an exit status: the core is closed; only QUIT is waited for. */
static void wait_for_quit(state *st)
{
    wpw_action a;
    uint64_t seq;
    for (;;) {
        if (wpw_bridge_next(st->t->bridge, -1, &a, &seq)) {
            bool quit = a.kind == WPW_ACT_QUIT;
            wpw_action_free(&a);
            if (quit) {
                return;
            }
        }
    }
}

/* Applies one status; false when the core is gone for good. */
static bool after(state *st, wp_status s)
{
    if (!ends(s)) {
        return true; /* WP_NO_MEMORY changed nothing; the rest is WP_OK */
    }
    wp_close(st->core);
    st->core = NULL;
    if (s == WP_RESTART) {
        return open_core(st); /* 3.10 step 3 */
    }
    wpw_bridge_put_screen(st->t->bridge, wpw_snapshot_exit(s, wp_exit_message(s), st->seq));
    return false;
}

static void run(void *arg)
{
    state st;
    memset(&st, 0, sizeof st);
    st.t = arg;
    const wp_clock *clock = &st.t->host.clock;
    if (!open_core(&st)) {
        wait_for_quit(&st);
        return;
    }
    for (;;) {
        /* One timeout per round, never negative (STYLE.md TIME-1). */
        int64_t mono = wpw_monotonic_ms();
        int64_t wall = clock->now_ms(clock->ctx);
        int64_t timeout = st.last_pass + THIRTY_SECONDS - mono;
        if (st.next_change != INT64_MAX) {
            timeout = min_timeout(timeout, st.next_change - wall);
        }
        timeout = min_timeout(timeout, st.t->ms_to_next_date(st.t->ctx));
        if (st.ticking) {
            timeout = min_timeout(timeout, 1000 - wall % 1000);
        }
        if (timeout < 0) {
            timeout = 0;
        }

        wpw_action a;
        uint64_t seq;
        bool changed = st.ticking;
        bool alive = true;
        /* Every queued action, then one screen for all of them. */
        while (alive && wpw_bridge_next(st.t->bridge, timeout, &a, &seq)) {
            timeout = 0;
            if (a.kind == WPW_ACT_QUIT) {
                wpw_action_free(&a);
                wp_close(st.core);
                return;
            }
            on_today(&st, &a);
            export_to(&st, &a, seq);
            wp_status s = wpw_core_apply(st.core, &a);
            st.seq = seq;
            if (a.kind == WPW_ACT_FOLDER_CHANGED) {
                st.last_pass = wpw_monotonic_ms();
            }
            wpw_action_free(&a);
            alive = after(&st, s);
            changed = true;
        }

        mono = wpw_monotonic_ms();
        wall = clock->now_ms(clock->ctx);
        if (alive && mono - st.last_pass >= THIRTY_SECONDS) {
            alive = after(&st, wp_thirty_seconds_passed(st.core));
            st.last_pass = wpw_monotonic_ms();
            changed = true;
        }
        int date[3];
        if (alive) {
            read_date(&st, date);
        }
        if (alive && (wall >= st.next_change || memcmp(date, st.date, sizeof date) != 0)) {
            memcpy(st.date, date, sizeof date);
            alive = after(&st, wp_time_passed(st.core));
            changed = true;
        }
        if (!alive) {
            wait_for_quit(&st);
            return;
        }
        if (changed) {
            publish(&st);
        }
    }
}

bool wpw_core_thread_start(wpw_core_thread *t)
{
    return wpw_thread_start(&t->thread, run, t);
}

void wpw_core_thread_join(wpw_core_thread *t)
{
    wpw_thread_join(t->thread);
}
