// covers: 1.2, 1.8, 1.9, 1.10, 1.13, 3.10, 10.1
/* Checks of WO-2.13 (core/src/api_store.c, core/src/core.h): the store behind
   the public entry points of core/include/waypoint.h, on the C fakes of H11.
   Only the public API is called (wp_open, wp_close, wp_exit_message,
   wp_folder_changed, wp_thirty_seconds_passed, wp_change_folder_tapped,
   wp_change_folder); what the core did is read from the fakes (private
   storage, folders, call counts, the cache file), and the allocation hook of
   buf.h makes allocations fail.  Not checked here: the text "Cannot use this
   folder" (the screen is M3), and the argument checks of the entry points
   that WO-2.13 does not implement.

   api_store_test [VECTOR_DIR [CACHE_DIR]]
   The cache files of the checks that need a file go to CACHE_DIR (default:
   VECTOR_DIR, or /tmp); the vectors are not used. */
#include "vec.h"

#include <inttypes.h>

#include "buf.h"
#include "fakes.h"
#include "waypoint.h"

#define ROOT "/private/logs"
#define NEW "/new"
#define ID "00000000000000ab"
#define OWN ID ".log"
#define OTHER "00000000000000bb.log"
#define MAX_K 600

static const char *g_dir = "/tmp";

/* ---- Helpers ------------------------------------------------------------------ */

static void new_device(wp_fake *dev, bool file)
{
    static const uint8_t id[8] = {0, 0, 0, 0, 0, 0, 0, 0xab};
    static char path[4096];
    static int n;
    if (file)
        snprintf(path, sizeof path, "%s/api_store-%d.sqlite", g_dir, n++);
    else
        snprintf(path, sizeof path, ":memory:");
    wp_fake_init(dev, path, 7);
    wp_fake_force(dev, id, sizeof id);
}

static void end_device(wp_fake *dev)
{
    wp_fake_cache_delete(dev);
    wp_fake_free(dev);
}

static void put_text(wp_fake *dev, const char *key, const char *text)
{
    wp_fake_put(dev, key, (const uint8_t *)text, strlen(text));
}

static bool private_is(const wp_fake *dev, const char *key, const char *text)
{
    size_t len;
    const uint8_t *v = wp_fake_get(dev, key, &len);
    return v && len == strlen(text) && memcmp(v, text, len) == 0;
}

static bool has_file(wp_fake *dev, const char *folder, const char *name)
{
    wp_fake_folder *d = wp_fake_folder_find(dev, folder);
    wp_fake_file *f = d ? wp_fake_file_find(d, name) : NULL;
    return f && f->exists;
}

static bool file_is(wp_fake *dev, const char *folder, const char *name, const char *text)
{
    wp_fake_folder *d = wp_fake_folder_find(dev, folder);
    wp_fake_file *f = d ? wp_fake_file_find(d, name) : NULL;
    return f && f->exists && f->len == strlen(text) &&
           (f->len == 0 || memcmp(f->data, text, f->len) == 0);
}

static unsigned long all_calls(const wp_fake *dev)
{
    unsigned long n = 0;
    for (int i = 0; i < WP_FAKE_CALL_COUNT; i++)
        n += dev->calls[i];
    return n;
}

/* Calls that write: appends, flushes, puts, cache deletions, folder creations. */
static unsigned long write_calls(const wp_fake *dev)
{
    return dev->calls[WP_FAKE_CALL_APPEND] + dev->calls[WP_FAKE_CALL_FLUSH] +
           dev->calls[WP_FAKE_CALL_PUT] + dev->calls[WP_FAKE_CALL_CREATE] +
           dev->calls[WP_FAKE_CALL_DELETE_CACHE];
}

static unsigned long folder_calls(const wp_fake *dev)
{
    return dev->calls[WP_FAKE_CALL_LIST] + dev->calls[WP_FAKE_CALL_CREATE] +
           dev->calls[WP_FAKE_CALL_READ] + dev->calls[WP_FAKE_CALL_APPEND];
}

/* A log of the other install in the folder; its bytes need not be a valid line. */
static const char OTHER_BYTES[] = "not a line of any use, but bytes to carry over\n";

static void deliver_other(wp_fake *dev, const char *folder)
{
    wp_fake_deliver(wp_fake_mkdir(dev, folder), OTHER, (const uint8_t *)OTHER_BYTES,
                    sizeof OTHER_BYTES - 1);
}

/* A running core on a fresh device, or a harness error. */
static wp_core *start(wp_fake *dev, bool file)
{
    new_device(dev, file);
    deliver_other(dev, ROOT);
    wp_core *core = NULL;
    wp_status s = wp_open(wp_fake_host(dev), &core);
    if (s != WP_OK || !core)
        vec_die("wp_open gave status %d on a fresh device", (int)s);
#ifdef WP_HAS_API_UI
    /* WO-3.12: the control of "Change" is in Settings (0.1, 10.2). */
    if (wp_show_view(core, WP_VIEW_SETTINGS) != WP_OK)
        vec_die("wp_show_view(Settings) failed on a fresh device");
#endif
    return core;
}

/* ---- wp_exit_message ------------------------------------------------------------ */

static void test_exit_message(void)
{
    const wp_status others[] = {WP_OK,          WP_EXIT_ALREADY_RUNNING, WP_RESTART,
                                WP_NO_MEMORY,   WP_INVALID_ARGUMENT,     (wp_status)99,
                                (wp_status)(-1)};
    const char *m = wp_exit_message(WP_EXIT_NO_LOCAL_DATA);
    vec_check(m && strcmp(m, "Cannot open local data") == 0, NULL, "1.9",
              "the message of WP_EXIT_NO_LOCAL_DATA is \"%s\"", m ? m : "(null)");
    for (size_t i = 0; i < sizeof others / sizeof others[0]; i++)
        vec_check(wp_exit_message(others[i]) == NULL, NULL, i == 1 ? "1.13" : "1.9",
                  "wp_exit_message(%d) is not NULL", (int)others[i]);
}

/* ---- Start and close ------------------------------------------------------------- */

static void test_first_run(void)
{
    wp_fake dev;
    new_device(&dev, false);
    deliver_other(&dev, ROOT);
    wp_core *core = (wp_core *)&dev; /* a stale value that must be overwritten */
    wp_status s = wp_open(wp_fake_host(&dev), &core);
    vec_check(s == WP_OK && core != NULL, NULL, "10.1", "a first run: status %d, core %p", (int)s,
              (void *)core);
    vec_check(dev.calls[WP_FAKE_CALL_TAKE_LOCK] >= 1 && dev.locked, NULL, "1.13",
              "the first run did not take the lock first");
    vec_check(private_is(&dev, WP_KEY_INSTALL_ID, ID), NULL, "1.2",
              "the install id is not the 16 hex digits of the 8 bytes drawn");
    vec_check(dev.calls[WP_FAKE_CALL_BYTES] == 1, NULL, "1.2",
              "a first run drew random bytes %lu times", dev.calls[WP_FAKE_CALL_BYTES]);
    vec_check(private_is(&dev, WP_KEY_FOLDER, ROOT), NULL, "10.1",
              "the path of the default folder is not stored");
    vec_check(wp_fake_folder_find(&dev, ROOT) != NULL, NULL, "1.8",
              "the default folder was not created");
    vec_check(has_file(&dev, ROOT, OWN) && file_is(&dev, ROOT, OWN, ""), NULL, "1.8",
              "the own log was not created empty");
    vec_check(wp_fake_cache_exists(&dev) || strcmp(dev.cache_path, ":memory:") == 0, NULL, "1.9",
              "no cache");
    wp_close(core);
    end_device(&dev);
}

static void test_first_run_other_state(void)
{
    /* 10.1: an id and no folder path uses the default folder and stores it;
       no id is a first run whatever else is stored. */
    wp_fake dev;
    new_device(&dev, false);
    put_text(&dev, WP_KEY_INSTALL_ID, "00000000000000cd");
    wp_core *core = NULL;
    wp_status s = wp_open(wp_fake_host(&dev), &core);
    vec_check(s == WP_OK && core && private_is(&dev, WP_KEY_FOLDER, ROOT) &&
                  private_is(&dev, WP_KEY_INSTALL_ID, "00000000000000cd") &&
                  has_file(&dev, ROOT, "00000000000000cd.log"),
              NULL, "10.1", "an id and no folder: status %d, folder stored %d", (int)s,
              (int)private_is(&dev, WP_KEY_FOLDER, ROOT));
    wp_close(core);
    end_device(&dev);

    new_device(&dev, false);
    put_text(&dev, WP_KEY_FOLDER, "/elsewhere");
    wp_fake_mkdir(&dev, "/elsewhere");
    core = NULL;
    s = wp_open(wp_fake_host(&dev), &core);
    vec_check(s == WP_OK && core && private_is(&dev, WP_KEY_INSTALL_ID, ID) &&
                  private_is(&dev, WP_KEY_FOLDER, ROOT),
              NULL, "10.1", "a folder and no id (a first run): status %d, id %d, folder %d", (int)s,
              (int)private_is(&dev, WP_KEY_INSTALL_ID, ID),
              (int)private_is(&dev, WP_KEY_FOLDER, ROOT));
    wp_close(core);
    end_device(&dev);
}

static void test_close(void)
{
    wp_close(NULL); /* must not crash */
    vec_check(true, NULL, "1.8", "wp_close(NULL) returned");

    /* Open and close cycles on one device, with the cache in a file. */
    wp_fake dev;
    new_device(&dev, true);
    deliver_other(&dev, ROOT);
    for (int i = 0; i < 4; i++) {
        wp_core *core = NULL;
        wp_status s = wp_open(wp_fake_host(&dev), &core);
        vec_check(s == WP_OK && core != NULL, NULL, "1.8", "cycle %d: open gave status %d", i,
                  (int)s);
        vec_check(dev.locked, NULL, "1.13", "cycle %d: the lock is not held while open", i);
        vec_check(private_is(&dev, WP_KEY_INSTALL_ID, ID) && private_is(&dev, WP_KEY_FOLDER, ROOT),
                  NULL, "1.2", "cycle %d: the stored id or folder changed", i);
        if (!core)
            break;
        wp_status f = wp_folder_changed(core);
        vec_check(f == WP_OK, NULL, "1.8", "cycle %d: wp_folder_changed gave %d", i, (int)f);
        wp_close(core);
        vec_check(wp_fake_cache_exists(&dev), NULL, "1.9", "cycle %d: the cache is gone", i);
        dev.locked = false; /* the process ended: the shell releases the lock */
    }
    vec_check(dev.calls[WP_FAKE_CALL_BYTES] == 1, NULL, "1.2",
              "the install id was drawn %lu times in four starts", dev.calls[WP_FAKE_CALL_BYTES]);
    end_device(&dev);
}

/* ---- Every exit status ---------------------------------------------------------- */

static void test_lock_held(void)
{
    wp_fake dev;
    new_device(&dev, false);
    deliver_other(&dev, ROOT);
    dev.locked = true; /* another process */
    wp_core *core = (wp_core *)&dev;
    wp_status s = wp_open(wp_fake_host(&dev), &core);
    vec_check(s == WP_EXIT_ALREADY_RUNNING && core == NULL, NULL, "1.13",
              "lock held: status %d, core %p", (int)s, (void *)core);
    vec_check(wp_exit_message(s) == NULL, NULL, "1.13", "the second process shows something");
    vec_check(write_calls(&dev) == 0 && folder_calls(&dev) == 0 &&
                  dev.calls[WP_FAKE_CALL_BYTES] == 0 && dev.calls[WP_FAKE_CALL_GET] == 0,
              NULL, "1.13", "the second process did something besides asking for the lock");
    vec_check(dev.locked && !private_is(&dev, WP_KEY_INSTALL_ID, ID) &&
                  wp_fake_folder_find(&dev, ROOT) != NULL && !has_file(&dev, ROOT, OWN),
              NULL, "1.13", "the second process changed private storage or the folder");
    end_device(&dev);

    /* A second open while this process holds the lock; the first keeps working. */
    new_device(&dev, false);
    wp_core *first = NULL;
    wp_core *second = (wp_core *)&dev;
    vec_check(wp_open(wp_fake_host(&dev), &first) == WP_OK && first, NULL, "1.13",
              "the first open failed");
    unsigned long before = write_calls(&dev);
    s = wp_open(wp_fake_host(&dev), &second);
    vec_check(s == WP_EXIT_ALREADY_RUNNING && second == NULL && write_calls(&dev) == before, NULL,
              "1.13", "a second open in the same process: status %d, writes %lu", (int)s,
              write_calls(&dev) - before);
    vec_check(wp_folder_changed(first) == WP_OK, NULL, "1.13",
              "the first core stopped working after a refused second start");
    wp_close(first);
    end_device(&dev);

    /* A refused start does not release the lock of the one that holds it, and
       a start after the holder ended works. */
    new_device(&dev, false);
    dev.locked = true;
    core = NULL;
    (void)wp_open(wp_fake_host(&dev), &core);
    dev.locked = false;
    s = wp_open(wp_fake_host(&dev), &core);
    vec_check(s == WP_OK && core != NULL, NULL, "1.13", "a start after the lock was released: %d",
              (int)s);
    wp_close(core);
    end_device(&dev);
}

static void test_no_local_data(void)
{
    wp_fake dev;
    new_device(&dev, true);
    wp_core *core = NULL;
    wp_status s = wp_open(wp_fake_host(&dev), &core);
    if (s != WP_OK)
        vec_die("first start failed");
    wp_close(core);
    dev.locked = false;
    wp_fake_cache_junk(&dev);
    dev.fail_delete_cache = true;
    core = (wp_core *)&dev;
    s = wp_open(wp_fake_host(&dev), &core);
    vec_check(s == WP_EXIT_NO_LOCAL_DATA && core == NULL, NULL, "1.9",
              "a cache that cannot be opened or deleted: status %d, core %p", (int)s, (void *)core);
    const char *m = wp_exit_message(s);
    vec_check(m && strcmp(m, "Cannot open local data") == 0, NULL, "1.9",
              "the text shown before the process ends is wrong");
    end_device(&dev);

    /* Private storage that fails (1.2): the id cannot be read or stored. */
    static const struct {
        const char *what;
        bool id, folder;
        long fail_get, fail_put;
    } cases[] = {
        {"the get of the install id at a first run", false, false, 1, 0},
        {"the put of the new install id", false, false, 0, 1},
        {"the put of the folder path at a first run", false, false, 0, 2},
        {"the get of the install id", true, true, 1, 0},
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        new_device(&dev, false);
        if (cases[i].id)
            put_text(&dev, WP_KEY_INSTALL_ID, ID);
        if (cases[i].folder)
            put_text(&dev, WP_KEY_FOLDER, ROOT);
        dev.fail_get = cases[i].fail_get;
        dev.fail_put = cases[i].fail_put;
        core = (wp_core *)&dev;
        s = wp_open(wp_fake_host(&dev), &core);
        vec_check(s == WP_EXIT_NO_LOCAL_DATA && core == NULL, NULL, "1.2",
                  "%s failed: status %d, core %p", cases[i].what, (int)s, (void *)core);
        end_device(&dev);
    }
}

static void test_folder_unavailable(void)
{
    /* The default folder cannot be created: a start in "Folder unavailable"
       mode (1.10) is still a start; the folder read pass does nothing, the 30
       seconds make an attempt. */
    wp_fake dev;
    new_device(&dev, false);
    dev.fail_create = true;
    wp_core *core = NULL;
    wp_status s = wp_open(wp_fake_host(&dev), &core);
    vec_check(s == WP_OK && core != NULL, NULL, "1.10",
              "a default folder that cannot be created: status %d", (int)s);
    if (core) {
        unsigned long before = folder_calls(&dev);
        s = wp_folder_changed(core);
        vec_check(s == WP_OK && folder_calls(&dev) == before, NULL, "1.10",
                  "wp_folder_changed in the mode: status %d, folder calls %lu", (int)s,
                  folder_calls(&dev) - before);
        before = dev.calls[WP_FAKE_CALL_CREATE] + dev.calls[WP_FAKE_CALL_LIST];
        s = wp_thirty_seconds_passed(core);
        vec_check(s == WP_OK &&
                      dev.calls[WP_FAKE_CALL_CREATE] + dev.calls[WP_FAKE_CALL_LIST] > before,
                  NULL, "1.10", "wp_thirty_seconds_passed in the mode made no attempt (status %d)",
                  (int)s);
        dev.fail_create = false;
        s = wp_thirty_seconds_passed(core);
        vec_check(s == WP_OK && wp_fake_folder_find(&dev, ROOT) != NULL, NULL, "1.10",
                  "the attempt after the folder became available: status %d", (int)s);
        wp_close(core);
    }
    end_device(&dev);
}

/* ---- The two read-pass triggers --------------------------------------------------- */

static void test_triggers(void)
{
    wp_fake dev;
    wp_core *core = start(&dev, false);
    unsigned long lists = dev.calls[WP_FAKE_CALL_LIST];
    wp_status s = wp_folder_changed(core);
    vec_check(s == WP_OK && dev.calls[WP_FAKE_CALL_LIST] > lists, NULL, "1.8",
              "wp_folder_changed: status %d, no read pass (list calls %lu)", (int)s,
              dev.calls[WP_FAKE_CALL_LIST] - lists);
    lists = dev.calls[WP_FAKE_CALL_LIST];
    s = wp_thirty_seconds_passed(core);
    vec_check(s == WP_OK && dev.calls[WP_FAKE_CALL_LIST] > lists, NULL, "1.8",
              "wp_thirty_seconds_passed: status %d, no read pass", (int)s);

    /* A log that appears is read by the next pass. */
    unsigned long reads = dev.calls[WP_FAKE_CALL_READ];
    wp_fake_deliver(wp_fake_folder_find(&dev, ROOT), "00000000000000cc.log", (const uint8_t *)"x\n",
                    2);
    s = wp_folder_changed(core);
    vec_check(s == WP_OK && dev.calls[WP_FAKE_CALL_READ] > reads, NULL, "1.8",
              "a new log was not read by the pass of wp_folder_changed (status %d)", (int)s);
    wp_close(core);
    end_device(&dev);
}

/* ---- Change the folder through the API -------------------------------------------- */

static void test_change_folder(void)
{
    wp_fake dev;
    wp_core *core = start(&dev, true);
    wp_fake_mkdir(&dev, NEW);

    /* A tap on "Change" is a user action of its own and nothing more. */
    unsigned long before = write_calls(&dev);
    wp_status s = wp_change_folder_tapped(core);
    vec_check(s == WP_OK && write_calls(&dev) == before && private_is(&dev, WP_KEY_FOLDER, ROOT),
              NULL, "3.10", "wp_change_folder_tapped: status %d, writes %lu", (int)s,
              write_calls(&dev) - before);

    /* The folder in use: nothing is done. */
    before = write_calls(&dev);
    s = wp_change_folder(core, ROOT);
    vec_check(s == WP_OK && write_calls(&dev) == before && private_is(&dev, WP_KEY_FOLDER, ROOT),
              NULL, "3.10", "the folder in use: status %d, writes %lu", (int)s,
              write_calls(&dev) - before);

    /* A folder that cannot be listed and written: the current folder stays in use. */
    wp_fake_folder *ro = wp_fake_mkdir(&dev, "/readonly");
    ro->read_only = true;
    s = wp_change_folder(core, "/readonly");
    vec_check(
        s == WP_OK && private_is(&dev, WP_KEY_FOLDER, ROOT) && !has_file(&dev, "/readonly", OTHER),
        NULL, "3.10", "a read-only folder: status %d, folder key changed or logs copied", (int)s);
    s = wp_change_folder(core, "/does/not/exist");
    vec_check(s == WP_OK && private_is(&dev, WP_KEY_FOLDER, ROOT), NULL, "3.10",
              "a folder that does not exist: status %d", (int)s);
    s = wp_change_folder(core, "");
    vec_check(s == WP_OK && private_is(&dev, WP_KEY_FOLDER, ROOT), NULL, "3.10",
              "an empty path: status %d", (int)s);

    /* The change: every log is carried over, the folder is stored, the app restarts. */
    vec_check(has_file(&dev, ROOT, OTHER) && has_file(&dev, ROOT, OWN), NULL, "3.10",
              "setup: the logs of the current folder are missing");
    s = wp_change_folder(core, NEW);
    vec_check(s == WP_RESTART, NULL, "3.10", "wp_change_folder gave status %d, not WP_RESTART",
              (int)s);
    vec_check(private_is(&dev, WP_KEY_FOLDER, NEW), NULL, "3.10", "the new folder is not stored");
    vec_check(file_is(&dev, NEW, OTHER, OTHER_BYTES) && has_file(&dev, NEW, OWN), NULL, "3.10",
              "the logs of the old folder are not in the new one");
    vec_check(file_is(&dev, ROOT, OTHER, OTHER_BYTES), NULL, "3.10", "the old folder was changed");
    vec_check(wp_fake_cache_exists(&dev), NULL, "3.10", "the cache was not kept");

    /* After WP_RESTART the only call allowed is wp_close, but each one that is made is safe
       and does nothing. */
    wp_status r1 = wp_folder_changed(core);
    wp_status r2 = wp_thirty_seconds_passed(core);
    wp_status r3 = wp_change_folder_tapped(core);
    wp_status r4 = wp_change_folder(core, ROOT);
    vec_check(r1 == WP_RESTART && r2 == WP_RESTART && r3 == WP_RESTART && r4 == WP_RESTART &&
                  private_is(&dev, WP_KEY_FOLDER, NEW),
              NULL, "3.10", "calls after WP_RESTART gave %d %d %d %d, folder key %s", (int)r1,
              (int)r2, (int)r3, (int)r4, private_is(&dev, WP_KEY_FOLDER, NEW) ? "kept" : "changed");
    wp_close(core);
    dev.locked = false;

    /* The restart: a new open uses the new folder and keeps the id (10.1). */
    core = NULL;
    s = wp_open(wp_fake_host(&dev), &core);
    vec_check(s == WP_OK && core != NULL, NULL, "3.10", "the start after the change gave %d",
              (int)s);
    vec_check(private_is(&dev, WP_KEY_FOLDER, NEW) && private_is(&dev, WP_KEY_INSTALL_ID, ID) &&
                  has_file(&dev, NEW, OWN) && dev.calls[WP_FAKE_CALL_BYTES] == 1,
              NULL, "10.1", "the start after the change did not use the new folder and the id");
    wp_close(core);
    end_device(&dev);
}

static void test_after_restart_does_nothing(void)
{
    wp_fake dev;
    wp_core *core = start(&dev, false);
    wp_fake_mkdir(&dev, NEW);
    if (wp_change_folder(core, NEW) != WP_RESTART)
        vec_die("no restart");
    unsigned long writes = write_calls(&dev);
    unsigned long reads = dev.calls[WP_FAKE_CALL_READ] + dev.calls[WP_FAKE_CALL_LIST];
    (void)wp_folder_changed(core);
    (void)wp_thirty_seconds_passed(core);
    (void)wp_change_folder(core, "/other");
    vec_check(write_calls(&dev) == writes &&
                  dev.calls[WP_FAKE_CALL_READ] + dev.calls[WP_FAKE_CALL_LIST] == reads,
              NULL, "3.10", "an entry point after WP_RESTART still touched the host");
    wp_close(core);
    end_device(&dev);
}

static void test_change_folder_names(void)
{
    /* A same-name file in the new folder with different bytes: both are kept (3.10 step 2). */
    wp_fake dev;
    wp_core *core = start(&dev, false);
    deliver_other(&dev, NEW);
    wp_fake_deliver(wp_fake_folder_find(&dev, NEW), OTHER, (const uint8_t *)"different\n", 10);
    wp_status s = wp_change_folder(core, NEW);
    wp_fake_folder *d = wp_fake_folder_find(&dev, NEW);
    bool kept_theirs = file_is(&dev, NEW, OTHER, "different\n");
    bool copied = false;
    for (size_t i = 0; d && i < d->count; i++)
        if (d->files[i]->exists && d->files[i]->len == sizeof OTHER_BYTES - 1 &&
            d->files[i]->data && memcmp(d->files[i]->data, OTHER_BYTES, d->files[i]->len) == 0 &&
            strstr(d->files[i]->name, ".from-") != NULL)
            copied = true;
    vec_check(s == WP_RESTART && kept_theirs && copied, NULL, "3.10",
              "a same-name file with other bytes: status %d, theirs kept %d, ours copied %d",
              (int)s, (int)kept_theirs, (int)copied);
    wp_close(core);
    end_device(&dev);

    /* A copy that fails: the current folder stays in use. */
    core = start(&dev, false);
    wp_fake_folder *nf = wp_fake_mkdir(&dev, NEW);
    nf->fail_append = 1000;
    s = wp_change_folder(core, NEW);
    vec_check(s == WP_OK && private_is(&dev, WP_KEY_FOLDER, ROOT), NULL, "3.10",
              "a copy that fails: status %d, folder key %s", (int)s,
              private_is(&dev, WP_KEY_FOLDER, ROOT) ? "kept" : "changed");
    nf->fail_append = 0;
    s = wp_change_folder(core, NEW); /* "until the next action": the user tries again */
    vec_check(s == WP_RESTART && private_is(&dev, WP_KEY_FOLDER, NEW), NULL, "3.10",
              "the change tried again after a failure: status %d", (int)s);
    wp_close(core);
    end_device(&dev);
}

/* ---- WP_INVALID_ARGUMENT ----------------------------------------------------------- */

static void test_invalid_argument(void)
{
    wp_fake dev;
    wp_core *core = start(&dev, false);
    unsigned long calls = all_calls(&dev);
    wp_status s = wp_change_folder(core, NULL);
    vec_check(s == WP_INVALID_ARGUMENT, NULL, "3.10", "wp_change_folder(NULL path): status %d",
              (int)s);
    vec_check(all_calls(&dev) == calls && private_is(&dev, WP_KEY_FOLDER, ROOT), NULL, "3.10",
              "wp_change_folder(NULL path) did something: %lu host calls", all_calls(&dev) - calls);
    vec_check(wp_exit_message(s) == NULL, NULL, "3.10", "an invalid argument has an exit text");

    /* Nothing was done, not even an end of the app: the core still works. */
    wp_fake_mkdir(&dev, NEW);
    vec_check(wp_folder_changed(core) == WP_OK, NULL, "3.10",
              "wp_folder_changed after an invalid argument");
    s = wp_change_folder(core, NEW);
    vec_check(s == WP_RESTART, NULL, "3.10", "wp_change_folder after an invalid argument: %d",
              (int)s);
    /* An invalid argument is not a restart: the next call after a restart is WP_RESTART. */
    s = wp_change_folder(core, NULL);
    vec_check(s == WP_INVALID_ARGUMENT || s == WP_RESTART, NULL, "3.10",
              "NULL path after a restart gave %d", (int)s);
    wp_close(core);
    end_device(&dev);
}

/* ---- Allocation failures ------------------------------------------------------------ */

static void test_out_of_memory_open(void)
{
    bool reached_end = false;
    for (long k = 0; k < MAX_K && !reached_end; k++) {
        wp_fake dev;
        new_device(&dev, true);
        deliver_other(&dev, ROOT);
        wp_core *core = (wp_core *)&dev;
        wp_buf_fail_after(k);
        wp_status s = wp_open(wp_fake_host(&dev), &core);
        wp_buf_fail_after(-1);
        vec_check(s == WP_OK || s == WP_NO_MEMORY || s == WP_EXIT_NO_LOCAL_DATA, NULL, "1.8",
                  "wp_open with allocation %ld failing gave status %d", k, (int)s);
        if (s == WP_OK) {
            vec_check(core != NULL, NULL, "1.8", "k=%ld: WP_OK and no core", k);
            reached_end = true;
        } else {
            vec_check(core == NULL, NULL, "1.8", "k=%ld: status %d and *core not NULL", k, (int)s);
            vec_check(s != WP_NO_MEMORY || wp_exit_message(s) == NULL, NULL, "1.8",
                      "k=%ld: WP_NO_MEMORY has an exit text", k);
        }
        wp_close(core == (wp_core *)&dev ? NULL : core);
        /* After an open that failed, the next start (the process ends, the lock goes) works. */
        dev.locked = false;
        wp_fake_cache_delete(&dev);
        wp_core *again = NULL;
        wp_status t = wp_open(wp_fake_host(&dev), &again);
        vec_check(t == WP_OK && again, NULL, "1.8", "k=%ld: the start after a failed one gave %d",
                  k, (int)t);
        wp_close(again);
        end_device(&dev);
    }
    vec_check(reached_end, NULL, "1.8", "wp_open still failed for allocation %d", MAX_K);
}

/* waypoint.h: after WP_NO_MEMORY the core is gone; the shell releases the lock and opens again. */
static void test_open_retry_after_no_memory(void)
{
    bool hit = false;
    for (long k = 0; k < MAX_K && !hit; k++) {
        wp_fake dev;
        new_device(&dev, false);
        deliver_other(&dev, ROOT);
        wp_core *core = NULL;
        wp_buf_fail_after(k);
        wp_status s = wp_open(wp_fake_host(&dev), &core);
        wp_buf_fail_after(-1);
        if (s == WP_NO_MEMORY && dev.locked) {
            hit = true;
            vec_check(core == NULL, NULL, "1.13", "k=%ld: WP_NO_MEMORY and a core", k);
            dev.locked = false; /* what the shell does */
            wp_status t = wp_open(wp_fake_host(&dev), &core);
            vec_check(t == WP_OK && core != NULL, NULL, "1.13",
                      "k=%ld: the open after WP_NO_MEMORY and the lock released gave %d", k,
                      (int)t);
            wp_close(core);
        } else {
            wp_close(s == WP_OK ? core : NULL);
        }
        end_device(&dev);
    }
    vec_check(hit, NULL, "1.13", "no allocation failure of wp_open came after the lock");
}

typedef enum { OP_FOLDER_CHANGED, OP_THIRTY, OP_CHANGE, OP_TAPPED } op_kind;

static wp_status run_op(wp_core *core, op_kind op)
{
    switch (op) {
    case OP_FOLDER_CHANGED:
        return wp_folder_changed(core);
    case OP_THIRTY:
        return wp_thirty_seconds_passed(core);
    case OP_CHANGE:
        return wp_change_folder(core, NEW);
    case OP_TAPPED:
        return wp_change_folder_tapped(core);
    }
    return WP_INVALID_ARGUMENT;
}

static void test_out_of_memory_calls(void)
{
    static const char *const names[] = {"wp_folder_changed", "wp_thirty_seconds_passed",
                                        "wp_change_folder", "wp_change_folder_tapped"};
    for (op_kind op = OP_FOLDER_CHANGED; op <= OP_TAPPED; op++) {
        bool reached_end = false;
        for (long k = 0; k < MAX_K && !reached_end; k++) {
            wp_fake dev;
            wp_core *core = start(&dev, true);
            wp_fake_mkdir(&dev, NEW);
            wp_fake_deliver(wp_fake_folder_find(&dev, ROOT), "00000000000000cc.log",
                            (const uint8_t *)"x\n", 2);
            wp_buf_fail_after(k);
            wp_status s = run_op(core, op);
            wp_buf_fail_after(-1);
            bool change = op == OP_CHANGE;
            vec_check(s == WP_OK || s == WP_NO_MEMORY || (change && s == WP_RESTART) ||
                          s == WP_EXIT_NO_LOCAL_DATA,
                      NULL, change ? "3.10" : "1.8",
                      "%s with allocation %ld failing gave status %d", names[op], k, (int)s);
            if (s == WP_NO_MEMORY && change)
                vec_check(private_is(&dev, WP_KEY_FOLDER, ROOT), NULL, "3.10",
                          "k=%ld: out of memory, but the folder in use changed", k);
            if (s == WP_OK || s == WP_RESTART)
                reached_end = true;
            if (s == WP_NO_MEMORY || s == WP_OK) {
                /* Out of memory changed nothing: the same call, run again, does its work. */
                wp_status t = run_op(core, op);
                vec_check(t == WP_OK || (change && t == WP_RESTART), NULL, change ? "3.10" : "1.8",
                          "k=%ld: %s run again gave status %d", k, names[op], (int)t);
                if (change && s == WP_NO_MEMORY)
                    vec_check(t == WP_RESTART && private_is(&dev, WP_KEY_FOLDER, NEW) &&
                                  file_is(&dev, NEW, OTHER, OTHER_BYTES),
                              NULL, "3.10", "k=%ld: the change run again: status %d", k, (int)t);
            }
            wp_close(core);
            end_device(&dev);
        }
        vec_check(reached_end, NULL, "1.8", "%s still failed for allocation %d", names[op], MAX_K);
    }
}

#ifdef WP_HAS_API_UI
/* 0.7: an action first commits the dirty field.  In Settings the budget of a weekday is one, so a
   change of folder commits it first; when memory runs out there, nothing of the change is done
   (the folder in use stays) and the same call run again does it. */
static void test_out_of_memory_dirty_field(void)
{
    bool reached_end = false;
    for (long k = 0; k < MAX_K && !reached_end; k++) {
        wp_fake dev;
        wp_core *core = start(&dev, true);
        wp_fake_mkdir(&dev, NEW);
        wp_status s = wp_field_changed(core, (wp_field){WP_FIELD_BUDGET, {{0}}, 0}, "300", NULL);
        vec_check(s == WP_OK, NULL, "0.7", "setup: the budget field was not typed: %d", (int)s);
        wp_buf_fail_after(k);
        s = wp_change_folder(core, NEW);
        wp_buf_fail_after(-1);
        vec_check(s == WP_NO_MEMORY || s == WP_RESTART, NULL, "3.10",
                  "wp_change_folder with a dirty field and allocation %ld failing gave status %d",
                  k, (int)s);
        if (s == WP_RESTART) {
            reached_end = true;
            vec_check(private_is(&dev, WP_KEY_FOLDER, NEW), NULL, "3.10",
                      "k=%ld: the change did not store the new folder", k);
        } else {
            vec_check(private_is(&dev, WP_KEY_FOLDER, ROOT), NULL, "3.10",
                      "k=%ld: out of memory in the commit of the field, but the folder changed", k);
            wp_status t = wp_change_folder(core, NEW);
            vec_check(t == WP_RESTART && private_is(&dev, WP_KEY_FOLDER, NEW), NULL, "3.10",
                      "k=%ld: the change run again gave status %d", k, (int)t);
        }
        wp_close(core);
        end_device(&dev);
    }
    vec_check(reached_end, NULL, "3.10", "the change with a dirty field still failed for %d",
              MAX_K);
}
#endif

/* ---- main ---------------------------------------------------------------------------- */

int main(int argc, char **argv)
{
    g_dir = argc > 2 ? argv[2] : (argc > 1 ? argv[1] : "/tmp");
    test_exit_message();
    test_first_run();
    test_first_run_other_state();
    test_close();
    test_lock_held();
    test_no_local_data();
    test_folder_unavailable();
    test_triggers();
    test_change_folder();
    test_after_restart_does_nothing();
    test_change_folder_names();
    test_invalid_argument();
    test_out_of_memory_open();
    test_open_retry_after_no_memory();
    test_out_of_memory_calls();
#ifdef WP_HAS_API_UI
    test_out_of_memory_dirty_field();
#endif
    return vec_done("api_store");
}
