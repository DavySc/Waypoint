/* The screen copy owns everything it points to: the source can be freed
   and overwritten while the copy is read (snapshot.h). */
#include "check.h"
#include "fake_host.h"
#include "snapshot.h"

#include <string.h>

/* Every pointer of the copy must point into its own block. */
static void inside(const wpw_snapshot *s, const void *p, size_t block)
{
    if (p != NULL) {
        CHECK((const char *)p >= (const char *)s && (const char *)p < (const char *)s + block);
    }
}

int main(void)
{
    /* The stub's screens: each view, with the task view and the panel. */
    wp_host host = fake_host();
    wp_core *core = NULL;
    CHECK(wp_open(&host, &core) == WP_OK);
    for (int round = 0; round < 4; round++) {
        if (round == 1) {
            wp_open_task(core, wp_screen_now(core)->days[0].parts[2].cards[0].task);
        } else if (round == 2) {
            wp_set_day_count(core, WP_DAYS_MAX);
            wp_open_panel(core, wp_screen_now(core)->days[0].day);
        } else if (round == 3) {
            wp_show_view(core, WP_VIEW_TODO);
        }
        const wp_screen *src = wp_screen_now(core);
        wpw_snapshot *snap = wpw_snapshot_copy(src, 7);
        CHECK(snap != NULL);
        if (snap == NULL) {
            continue;
        }
        CHECK(snap->seq == 7 && snap->status == WP_OK);
        const wp_screen *s = &snap->screen;
        CHECK(s->view == src->view);
        /* Compare, then let the core overwrite its screen and compare again. */
        char date[64] = "";
        if (s->days[0].date != NULL) {
            snprintf(date, sizeof date, "%s", s->days[0].date);
            CHECK(strcmp(s->days[0].date, src->days[0].date) == 0 &&
                  s->days[0].date != src->days[0].date);
        }
        size_t cards = 0;
        for (int p = 0; p < WP_PART_COUNT; p++) {
            CHECK(s->days[0].parts[p].card_count == src->days[0].parts[p].card_count);
            for (size_t i = 0; i < s->days[0].parts[p].card_count; i++) {
                const wp_card *a = &s->days[0].parts[p].cards[i],
                              *b = &src->days[0].parts[p].cards[i];
                CHECK(a != b && strcmp(a->title, b->title) == 0 && a->title != b->title);
                CHECK(a->text_count == b->text_count);
                for (size_t t = 0; t < a->text_count; t++) {
                    CHECK(strcmp(a->texts[t].text, b->texts[t].text) == 0);
                }
                cards++;
            }
        }
        for (size_t g = 0; g < s->group_count; g++) {
            CHECK(strcmp(s->groups[g].heading, src->groups[g].heading) == 0);
            CHECK(s->groups[g].card_count == src->groups[g].card_count);
            cards += s->groups[g].card_count;
        }
        CHECK(cards > 0);
        CHECK((s->task == NULL) == (src->task == NULL));
        if (s->task != NULL) {
            CHECK(strcmp(s->task->title, src->task->title) == 0);
            CHECK(s->step_count == src->step_count && s->step_count == 3);
            CHECK(strcmp(s->steps[2].title.content, src->steps[2].title.content) == 0);
        }
        CHECK(s->offer_count == src->offer_count);
        for (size_t i = 0; i < s->offer_count; i++) {
            CHECK(strcmp(s->offers[i].lines[0].text, src->offers[i].lines[0].text) == 0);
        }

        /* The core reuses its memory at the next call: the copy keeps. */
        wp_show_next_day(core);
        wp_screen_now(core);
        wp_show_previous_day(core);
        if (round == 3) {
            wp_show_view(core, WP_VIEW_TODO);
        }
        if (date[0] != '\0') {
            CHECK(strcmp(s->days[0].date, date) == 0);
        }
        /* Pointers into the block (ASan also checks every read above). */
        inside(snap, s->days[0].date, 1 << 20);
        inside(snap, s->groups, 1 << 20);
        inside(snap, s->task, 1 << 20);
        wpw_snapshot_free(snap);
        if (round == 2) {
            wp_close_panel(core);
        }
    }
    wp_close(core);

    /* An empty screen, and the exit screen. */
    wp_screen empty;
    memset(&empty, 0, sizeof empty);
    wpw_snapshot *e = wpw_snapshot_copy(&empty, 0);
    CHECK(e != NULL && e->screen.groups == NULL && e->screen.task == NULL);
    CHECK(e != NULL && e->watch_folder == NULL);
    wpw_snapshot_free(e);
    /* An unfolded card's steps (10.7) and their titles are copied too. */
    char title[] = "outline";
    char step_icon[] = "home";
    wp_card_step step = {{"s0000000000000001"}, title, true, step_icon};
    wp_card card;
    memset(&card, 0, sizeof card);
    card.title = "Frames";
    card.fold = WP_FOLD_UNFOLDED;
    card.steps = &step;
    card.step_count = 1;
    empty.days[0].parts[1].cards = &card;
    empty.days[0].parts[1].card_count = 1;
    empty.day_count = 1;
    e = wpw_snapshot_copy(&empty, 0);
    title[0] = 'X';
    step_icon[0] = 'X';
    const wp_card *copied = e != NULL ? &e->screen.days[0].parts[1].cards[0] : NULL;
    CHECK(copied != NULL && copied->fold == WP_FOLD_UNFOLDED && copied->step_count == 1);
    if (copied != NULL && copied->step_count == 1) {
        CHECK(copied->steps != &step && copied->steps[0].ticked);
        CHECK(strcmp(copied->steps[0].title, "outline") == 0 && copied->steps[0].title != title);
        CHECK(strcmp(copied->steps[0].step.text, "s0000000000000001") == 0);
        CHECK(strcmp(copied->steps[0].icon, "home") == 0 && copied->steps[0].icon != step_icon);
        inside(e, copied->steps, 1 << 20);
        inside(e, copied->steps[0].title, 1 << 20);
        inside(e, copied->steps[0].icon, 1 << 20);
    }
    wpw_snapshot_free(e);
    memset(&empty, 0, sizeof empty);
    /* 1.15: this device, the device lines and the conflict copies are copied. */
    char me[] = "This device: Office PC";
    char line[] = "Laptop \xc2\xb7 last change today";
    char copies[] = "1 conflict copy in the folder";
    wp_device_line dev = {line};
    empty.view = WP_VIEW_SETTINGS;
    empty.this_device = me;
    empty.devices = &dev;
    empty.device_count = 1;
    empty.conflict_copies = copies;
    e = wpw_snapshot_copy(&empty, 0);
    me[0] = 'X';
    line[0] = 'X';
    copies[0] = 'X';
    dev.text = NULL;
    CHECK(e != NULL && e->screen.device_count == 1 && e->screen.devices != &dev);
    if (e != NULL && e->screen.device_count == 1) {
        CHECK(strcmp(e->screen.this_device, "This device: Office PC") == 0);
        CHECK(strcmp(e->screen.devices[0].text, "Laptop \xc2\xb7 last change today") == 0);
        CHECK(strcmp(e->screen.conflict_copies, "1 conflict copy in the folder") == 0);
        inside(e, e->screen.this_device, 1 << 20);
        inside(e, e->screen.devices, 1 << 20);
        inside(e, e->screen.devices[0].text, 1 << 20);
        inside(e, e->screen.conflict_copies, 1 << 20);
    }
    wpw_snapshot_free(e);
    memset(&empty, 0, sizeof empty);
    /* The folder to watch lives in the block: the caller's text may go. */
    char folder[] = "D:\\Sync\\Waypoint";
    e = wpw_snapshot_copy_watch(&empty, 1, folder);
    folder[0] = 'X';
    CHECK(e != NULL && e->watch_folder != NULL &&
          strcmp(e->watch_folder, "D:\\Sync\\Waypoint") == 0);
    CHECK(e != NULL && (const char *)e < e->watch_folder);
    wpw_snapshot_free(e);
    wpw_snapshot *x = wpw_snapshot_exit(WP_EXIT_NO_LOCAL_DATA, "Cannot open local data", 3);
    CHECK(x != NULL && x->status == WP_EXIT_NO_LOCAL_DATA && x->seq == 3);
    CHECK(x != NULL && strcmp(x->exit_message, "Cannot open local data") == 0);
    wpw_snapshot_free(x);
    x = wpw_snapshot_exit(WP_EXIT_ALREADY_RUNNING, NULL, 0);
    CHECK(x != NULL && x->exit_message == NULL);
    wpw_snapshot_free(x);
    wpw_snapshot_free(NULL);
    CHECK_DONE();
}
