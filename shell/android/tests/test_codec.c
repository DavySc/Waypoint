/*
 * The screen codec (screen_codec.c) against tests/golden/screen.bin, the
 * file the Kotlin unit test decodes (app/src/test, ScreenCodecTest.kt).
 * The screen below and the values that test expects change together.
 *   test_codec DIR           check DIR/screen.bin and DIR/exit.bin
 *   test_codec DIR --write   write them
 */
#include "check.h"
#include "screen_codec.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static wp_id id(const char *s)
{
    wp_id i;
    memset(&i, 0, sizeof i);
    snprintf(i.text, sizeof i.text, "%s", s);
    return i;
}

static wp_card card(const char *task, const char *icon, const char *title)
{
    wp_card c;
    memset(&c, 0, sizeof c);
    c.task = id(task);
    c.icon = icon;
    c.title = title;
    return c;
}

static wp_input in(const char *content, bool enabled)
{
    return (wp_input){content, enabled};
}

/* A screen that uses every field, with text past U+FFFF. */
static void build(wp_screen *s, wp_card *morning, wp_card *todo, wp_group *group, wp_step *steps,
                  wp_offer *offer)
{
    memset(s, 0, sizeof *s);
    s->view = WP_VIEW_DAY;
    s->banner = NULL;
    s->can_edit = true;
    static const char *const HEADINGS[WP_PART_COUNT] = {"Anytime", "Morning", "Afternoon",
                                                        "Evening"};
    /* Three days shown (the golden file's screen). */
    enum { DAYS = 3 };
    static const char *const WEEKDAYS[DAYS] = {"Monday", "Tuesday", "Wednesday"};
    static const char *const DATES[DAYS] = {"7 December 2026", "8 December 2026",
                                            "9 December 2026"};
    s->day_count = DAYS;
    for (int d = 0; d < DAYS; d++) {
        wp_shown_day *sd = &s->days[d];
        snprintf(sd->day.text, sizeof sd->day.text, "2026-12-%02d", 7 + d);
        sd->weekday = WEEKDAYS[d];
        sd->date = DATES[d];
        sd->day_line = d == 0 ? (wp_text){"40 min over", WP_COLOUR_AMBER, true}
                              : (wp_text){"5 h 30 min free", WP_COLOUR_PLAIN, false};
        for (int p = 0; p < WP_PART_COUNT; p++) {
            sd->parts[p].heading = HEADINGS[p];
            sd->parts[p].create = in(d == 0 && p == 1 ? "Ru" : "", true);
        }
    }
    morning[0] = card("t00000000000000a1", "run", "Run \xF0\x9F\x8F\x83 caf\xC3\xA9");
    morning[0].ticked = true;
    morning[0].priority = "High";
    morning[0].texts[0] = (wp_text){"09:00", WP_COLOUR_PLAIN, false};
    morning[0].texts[1] = (wp_text){"45 min", WP_COLOUR_PLAIN, false};
    morning[0].texts[2] = (wp_text){"usually 50", WP_COLOUR_AMBER, true};
    morning[0].text_count = 3;
    morning[0].timer = WP_TIMER_STOP;
    morning[0].timer_display = "12:05";
    morning[0].length_undo = (wp_undo_offer){"Changed from 30 min \xC2\xB7 Undo",
                                             id("t00000000000000a1"),
                                             WP_UNDO_LENGTH,
                                             {1765100000000LL, 3, "0123456789abcdef"}};
    static const wp_card_step run_steps[2] = {
        {{"s00000000000000c1"}, "Warm up", true, "run"},
        {{"s00000000000000c2"}, "Intervals", false, "task"},
    };
    morning[0].fold = WP_FOLD_UNFOLDED;
    morning[0].typed_undo = (wp_undo_offer){"Saved 25 \xC2\xB7 Undo",
                                            {"g00000000000000b7"},
                                            WP_UNDO_SEGMENT,
                                            {1765100000000LL, 4, "0123456789abcdef"}};
    morning[0].steps = run_steps;
    morning[0].step_count = 2;
    morning[1] = card("t00000000000000a2", "task", "Day job");
    morning[1].timer = WP_TIMER_START;
    s->days[0].parts[1].cards = morning;
    s->days[0].parts[1].card_count = 2;
    s->days[2].parts[3].cards = &morning[1];
    s->days[2].parts[3].card_count = 1;
    s->days[1].move_undo = (wp_undo_offer){"Moved Day job to Tuesday \xC2\xB7 Undo",
                                           id("t00000000000000a2"),
                                           WP_UNDO_PLACE,
                                           {7, 1, "00112233445566ff"}};

    todo[0] = card("t00000000000000b1", "code", "Renew the domain");
    group[0] = (wp_group){"No priority", todo, 1, 0, in("x", false)};
    s->groups = group;
    s->group_count = 1;
    s->move_undo = (wp_undo_offer){
        "Moved \xC2\xB7 Undo", id("t00000000000000a2"), WP_UNDO_PLACE, {-5, 0, "fedcba9876543210"}};
    for (int b = 0; b < 7; b++) {
        s->budgets[b] = in(b == 6 ? "" : "480", true);
    }
    s->folder = "/storage/emulated/0/Waypoint";
    s->damaged_lines = "2 damaged lines";
    s->clock_warning = NULL;
    s->folder_error = "Cannot use this folder";
    s->delete_undo = (wp_undo_offer){NULL, id(""), WP_UNDO_PLACE, {0, 0, ""}};

    s->task = &morning[0];
    s->task_title = in("Run", true);
    s->task_length = in("45", true);
    s->create_step = in("", true);
    s->task_has_start_control = true;
    s->task_start = 540;
    s->typed_label = "How long did it take?";
    s->typed_minutes = (wp_input){"25", true};
    s->typed_done = 1765100000000LL;
    steps[0] = (wp_step){id("s00000000000000c1"), in("Warm up", true), true, "run"};
    steps[1] = (wp_step){id("s00000000000000c2"), in("Intervals", true), false, "task"};
    s->steps = steps;
    s->step_count = 2;

    s->panel_open = true;
    snprintf(s->panel_day.text, sizeof s->panel_day.text, "2026-12-07");
    offer[0].task = id("t00000000000000a2");
    offer[0].title = "Day job";
    offer[0].length = "3 h";
    offer[0].lines[0] = (wp_text){"Fits on Tuesday", WP_COLOUR_PLAIN, false};
    offer[0].line_count = 1;
    offer[0].primary = true;
    s->offers = offer;
    s->offer_count = 1;

    static const wp_suggestion sugs[2] = {
        {"Run the frame tests", "code", "Next step of Frames", false},
        {"Long run", "run", "Usual on Sundays", true},
    };
    s->suggestions = sugs;
    s->suggestion_count = 2;

    s->note_use = "Use 50";
    s->note_keep = "Keep 45'";
    s->note_task = id("t00000000000000a1");
    s->note_minutes = 50;
    s->note_lines[0] = (wp_text){"Last three times: 40 \u00b7 50 \u00b7 45", WP_COLOUR_GREY, false};
    s->note_lines[1] = (wp_text){"Tuesday would be 20 over", WP_COLOUR_AMBER, false};
    s->note_line_count = 2;
    s->question = "Did you forget this timer?";
    s->minutes_spent = in("12", true);
    s->next_change = INT64_MAX;

    /* 10.9, 3.12: a month of two weeks' places (the codec does not look at the view), one empty
       (past 9999-12-31 in a real one), and the add sheet with a draft step. */
    static wp_chip chips[2];
    chips[0] = (wp_chip){id("t00000000000000a1"), "run", "Run \xF0\x9F\x8F\x83", true, 1};
    chips[1] = (wp_chip){id("t00000000000000a2"), "task", "Day job", false, 3};
    static wp_month_day mdays[14];
    for (int i = 0; i < 14; i++) {
        mdays[i] = (wp_month_day){{{0}}, NULL, false, false, NULL, 0};
        if (i < 13) {
            snprintf(mdays[i].day.text, sizeof mdays[i].day.text, "2026-12-%02d", 7 + i);
            static const char *const NUMBERS[13] = {"7",  "8",  "9",  "10", "11", "12", "13",
                                                    "14", "15", "16", "17", "18", "19"};
            mdays[i].number = NUMBERS[i];
            mdays[i].in_month = true;
        }
    }
    mdays[0].today = true;
    mdays[0].chips = chips;
    mdays[0].chip_count = 2;
    snprintf(s->month.text, sizeof s->month.text, "2026-12-01");
    s->month_title = "December 2026";
    s->month_days = mdays;
    s->month_day_count = 14;
    static const wp_add_step asteps[1] = {{3, "Book \xC3\xA9"}};
    static wp_add_sheet add;
    add = (wp_add_sheet){in("Plan the trip", true),
                         "book",
                         2,
                         true,
                         {{0}},
                         "8 December 2026",
                         2,
                         780,
                         in("45", true),
                         asteps,
                         1,
                         in("", true),
                         true};
    snprintf(add.day.text, sizeof add.day.text, "2026-12-08");
    s->add = &add;

    /* 10.9 on today; 10.8: the glance (today with the running card, whose
       steps all show, and the next task; tomorrow empty). */
    s->days[0].has_next = true;
    s->days[0].next = id("t00000000000000a2");
    s->days[0].next_text = "Next: Day job";
    static wp_glance_card today[2];
    today[0] = (wp_glance_card){morning[0], 1, 540, 45};
    today[0].card.fold = WP_FOLD_NONE;
    today[1] = (wp_glance_card){morning[1], 1, -1, 180};
    snprintf(s->glance[0].day.text, sizeof s->glance[0].day.text, "2026-12-07");
    s->glance[0].weekday = "Monday";
    s->glance[0].date = "7 December 2026";
    s->glance[0].day_line = (wp_text){"40 min over", WP_COLOUR_AMBER, false};
    s->glance[0].cards = today;
    s->glance[0].card_count = 2;
    snprintf(s->glance[1].day.text, sizeof s->glance[1].day.text, "2026-12-08");
    s->glance[1].weekday = "Tuesday";
    s->glance[1].date = "8 December 2026";
    s->glance[1].day_line = (wp_text){"8 h free", WP_COLOUR_PLAIN, false};
    s->glance_count = 2;
    s->running = &today[0].card;
    s->run_start = 1765090000000LL;
    s->has_next = true;
    s->next = id("t00000000000000a2");
    /* 1.15 */
    static const wp_device_line devices[2] = {
        {"Pixel 8 \xC2\xB7 last change today"},
        {"\xF0\x9F\x98\x80 laptop \xC2\xB7 last change 3 days ago"}};
    s->this_device = "This device: Office PC";
    s->devices = devices;
    s->device_count = 2;
    s->conflict_copies = "1 conflict copy in the folder";
}

static bool same_file(const char *path, const uint8_t *bytes, size_t len, bool write)
{
    if (write) {
        FILE *f = fopen(path, "wb");
        bool ok = f != NULL && fwrite(bytes, 1, len, f) == len;
        if (f != NULL) {
            ok = fclose(f) == 0 && ok;
        }
        return ok;
    }
    FILE *f = fopen(path, "rb");
    if (f == NULL) {
        fprintf(stderr, "%s: missing (run with --write)\n", path);
        return false;
    }
    uint8_t *had = malloc(len + 1);
    size_t n = had != NULL ? fread(had, 1, len + 1, f) : 0;
    fclose(f);
    bool same = n == len && memcmp(had, bytes, len) == 0;
    free(had);
    if (!same) {
        fprintf(stderr, "%s: differs from the encoder (%zu bytes, file %zu)\n", path, len, n);
    }
    return same;
}

int main(int argc, char **argv)
{
    if (argc < 2) {
        fprintf(stderr, "usage: test_codec DIR [--write]\n");
        return 2;
    }
    bool write = argc > 2 && strcmp(argv[2], "--write") == 0;
    char path[1024];

    wp_screen s;
    wp_card morning[2], todo[1];
    wp_group group[1];
    wp_step steps[2];
    wp_offer offer[1];
    build(&s, morning, todo, group, steps, offer);

    /* Through a snapshot, as the app does. */
    wpw_snapshot *snap = wpw_snapshot_copy(&s, 42);
    CHECK(snap != NULL);
    size_t len = 0;
    uint8_t *bytes = snap != NULL ? wpa_encode_snapshot(snap, &len) : NULL;
    CHECK(bytes != NULL && len > 100);
    CHECK(bytes != NULL && bytes[0] == WPA_CODEC_VERSION);
    snprintf(path, sizeof path, "%s/screen.bin", argv[1]);
    CHECK(bytes != NULL && same_file(path, bytes, len, write));
    free(bytes);
    wpw_snapshot_free(snap);

    snap = wpw_snapshot_exit(WP_EXIT_NO_LOCAL_DATA, wp_exit_message(WP_EXIT_NO_LOCAL_DATA), 7);
    CHECK(snap != NULL);
    bytes = snap != NULL ? wpa_encode_snapshot(snap, &len) : NULL;
    CHECK(bytes != NULL);
    snprintf(path, sizeof path, "%s/exit.bin", argv[1]);
    CHECK(bytes != NULL && same_file(path, bytes, len, write));
    free(bytes);
    wpw_snapshot_free(snap);
    CHECK_DONE();
}
