// covers: 1.1, 1.7, 1.8
/* Sync between two devices, end to end through the public API (spec 1.1,
   1.7, 1.8; STACK.md: the sync tool is not part of Waypoint).  Two installs
   run on C fakes of their own; between steps this test plays the sync
   tool: it copies every file of one device's folder into the other's,
   whole, as Syncthing does.  The devices see each other's work only after
   a read pass (wp_folder_changed, or the 30-second pass that Android leans
   on), and two devices that have seen the same files show the same lists.

   The deeper checks of the store under sync (torn lines, conflict copies
   with faults, clock skew, many devices) are the simulator's "store-shared"
   kind (harness/sim) and the store's own checks; this one is the smoke test
   that the pieces join up the way a person uses them.

   sync_test [VECTOR_DIR]  (the vectors are not used) */
#include "vec.h"

#include <inttypes.h>

#include "fakes.h"
#include "waypoint.h"

#define ROOT "/private/logs"

/* Every check here is of 1.1, 1.7 and 1.8 together: a line reaches the other device. */
#define CHECK(ok, ...) vec_check((ok), NULL, "1.1 1.7 1.8", __VA_ARGS__)

typedef struct device {
    wp_fake fake;
    wp_core *core;
    const char *name;
    char log[32]; /* the own log, "<install id>.log" */
} device;

static void open_device(device *d, const char *name, uint8_t id_byte, uint64_t seed)
{
    const uint8_t id[8] = {0, 0, 0, 0, 0, 0, 0, id_byte};
    d->name = name;
    snprintf(d->log, sizeof d->log, "00000000000000%02x.log", id_byte);
    wp_fake_init(&d->fake, ":memory:", seed);
    wp_fake_force(&d->fake, id, sizeof id);
    d->core = NULL;
    wp_status s = wp_open(wp_fake_host(&d->fake), &d->core);
    if (s != WP_OK || !d->core)
        vec_die("%s: wp_open gave status %d", name, (int)s);
    if (wp_show_view(d->core, WP_VIEW_TODO) != WP_OK)
        vec_die("%s: wp_show_view(To-do) failed", name);
}

static void close_device(device *d)
{
    wp_close(d->core);
    wp_fake_free(&d->fake);
}

/* The sync tool: `from`'s own log, whole, in place of the file of that
   name in `to`'s folder.  Only the device that writes a log has its newest
   version, so that is where the tool takes it from (a real tool sends the
   newer version the same way; with one writer per file there is no
   conflict). */
static void copy_files(device *from, device *to)
{
    wp_fake_folder *src = wp_fake_folder_find(&from->fake, ROOT);
    const wp_fake_file *f = src ? wp_fake_file_find(src, from->log) : NULL;
    if (!f || !f->exists)
        vec_die("%s has no own log %s", from->name, from->log);
    wp_fake_deliver(wp_fake_mkdir(&to->fake, ROOT), f->name, f->data, f->len);
}

static void sync_both(device *a, device *b)
{
    copy_files(a, b);
    copy_files(b, a);
}

static void time_passes(device *d, int64_t ms)
{
    d->fake.now_ms += ms;
}

static const wp_screen *screen(device *d)
{
    const wp_screen *s = wp_screen_now(d->core);
    if (!s)
        vec_die("%s: no screen", d->name);
    return s;
}

/* The card titled `title` in the To-do list, and its group's priority
   (-1: "Done"); NULL when there is none. */
static const wp_card *todo_card(device *d, const char *title, int *prio)
{
    const wp_screen *s = screen(d);
    for (size_t g = 0; g < s->group_count; g++)
        for (size_t c = 0; c < s->groups[g].card_count; c++)
            if (strcmp(s->groups[g].cards[c].title, title) == 0) {
                if (prio)
                    *prio = s->groups[g].prio;
                return &s->groups[g].cards[c];
            }
    return NULL;
}

static size_t todo_count(device *d)
{
    const wp_screen *s = screen(d);
    size_t n = 0;
    for (size_t g = 0; g < s->group_count; g++)
        n += s->groups[g].card_count;
    return n;
}

/* The To-do list as one line of text: groups and titles in order. */
static void todo_text(device *d, char *out, size_t cap)
{
    const wp_screen *s = screen(d);
    size_t n = 0;
    out[0] = '\0';
    for (size_t g = 0; g < s->group_count; g++) {
        n += (size_t)snprintf(out + n, n < cap ? cap - n : 0, "[%s]", s->groups[g].heading);
        for (size_t c = 0; c < s->groups[g].card_count; c++)
            n += (size_t)snprintf(out + n, n < cap ? cap - n : 0, " %s%s",
                                  s->groups[g].cards[c].title,
                                  s->groups[g].cards[c].ticked ? "(ticked)" : "");
    }
    if (n >= cap)
        vec_die("%s: To-do list longer than %zu bytes", d->name, cap);
}

static void add_todo(device *d, const char *title)
{
    const wp_field f = {WP_FIELD_CREATE_TODO, {{0}}, 0};
    if (wp_field_changed(d->core, f, title, NULL) != WP_OK || wp_field_enter(d->core, f) != WP_OK)
        vec_die("%s: adding \"%s\" failed", d->name, title);
}

static void rename_task(device *d, wp_id task, const char *title)
{
    const wp_field f = {WP_FIELD_TITLE, {{0}}, 0};
    if (wp_open_task(d->core, task) != WP_OK ||
        wp_field_changed(d->core, f, title, NULL) != WP_OK || wp_field_enter(d->core, f) != WP_OK ||
        wp_close_task(d->core, task) != WP_OK)
        vec_die("%s: renaming to \"%s\" failed", d->name, title);
}

static void same_lists(device *a, device *b, const char *when)
{
    static char ta[8192], tb[8192];
    todo_text(a, ta, sizeof ta);
    todo_text(b, tb, sizeof tb);
    CHECK(strcmp(ta, tb) == 0, "%s: the devices differ\n  %s: %s\n  %s: %s", when, a->name, ta,
          b->name, tb);
}

/* A task added on one device shows on the other after a sync and a read
   pass, and not before the read pass. */
static void test_added_task_arrives(void)
{
    device a, b;
    open_device(&a, "laptop", 0xab, 7);
    open_device(&b, "phone", 0xbb, 9);

    add_todo(&a, "Buy milk");
    CHECK(todo_card(&a, "Buy milk", NULL) != NULL, "laptop shows its own new task");
    CHECK(todo_card(&b, "Buy milk", NULL) == NULL, "phone cannot know it yet");

    sync_both(&a, &b);
    CHECK(wp_folder_changed(b.core) == WP_OK, "phone: read pass after the sync");
    CHECK(todo_card(&b, "Buy milk", NULL) != NULL, "phone shows the laptop's task");
    same_lists(&a, &b, "after one task");

    close_device(&a);
    close_device(&b);
}

/* With no file-change signal (Android before it watches the folder), the
   30-second pass picks the lines up. */
static void test_thirty_second_pass(void)
{
    device a, b;
    open_device(&a, "laptop", 0xab, 7);
    open_device(&b, "phone", 0xbb, 9);

    add_todo(&b, "Call the dentist");
    sync_both(&a, &b);
    time_passes(&a, 30000);
    CHECK(wp_thirty_seconds_passed(a.core) == WP_OK, "laptop: 30-second pass");
    CHECK(todo_card(&a, "Call the dentist", NULL) != NULL, "laptop shows the phone's task");

    close_device(&a);
    close_device(&b);
}

/* Both devices work while apart; after a sync each shows both sides' work,
   in the same order. */
static void test_work_apart_then_meet(void)
{
    device a, b;
    open_device(&a, "laptop", 0xab, 7);
    open_device(&b, "phone", 0xbb, 9);

    add_todo(&a, "Write report");
    time_passes(&b, 1000);
    add_todo(&b, "Water plants");
    time_passes(&a, 2000);
    add_todo(&a, "Book train");

    sync_both(&a, &b);
    CHECK(wp_folder_changed(a.core) == WP_OK, "laptop: read pass");
    CHECK(wp_folder_changed(b.core) == WP_OK, "phone: read pass");
    CHECK(todo_count(&a) == 3, "laptop shows 3 tasks, not %zu", todo_count(&a));
    same_lists(&a, &b, "after working apart");

    close_device(&a);
    close_device(&b);
}

/* A tick on the phone moves the task to "Done" on the laptop. */
static void test_tick_arrives(void)
{
    device a, b;
    open_device(&a, "laptop", 0xab, 7);
    open_device(&b, "phone", 0xbb, 9);

    add_todo(&a, "Pay rent");
    sync_both(&a, &b);
    CHECK(wp_folder_changed(b.core) == WP_OK, "phone: read pass");
    const wp_card *c = todo_card(&b, "Pay rent", NULL);
    if (!c)
        vec_die("phone does not show the task");
    time_passes(&b, 5000);
    CHECK(wp_tick(b.core, c->task) == WP_OK, "phone: tick");

    sync_both(&a, &b);
    CHECK(wp_folder_changed(a.core) == WP_OK, "laptop: read pass");
    int prio = 0;
    c = todo_card(&a, "Pay rent", &prio);
    CHECK(c != NULL && c->ticked && prio == -1, "laptop shows the task ticked, under Done");
    same_lists(&a, &b, "after the tick");

    close_device(&a);
    close_device(&b);
}

/* Both devices rename the same task while apart: after a sync they agree
   on one of the two titles (spec 1.7 orders the lines the same way on
   every device). */
static void test_same_task_renamed_on_both(void)
{
    device a, b;
    open_device(&a, "laptop", 0xab, 7);
    open_device(&b, "phone", 0xbb, 9);

    add_todo(&a, "Milk");
    sync_both(&a, &b);
    CHECK(wp_folder_changed(b.core) == WP_OK, "phone: read pass");
    const wp_card *c = todo_card(&a, "Milk", NULL);
    if (!c)
        vec_die("laptop does not show the task");
    const wp_id task = c->task;

    time_passes(&a, 1000);
    rename_task(&a, task, "Oat milk");
    time_passes(&b, 2000);
    rename_task(&b, task, "Soy milk");

    sync_both(&a, &b);
    CHECK(wp_folder_changed(a.core) == WP_OK, "laptop: read pass");
    CHECK(wp_folder_changed(b.core) == WP_OK, "phone: read pass");
    CHECK(todo_count(&a) == 1, "still one task, not %zu", todo_count(&a));
    CHECK(todo_card(&a, "Oat milk", NULL) != NULL || todo_card(&a, "Soy milk", NULL) != NULL,
          "laptop shows one of the two titles");
    same_lists(&a, &b, "after renaming on both");

    close_device(&a);
    close_device(&b);
}

/* A conflict copy the sync tool made (1.1: <16 hex>.sync-conflict-....log)
   is read like any log. */
static void test_conflict_copy_is_read(void)
{
    device a, b;
    open_device(&a, "laptop", 0xab, 7);
    open_device(&b, "phone", 0xbb, 9);

    add_todo(&b, "Fix bike");
    wp_fake_folder *src = wp_fake_folder_find(&b.fake, ROOT);
    const wp_fake_file *own = src ? wp_fake_file_find(src, b.log) : NULL;
    if (!own || !own->exists)
        vec_die("phone has no own log");
    wp_fake_deliver(wp_fake_mkdir(&a.fake, ROOT),
                    "00000000000000bb.sync-conflict-20261212-063000-ABCDEFG.log", own->data,
                    own->len);
    CHECK(wp_folder_changed(a.core) == WP_OK, "laptop: read pass");
    CHECK(todo_card(&a, "Fix bike", NULL) != NULL, "laptop shows the task of the conflict copy");

    close_device(&a);
    close_device(&b);
}

int main(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    test_added_task_arrives();
    test_thirty_second_pass();
    test_work_apart_then_meet();
    test_tick_arrives();
    test_same_task_renamed_on_both();
    test_conflict_copy_is_read();
    return vec_done("sync");
}
