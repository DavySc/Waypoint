# Speed: the perf bench and how the core keeps to it

Waypoint should feel instant on a folder that has been in use for years (STYLE.md PERF-1..3).
This page says how that is measured, what the budgets are, and what the core does to meet them.

## The bench

`tools/bench` measures the core on a real folder on disk, through the public API, with the
POSIX host the tests use and a fixed clock.

- `gen.py OUT` writes a deterministic 5-year folder: 20,000 tasks (titles, places, moves, lengths,
  steps, timer segments and runs, ticks and unticks, deletes), 3 devices, about 250,000 lines in
  the three logs and 123,000 more in three Syncthing conflict copies (373,000 lines, 56 MB), plus
  `extra.log`, 100 new lines of another device.  `OUT/folder.json` describes it.
- `bench FOLDER WORK [--runs N] [--cold-runs N] [--out FILE] [--only PASS] [--reuse 1]` copies the
  folder to WORK and times each pass in a fresh child process (median, range, peak memory):

| Pass | What | Budget (median) |
|---|---|---:|
| `warm` | open on a cache that is up to date, first screen | 150 ms |
| `edit` | tick the first card of today, and the screen after it | 16 ms |
| `days14` | switch to 14 days, and the screen | 16 ms |
| `next14` | next day with 14 days shown, and the screen | measured |
| `todo` | switch to the To-do view, and the screen | measured |
| `new100` | 100 new lines of another device: read pass and screen | measured |
| `cold` | empty cache: the read pass of every line, first screen | measured |

- `run.sh OUT [RUNS] [COLD_RUNS]` does all of it (Release build, folder, passes) and writes
  `OUT/bench.json`, `OUT/folder.json` and `OUT/summary.md`; `budget.py` makes the table, from
  the budgets in `budgets.json`.

The numbers are measured, not gated: a shared runner's speed varies by tens of percent, so the
bench is not in all-green.  It runs in CI as the `perf` workflow on every PR that changes `core/`
or `tools/bench/` (job summary), and as the `perf` job of the evidence workflow on main, whose
numbers are the "Speed" section of the gate report.  A pass over its budget shows as "over".

To profile a pass: build `-DCMAKE_BUILD_TYPE=RelWithDebInfo -DWAYPOINT_BENCH=ON`, run the bench
once to build the warm cache, then `valgrind --tool=callgrind bench FOLDER WORK --only warm
--runs 1 --reuse 1`.

## What the core does

**The items snapshot is kept up to date by change** (items.c).  The cache keeps a journal of the
items whose entries changed (`wp_cache_note`, a ring of 1024, cache.h); entries.c notes an item
before it stores a winning entry.  When the snapshot was loaded from the same cache and every
change since is still in the journal, `wp_items_get` rereads only those items
(`wp_entries_of_item`), puts them in place, and works out again only what depends on them: the
steps of changed tasks, keys (8.1) and measured minutes (6.4) of changed tasks, the order by key
(merged, not sorted again) and the sample lists (8.2).  More changes than the snapshot has records,
a journal that overflowed, or another cache: a whole load, as before.  A rolled back transaction
leaves notes of items that did not change; rereading them gives the same records.
`harness/ctests/items_patch_test.c` checks that after any run of random edits the kept snapshot
is exactly a fresh load's.

**A whole load streams.**  The cache gives the rows in primary key order, so items.c adds each
item's group as soon as the next item starts; rows that come out of order (a cache another writer
left with TEXT items) make it fall back to collecting and sorting.

**Records carry their key, rank and samples** (record.h): `key_rank` is the task's place by key
then id, so suggestions (4.5) build their table without sorting or working out keys again, and
`samples` lists the tasks that count as samples of the same key (8.2), so the "usually" notes do
not look through every task.  The length a new task gets (3.2, 3.11) finds a task of its title's key
by a binary search of the order by key (`wp_items_key_task`) and reads that task's list.

**The resume test of the own log does not checksum the whole log** (store.c).  Spec 1.7 compares
the CRC-32 of the first `pos` bytes of a log with the cache's.  For this device's own log the store
keeps the bytes it read or wrote last (`own_known`); when the log starts with exactly those bytes
the CRC is known without reading them again.  Other logs: the CRC, with slice-by-16 tables
(crc32.c).

**The JSON parser reuses its buffers** (`wp_json_work`, `wp_json_parse_with`) and reads a plain
scalar (null, true, false, an integer, a string without escapes) without building the general
parser's state; key.c and utf8.c skip ASCII bytes on a fast path.

## Where the time goes now

On the bench folder (GitHub runner numbers in the gate report): `edit` about 12 ms, `days14`
about 10 ms, `new100` about 56 ms (was 425), `warm` about 210 ms (was 478; budget 150).  The warm
start reads the whole cache: SQLite steps about 25% of it, the CRC of the other devices' logs
(56 MB with the conflict copies) 12%, checking values (1.6) and parsing JSON most of the rest.
Getting under 150 ms needs the decoded snapshot kept in the cache (or a smaller cache), which
changes what a damaged cache does; that is a design decision, not a tuning.

## The Windows app's start

The Windows app logs every start to `startup.log` in its private folder
(`%LOCALAPPDATA%\Waypoint\...`, next to the window placement file): the loader's time, wWinMain
to the core's first screen, that screen to the first frame drawn, and the total
(`shell/windows/src/startup.c`).  The file keeps about the last 64 KiB of lines.
