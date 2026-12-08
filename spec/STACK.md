# Waypoint technology stack

Decided. Building happens later, in a session on a Windows machine, from a
GitHub repository. Rule numbers refer to `SPEC.md`; layers to `HARNESS.md`.

## Parts

| Part | Technology | Notes |
|---|---|---|
| Core: every rule in `SPEC.md` | C (C11), one static library | No folder, clock, random or app-private-storage calls of its own; they come in through four interfaces (layer 1). It opens only the cache, through SQLite |
| Local database (the "cache", 1.5) | SQLite | Disposable; never synced. One table of winning values per `(item, field)`, one of read positions per log (1.7), one small table for the install id and damaged-line count (1.9). Applying an edit is one transaction. Lists and day totals are SQL queries |
| Sync format | Log files (section 1) | The only thing in the shared folder |
| Windows interface | Win32, native, drawn with Direct2D and DirectWrite | Custom-drawn to match the design canvas |
| Android interface | Kotlin, Jetpack Compose | Calls the core through JNI (Android NDK) |
| Unicode for the title key (8.1) | utf8proc, one pinned version compiled into the core | NFC, simple lowercase mapping and the White_Space property, identical on both devices; the operating system's Unicode functions are not used |
| JSON, CRC-32 | A small strict RFC 8259 parser and writer in the core; a small CRC-32 routine | Not SQLite's JSON functions: they accept extensions that differ by SQLite version, and line validity (1.3) must be identical on every build. The parser keeps each value's bytes as they appear in the line (1.5) and the text of each number (0.6) |
| Sync tool | Syncthing on Windows, Syncthing-Fork on Android | Not part of Waypoint |

## What goes where

- The core decides everything and produces every string the rule book
  defines. The two interfaces only draw what the core returns and pass
  user actions in. No rule of `SPEC.md` is implemented in an interface.
  For fields (0.7) an interface reports each input in a field (0.7: each change of the text an
  ordinary text field would hold, by whatever means) with that text, before
  number fields are filtered,
  Enter, and every other user action; the core keeps which field is
  dirty, filters number fields, and commits or discards. For a drag
  (3.6) an interface reports the task and the target it was dropped on;
  for a step move (3.8) the step and the step it was dropped before, or
  "at the end".
  With every user action (a control, a tap on a card or a note, a
  drop, Enter) an interface reports what was used as the core last described it: the action, the item, and for an
  "Undo" control the slot stamp, so that the core can apply 0.1 and 0.7
  to an action that had to wait.
- One core API, in C, used unchanged by both interfaces.

## Keeping the two interfaces uniform

Two native interfaces do not share code, so uniformity is enforced by data:

- One **design tokens** file in the repository holds every colour, font
  size, weight, radius, spacing and icon name (10.6) from the design canvas. A build step
  generates a C header and a Kotlin file from it. Neither interface
  contains a literal colour or size.
- The two fonts (Figtree, Fraunces) are bundled with both apps.
- All text comes from the core.

## Harness tooling for this stack

| Layer | Tool |
|---|---|
| 2 Tests from the TLA+ models | TLC exports, replayed by a small C or Python driver; a bounded exhaustive driver for the timer |
| 3 Reference model and random comparison | Python with Hypothesis driving the core's C API; the reference model is written in Python |
| 4 Seeded simulator | C or Python, with fake clock, folder, random and app-private-storage interfaces |
| 5 Planted bugs | Mull (mutation testing for C) |
| Memory safety | Every test run under AddressSanitizer and UndefinedBehaviorSanitizer; a fuzzer on the log-line parser (1.3) |
| 6 Rule coverage | A script over `SPEC.md` and the test sources |

The harness runs on the core alone and needs neither Windows nor Android.

## Open points for the building session

1. Android folder access. Waypoint and Syncthing-Fork must reach the same
   folder in shared storage; Waypoint most likely needs Android's "all files
   access" permission. Not yet verified on a current Android version.
2. The interfaces cannot be run in the planning session, so their look is
   checked by eye against the design canvas on the real devices.
