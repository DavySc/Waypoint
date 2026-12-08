/*
 * C fakes of the four host interfaces (HARNESS.md layer 1; docs/PLAN.md
 * harness item H11).  Not part of the core.
 *
 * The same fakes as harness/fakes/interfaces.py, with the same faults,
 * behind the wp_host of core/include/waypoint.h:
 *
 *   FakeClock           now_ms, utc_offset_min (set and jump freely)
 *   FakeRandom          forced bytes first, then a seeded generator
 *   FakePrivateStorage  values, the lock, the default folder, the cache
 *   FakeDisk/FakeFolder folders by absolute path, files by name
 *
 * Differences from the Python fakes, all forced by C:
 *
 *   - "The app dies" (Died) cannot unwind the core.  From the point of
 *     death on every callback fails and touches nothing (`dead`), and the
 *     cache files are kept as they were at that point: the core writes its
 *     cache through SQLite, not through a callback, so wp_fake_die copies
 *     the cache file and its side files away, and wp_fake_restart (the
 *     next process) puts that copy back after the dead core was dropped.
 *   - The cache is a real SQLite file at `cache_path`, opened by the core.
 *     cache_unreadable is junk bytes in that file (wp_fake_cache_junk);
 *     delete_cache removes it with its side files -wal, -shm and -journal
 *     (docs/PLAN.md D-M2-5).  Failing cache transactions are the core's
 *     own counter (waypoint_test.h wp_test_fail_cache), not the fake's.
 *   - The folder interface takes a folder path and a name: the fake is the
 *     disk and its folders together.  append creates the file (there is
 *     no separate create call); an append of 0 bytes only creates it and
 *     consumes no append fault, as FakeFolder.create.  (FakeFolder.append
 *     of b"" does consume one: a scenario does not copy an empty log in
 *     3.10 while an append fault is set.)  create of a folder that exists
 *     succeeds whatever fail_create says, as the reference never asks.
 *   - The seeded generator is not Python's: a run that must draw the same
 *     bytes as the reference forces them (wp_fake_force).
 *   - get and put of private storage can fail (fail_get, fail_put), which
 *     the reference cannot (docs/PLAN.md M2 Q2).
 *
 * Every call made through the host is counted in `calls`, also one that
 * failed.  Running out of memory in a fake is a harness error (exit 2).
 */
#ifndef WP_FAKES_H
#define WP_FAKES_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "waypoint.h"

#ifdef __cplusplus
extern "C" {
#endif

/* One file name in a folder: the file, when `exists`, and the faults that
   name the file (which may be set before the file exists). */
typedef struct wp_fake_file {
    char *name;
    bool exists;
    uint8_t *data;
    size_t len;
    size_t cap;
    /* Bookkeeping of FakeFolder: flushed, unflushed, excused. */
    bool has_flushed;
    size_t flushed; /* length at the last flush that succeeded */
    bool has_unflushed;
    size_t unflushed_from; /* length before the first append not flushed */
    bool has_excused;
    size_t excused; /* unflushed bytes up to here a failure excuses */
    /* Faults. */
    bool unreadable; /* every read fails */
    bool has_unreadable_from;
    uint64_t unreadable_from; /* a read that returns a byte at or after it fails */
    bool unopenable;          /* append, size, read, flush fail; list names it */
} wp_fake_file;

typedef struct wp_fake_folder {
    char *path;
    wp_fake_file **files; /* sorted by the bytes of the name; each stays where it is */
    size_t count;
    size_t cap;
    bool available;   /* false: every call fails */
    bool read_only;   /* can_write false; append fails */
    long fail_append; /* the next n appends fail, writing nothing */
    long fail_flush;  /* the next n flushes fail */
    bool has_tear_append;
    size_t tear_append; /* the next append writes this many bytes, then fails */
    bool has_die_in_append;
    long die_in_append;   /* the next append writes this many bytes (< 0: all but
                            the last -n), then the app dies */
    bool die_after_flush; /* the next flush succeeds, then the app dies */
} wp_fake_folder;

enum {
    WP_FAKE_CALL_NOW,
    WP_FAKE_CALL_DATE,
    WP_FAKE_CALL_BYTES,
    WP_FAKE_CALL_LIST,
    WP_FAKE_CALL_CREATE,
    WP_FAKE_CALL_CAN_WRITE,
    WP_FAKE_CALL_SIZE,
    WP_FAKE_CALL_READ,
    WP_FAKE_CALL_APPEND,
    WP_FAKE_CALL_FLUSH,
    WP_FAKE_CALL_GET,
    WP_FAKE_CALL_PUT,
    WP_FAKE_CALL_TAKE_LOCK,
    WP_FAKE_CALL_DELETE_CACHE,
    WP_FAKE_CALL_COUNT
};

typedef struct wp_fake_value {
    char *key;
    uint8_t *data;
    size_t len;
} wp_fake_value;

typedef struct wp_fake_bytes {
    uint8_t *data;
    size_t len;
} wp_fake_bytes;

typedef struct wp_fake {
    /* FakeClock. */
    int64_t now_ms;
    int utc_offset_min;

    /* FakeRandom. */
    uint64_t seed_state;
    wp_fake_bytes *forced;
    size_t forced_count;

    /* FakePrivateStorage. */
    wp_fake_value *values;
    size_t value_count;
    bool locked;            /* another process, or this one, holds the lock */
    long fail_get;          /* the next n gets fail */
    long fail_put;          /* the next n puts fail */
    bool fail_delete_cache; /* delete_cache fails (and deletes nothing) */
    char *default_folder;
    char *cache_path;

    /* FakeDisk. */
    wp_fake_folder **folders; /* each stays where it is */
    size_t folder_count;
    bool fail_create; /* creating a folder fails */

    /* The app has died: every callback fails and touches nothing. */
    bool dead;
    /* Die at the callback numbered this (0: the next one), counted from
       when it was set; -1: never.  The callback that dies fails. */
    long die_at_call;

    unsigned long calls[WP_FAKE_CALL_COUNT];

    wp_host host; /* wired to this fake by wp_fake_init */
} wp_fake;

/* A new device: the clock at 1_800_000_000_000 ms, UTC, a generator from
   `seed`, no values, the lock free, default folder "/private/logs", the
   cache at `cache_path` (":memory:" or a file path; copied), no folders.
   Any cache files left at that path are deleted. */
void wp_fake_init(wp_fake *f, const char *cache_path, uint64_t seed);
void wp_fake_free(wp_fake *f); /* the cache files stay */

/* The wp_host to give the core.  Its ctx pointers point at `f`. */
const wp_host *wp_fake_host(wp_fake *f);

/* FakeRandom.force: the next call of `bytes` returns these (its length
   must then be `len`, or the harness stops). */
void wp_fake_force(wp_fake *f, const uint8_t *data, size_t len);

/* Private storage, from outside (the shell's earlier runs, the test). */
void wp_fake_put(wp_fake *f, const char *key, const uint8_t *data, size_t len);
/* The value, or NULL with *len 0 when the key was never put. */
const uint8_t *wp_fake_get(const wp_fake *f, const char *key, size_t *len);

/* FakeDisk. */
wp_fake_folder *wp_fake_folder_find(const wp_fake *f, const char *path);
/* Create the folder, empty, if it does not exist (FakeDisk.create without
   the fault). */
wp_fake_folder *wp_fake_mkdir(wp_fake *f, const char *path);

/* FakeFolder, from outside. */
/* The record of `name`; NULL when no file or fault names it. */
wp_fake_file *wp_fake_file_find(const wp_fake_folder *d, const char *name);
/* The record of `name`, made (not existing, no faults) if there is none:
   to set a fault on a file. */
wp_fake_file *wp_fake_file_at(wp_fake_folder *d, const char *name);
/* The sync tool puts this content in place of the file (deliver). */
void wp_fake_deliver(wp_fake_folder *d, const char *name, const uint8_t *data, size_t len);
/* The file goes (remove); its faults stay. */
void wp_fake_remove(wp_fake_folder *d, const char *name);
/* One byte of the file changes (damage). */
void wp_fake_damage(wp_fake_folder *d, const char *name, size_t offset, uint8_t byte);
/* The power goes off: what the app appended and did not flush is lost. */
void wp_fake_power_cut(wp_fake_folder *d);
/* not_flushed(): the bytes of `name` appended and not flushed that no
   failure excuses; *len 0 when none. */
const uint8_t *wp_fake_not_flushed(const wp_fake_folder *d, const char *name, size_t *len);
/* Clear every fault of the folder and its files. */
void wp_fake_clear_faults(wp_fake_folder *d);

/* The cache file from outside. */
/* Junk bytes in place of the cache file (cache_unreadable). */
void wp_fake_cache_junk(wp_fake *f);
/* The cache file and its side files go, behind the app's back. */
void wp_fake_cache_delete(wp_fake *f);
/* True when a cache file is at cache_path. */
bool wp_fake_cache_exists(const wp_fake *f);

/* The app dies now: the cache files are copied away as they are, and
   every later callback fails.  Called by the faults that die, and by a
   test.  Does nothing when already dead. */
void wp_fake_die(wp_fake *f);
/* A new process on this device, after the old core was dropped: the
   cache files of the moment of death are put back if it died, and `dead`
   is cleared.  The lock is the caller's: release it (`locked` false) when
   the old process held it. */
void wp_fake_restart(wp_fake *f);

#ifdef __cplusplus
}
#endif

#endif
