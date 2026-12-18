# Waypoint specification

The rule book for the implementation. Implement exactly what is written; where
something is not covered, stop and ask rather than guess. Visual layout is on
the design canvas, not here.

Tags: **[checked]** the guarantee is stated in a TLA+ model in this folder
and verified by the TLC model checker for the sizes in section 11.
**[assumed]** something the guarantees rely on and the models do not verify.
Everything else is a definition: implement it as written.

## 0. Conventions

0.1 A **time** is an integer: milliseconds since 1970-01-01T00:00:00 UTC, read
from the device's system clock. "now" is one clock reading taken at the
start of the user action or read pass; every "now" inside that action is
that same reading. Where a rule about what is shown uses "now", it is the
clock at the moment the display is refreshed. A clock reading below 0 or not below 2^53 is replaced
by 0. User actions and read passes run one at a time, each to completion;
none starts while another is in progress. A user action that had to wait
for a read pass or another action is carried out only if the control it
used is still shown and enabled when its turn comes and still stands for
the same action on the same item (a tick control that has become an
un-tick control does not, nor does a fold control (10.7) that has become
an unfold control; a step's tick control only while that step is still
shown with it, in the task view or on an unfolded card, of the same task (an
occurrence, 2.7, has its own); an "Undo" control only with the same slot
`stamp`, 7.1; a step move only if the step and the step it was dropped
before, if it was not dropped at the end, are still visible steps of the task;
a drop of a task at a position (3.6) only if the task it was dropped
before, if it was not dropped at the end, is still a visible task on the
target, in that part of that day or on the To-do list;
a "Use N" control (8.5) only with the same N; the "Save" of 6.6 only
while that task's task view is open and the task's effective `done` is
the one it had when the control was used; the Start control of the
next line (10.10) only while the next task is the same task; a control
of a glance card (10.8) only while the glance still shows that task's
card with that control; the control of a
suggested task (4.5, 3.11) only for a suggestion with the same key and
reason that is still shown on the page, added or not as it was; a day total (5.3) only
of the same day; a day of the Month view (10.9) only while that day is
shown in it; the delete control of a step of the add sheet (3.12) only
for the same step; a control that closes a
task view or a note only if it would close the same task's view or note); otherwise it is not carried
out at all. The commit of 0.7
before such an action is made first, when the action's turn comes, and
the test is made after it. A **day** is a calendar date written `YYYY-MM-DD`. "Today" is the
device's current local date, or 1970-01-01 or 9999-12-31 when the
device's date is before or after that range. The **start of today** is
the time at which the device's current local date began (local
midnight, or the first moment of the date where a clock change skips
midnight), read with "today" and replaced like a clock reading. Weekday and "next day" are plain calendar
arithmetic on the date. Tasks stay on the day they were put on; nothing rolls
over. Weekday names are English: Monday … Sunday.

0.2 **Minutes** are whole integers. A time of day is minutes after midnight,
0 to 1439.

0.3 An **item id** is a string. Generated ids are one lowercase letter (the
kind) followed by 16 lowercase hex digits from 8 random bytes. Strings
compare by their UTF-8 bytes. Wherever an order ends with "then id", ids
are in ascending order, whatever the direction of the keys before it.
Text that enters a field, by whatever means (0.7), is first turned into a sequence
of Unicode scalar values; an unpaired surrogate is dropped. Then every
code point below U+0020 and every code point from U+007F to U+009F (line
breaks and tabs included) is replaced by U+0020.

0.4 **N as text** (every N that is a number of minutes in a text this rule
book defines: "N free", "N over", "usually N", "Use N", "Keep N", "would have N free",
"took N", "Now · N" and so on; a count, as in 1.9, is written in plain
decimal digits): under 60
is `"<m> min"` (so 0 is "0 min"); otherwise a multiple of 60 is `"<h> h"`;
otherwise `"<h> h <m>"`.

0.5 A **character** is a Unicode code point. **White space** is any code
point with the Unicode White_Space property, as given by the Unicode
library bundled with the app (8.1). When byte strings are compared, a
string that is a prefix of another is the smaller.

0.6 JSON is RFC 8259. In a value, an **integer** is a JSON number written
as an optional `-` followed by digits with no leading zero (`0` itself is
allowed); no fraction, no exponent. `1.0`, `1e3` and `-0` are not integers.
Two JSON values are **equal** when they are both `null`, the same boolean,
numbers written with exactly the same characters, strings of the same code points,
arrays of the same length with equal elements in order, or objects with
the same set of member names and equal values (member order does not
matter).

0.7 **Fields.** A **number field** holds only the digits 0–9, at most
four of them. After every input (defined below) at any cursor position, its content is: the content an
ordinary text field would then have, with every character that is not a
digit removed, cut to its first four characters. Its value is that decimal number; an empty
field has no value, and an action that needs the value then does nothing.
A field that edits an existing number of minutes (a length, a budget)
shows it in plain decimal digits ("480"; a length of 0 shows "0"). Lengths (3.3), budgets (3.9) and the `m` of 6.5 and 6.6 are
entered in number fields. Titles (3.2, 3.3, 3.8) are entered in text
fields.

**Input** in a field is anything the user does in it that changes its
text, by whatever means: typing, pasting, deleting, cutting, the field's
own undo or redo, text dropped on it, text the keyboard puts in. Which
of these means a field offers, and how they behave, is left to each
interface. The test: take the whole text an ordinary text field would
hold after what the user did, cleaned as a whole by 0.3; it is input when that text differs from the content the
field had before, earlier input that is still waiting (0.1) included.
The field's content after input is that text, in a number field
filtered as above. So in a number field input whose characters are all
dropped is input, though the content stays as it was. Nothing else is
input: putting the caret in a field, moving the caret, selecting,
copying, a key that changes no text (other than Enter, which is a user
action: the commit below), deleting where there is nothing to delete,
and pasting that gives the same text are not input and are not user
actions. Input that had to wait (0.1) is input by this test as made when
the user made it, and gives the content of that moment; it makes the
field dirty when that content differs from the text the field showed
when the user made it.

Input in a field makes no edit. A field is **dirty** from the moment
input changes its content until it is committed or discarded; input that
leaves the content as it was does not make it dirty. A field that
edits an existing value (title, step title, length, budget) and is not
dirty shows that value as it is at every refresh; the inputs that create
a task or a step and the fields of 6.5 and 6.6 are empty whenever they are not
dirty. A dirty field keeps its content, whatever a read pass brings.

A field is **committed** when the user presses Enter in it; the fields of
6.5 and 6.6 instead by their "Save" controls (Enter in it does nothing). In addition, a dirty field that edits
an existing value is committed immediately before any other user action:
using any other control, input in another field (also input that leaves
its content as it was), going to
another view or day, closing the task view, the panel or a note. That
commit is a user action of its
own (its own "now", its own edit). The other action is then carried out
only if the commit did not stop at step 2 or 3 of 1.12 and the control
it used is still shown and enabled after the commit; otherwise it is not
carried out at all (a task view the user wanted to close stays open). An
"Undo" control (7.5) counts as still shown only if it offers the same
change as before the commit (the same slot `stamp`). This is the test
of 0.1, made once. Wherever this
book says that a user action "does nothing" or "is not carried out",
this commit before it is made all the same. So at
most one field that edits an existing value is dirty at a time.

A dirty create input or 6.5 field is left alone by other user actions.
The create-task inputs (one per part of each of the fourteen places for a
day in the Day view, 10.2, and one for each priority group of the To-do
list, 4.1) belong to their
place on the screen, not to the day shown: each keeps its content while
another day, number of days or view is shown, and Enter creates the task
on the day shown in its place at that moment. The create-step input belongs
to the open task view. The three inputs of the add sheet (3.12: its title,
a text field; its length, a number field; its step input, a text field)
belong to the open add sheet; they are not inputs that edit an existing
value, and are empty whenever they are not dirty. Enter in its title
input is its "Save" control, Enter in its step input adds a step (3.12),
and Enter in its length input does nothing; "Save" reads its title and
length inputs whether or not they are dirty.

Committing a field that is not dirty does nothing. Committing a dirty
field makes its action (3.2, 3.3, 3.8, 3.9, 6.5) once, with its content.
After that the field is not dirty, with one exception: when 1.12 stopped
at step 2 or 3, the field stays dirty with its content.

A dirty field is **discarded** (its content is dropped and it is not
committed) when what it belongs to stops being shown: the task view closes, by the app (10.7) or, for the
create-step input, by the user; its step is no longer a visible step of
that task; the question of 6.5 stops being shown; the add sheet closes,
for its three inputs. All dirty fields are
discarded when the app enters "Folder unavailable" mode (1.10) and when
the app closes. The app going to the background changes nothing.

## 1. Storage and sync (`WaypointStore.tla`)

The design in one sentence: the state of an install is a pure function of
the *set of valid lines* it has read from the log files, so the order of
reading, the file a line came from, reading a line twice, damaged lines and
crashes cannot make two installs that have read the same lines disagree.

### Files

1.1 The app works in one **folder** chosen in Settings. The default is the
folder `logs` in app-private storage (1.2). At every start, if the stored
folder is this default and it does not exist, the app creates it. A file in it is a **log** when its name
starts with 16 lowercase hex digits and ends with `.log`. This includes the
conflict copies a sync tool creates (`<16 hex>.sync-conflict-….log`). All
other files are ignored. Subfolders are not read.

1.2 An install has an **install id**: 16 lowercase hex digits, generated
randomly at first run and kept in app-private storage outside the folder.
Its **own log** is `<install id>.log`. App-private storage holds exactly:
the install id, the path of the folder, the snooze (6.5), the lock file
(1.13), the cache, the default folder `logs` (1.1), and files of the
interface that the core never reads (the Windows window placement). A stored install
id that is not 16 lowercase hex digits counts as none: the start is a first
run with a new id. If app-private storage cannot be read or written at
start, the app shows "Cannot open local data" and exits; if storing the
folder path fails in 3.10, it shows "Cannot use this folder".

1.3 A log is a sequence of bytes. A **line** is the bytes up to and
including a `\n` byte. A line is **valid** when, with the final `\n`
removed, it is 8 lowercase hex digits, one space, then bytes `J`, and all
of the following hold. Every other line is **invalid** and is skipped;
reading continues with the next line.

- (a) The 8 hex digits are the CRC-32 (IEEE 802.3) of the bytes of `J`.
- (b) `J` is valid UTF-8, does not start with a byte order mark, and is a
  JSON text by the grammar of RFC 8259 with nothing added (no comments, no
  trailing commas, no other extensions).
- (b2) Every string in `J`, after its escapes are decoded, is a sequence
  of Unicode scalar values: a `\u` escape for a surrogate is allowed only
  as a high surrogate directly followed by a low surrogate.
- (c) No object anywhere in `J` has two members with the same name. Names
  are compared after decoding escapes, code point by code point, so
  `"a"` and `"\u0061"` are the same name.
- (d) `J` is an object with members `l`, `c`, `d`, `w`. Other members are
  allowed and ignored.
- (e) `l` and `c` are integers (0.6) with 0 ≤ value < 2^53.
- (f) `d` is a string of exactly 16 lowercase hex digits.
- (g) `w` is a non-empty array. Each element is an array of exactly three
  entries `[item, field, value]`: `item` and `field` strings, `value` any
  JSON value. No two elements have the same `(item, field)` (compared
  after decoding escapes).
- (h) The line, its final `\n` included, is at most 65,536 bytes. (The
  app's own lines are far shorter; the limit bounds the memory a read
  pass needs for one line.)

Bytes after the last `\n` of a log are not a line and are not processed.
The validity test must be implemented by the app's own parser, the same
code on every platform (see `STACK.md`).

1.4 A valid line is an **edit**. Each element of `w` is a **write** of
`value` to field `field` of item `item`. All writes of an edit carry the
edit's **stamp** `(l, c, d)`.

### Merge

1.5 The **cache** (the local database) holds, for every `(item, field)` any
applied write has named, one winning `(stamp, value)`. **Applying a write**:
if the cache has nothing for its `(item, field)`, store it. Otherwise
compare the new `(stamp, value)` with the stored one: by `l`, then `c`, then
`d` (as strings), then by the UTF-8 bytes of the value's JSON text as it
appeared in the line; store the new one only if it is greater. **Applying
an edit** applies all its writes in one database transaction. Applying the
same edit twice changes nothing.

1.6 This is the only merge rule. Writes to items or fields this version does
not know are stored in the cache like any other. A field with no entry has
its default (section 2). A value that is not allowed for its field
(section 2) stays in the cache as it is. The **effective value** of a
field is its cache value if that is allowed, otherwise its default. Every
rule in sections 2–11 that reads a field reads its effective value. The
only places that use the raw cache value are 1.5, 1.12 step 1 and 7.2.

### Reading

1.7 A **read pass** processes the logs in the folder in this order: the
own log; then every other log whose name starts with the install id
(conflict copies of the own log and copies made by 3.10; with the own log
these are the **own-id logs**), by name; then all remaining logs, by
name. For each log name the cache remembers `pos`, the number of bytes
processed (always the position just after a `\n`, or 0), and `head`, the CRC-32 of the log's
first `pos` bytes (the CRC-32 of no bytes is 0). **Resume test** for a
log: it **passes** when the log has at least `pos` bytes and the CRC-32 of
its first `pos` bytes equals `head`; a log the cache has no entry for
passes with `pos` = 0. A log that passes is processed from `pos`. Each
line is tested (1.3); a valid one is applied (1.5). `pos` and `head`
advance past each line, valid or not, in the same database transaction as
applying it.

A log whose resume test fails has its `pos` and `head` set to 0 and is
processed again from its first byte (applying a line twice changes
nothing). A log's bytes from `pos` to its end are read before any of its lines
is applied. A log that is in the folder and cannot be opened or read to
its end during a pass is left for the next pass, none of those lines
applied; if it is an own-id log, the pass stops
there and 1.10 applies. A log that is no longer in the folder is ignored,
the own log included: the lines read from it stay in the cache. Nothing ever takes a line out of the cache
except deleting the whole cache (1.9).

1.8 **Startup**, in this order, before anything is shown: take the lock
(1.13); create the default folder if 1.1 says so; **repair** the own log: open it for appending, creating it empty
if it does not exist; if it is not empty and its last byte is not `\n`,
append one `\n` byte and flush; then run a read pass.
Afterwards a read pass runs whenever a file in the folder changes or 30
seconds have passed since the last read pass ended. The rules that say "after a read pass" (6.3) are
evaluated as the last step of the read pass itself: with the same "now",
and before any user action that was waiting.

The repair turns bytes left by an interrupted write into a complete line
(valid or not) that the read pass then handles, before the user can make
another edit.

1.9 The cache records the install id it was built for and the number N
below. The cache is found missing only when the app starts (a cache
deleted while the app runs is noticed at the next start). If the cache is missing, unreadable, records another install id,
or a cache transaction fails, the cache is deleted and a read pass
rebuilds it from empty. The read pass or edit that met the error ends
there, a pass without its last step; the rebuild is a new read pass with
its own "now", run at once, or, when the error was met by an edit made
in the last step of a pass, as soon as that pass has ended. In "Folder
unavailable" mode the rebuild is not run at once: the read pass of the
next attempt (1.10) is the rebuild. If a cache
error occurs while the cache is deleted or created, or in the read pass
that rebuilds it (the first read pass that reads a log after the cache
was deleted or found missing, its last step included), the app shows "Cannot open local data" and exits. A cache is **empty** when
it holds no entry and no log's `pos` above 0. Settings shows "N damaged
lines skipped" ("1 damaged line skipped" when N is 1), N = the number of
invalid lines met in the most recent read pass that started from an empty
cache; the line is not shown when N = 0.

1.10 **Folder unavailable.** The app enters this mode when the folder
cannot be listed or (the default folder) created, the own log cannot be
opened or created, an own-id log that is in the folder cannot be read, or
an append or flush to the own log fails (the repair of 1.8, or 1.12 step
5). In this mode: the banner
"Folder unavailable" is shown; the cache is shown as it is; no read pass
runs except the attempts below, also when a file in the folder changes; no edit is made, so every control that
would make an edit is disabled, fields included, and the question of 6.5 is not shown.
Settings stays usable for choosing another folder (3.10). Every 30 seconds,
counted from entering the mode,
the app makes an **attempt**: the startup steps of 1.8 from "create the
default folder" on. An attempt stops at its first step that fails (the
default folder cannot be created, the repair fails, the folder cannot be
listed, the pass stops at an own-id log or is ended by a cache error,
1.9); nothing after that step is
done and the mode stays. Otherwise the attempt's read pass is an ordinary
read pass, and the mode ends before the pass's last step, so 6.3 is
evaluated in that same pass.
(The repair opens the own log for appending, so a folder that can be read
but not written stays in this mode.)

### Writing

1.11 `(L, C)` is the greatest `(l, c)` over all entries in the cache. It is
never stored separately. An empty cache gives `(0, 0)`.

1.12 **Making an edit** (every user action that changes data is exactly one
edit, even when it writes several fields):

1. Drop each write whose value equals (0.6) the raw cache value of its
   `(item, field)`; a field with no cache entry counts as holding its
   default. If no write remains, stop: nothing is written.
2. The own log must be **caught up**: the resume test (1.7) on the own log
   passes and `pos` equals the log's length (a missing own log has length
   0; an own log that is in the folder and cannot be read does not pass). If it is not caught up, stop: nothing is written, the action has no
   effect, and the app runs "repair" and "read pass" of 1.8 as soon as
   the current action or read pass has ended. (An
   edit is only ever made by an install that has applied every line of
   its own log in the current folder.)
3. Let `w` be the action's "now" (0.1). If `w > L` the stamp is
   `(w, 0, install id)`, otherwise `(L, C + 1, install id)`. If `l` or `c`
   of the stamp would be 2^53 or more, stop: nothing is written and the
   action has no effect.
4. Build the line (1.3). `J` is written with no white space between
   tokens; members in the order `l`, `c`, `d`, `w`; the writes inside `w`
   in the order the action's rule names them, with the writes of a timer
   end (6.2) last: the segment, then `run`; inside a write `item`,
   `field`, `value`; object values with their members in the order
   section 2 lists them; integers as in 0.6; strings as raw UTF-8 with
   only `"`, `\` and code points below U+0020 escaped (`\"`, `\\`,
   `\u00XX` with lowercase hex).
5. Append the line to the own log (creating the file if it does not
   exist) in one write call and flush to disk. If
   the append or the flush fails or writes fewer bytes than the line, the
   app treats the action as not done: the cache is not changed, no undo
   slot is filled or emptied, and the app enters "Folder unavailable" (1.10). If the
   whole line did reach the file, the repair and read pass that end that
   mode apply it like any other line.
6. Apply the edit to the cache (1.5) and advance the own log's `pos` and
   `head` past the line, in one transaction. If the transaction fails,
   1.9 applies (the rebuild reads the line from the log) and no undo slot
   is filled or emptied.

Steps 2–6 run without a read pass in between. An install never changes any
byte already in a log and never writes to another install's log.

1.13 Only one process of an install may run: it holds an exclusive lock on a
file in app-private storage; a second process exits without showing
anything of its own; on a desktop it first brings the running process's
window to the front.

1.14 Settings shows the line "A device clock looks wrong" whenever `L`
(1.11) is more than 600000 ahead of the device clock, and at no other
time.

1.15 **Devices.** The interface tells the core the device's name (on
Windows the computer name, on Android the device's model name) after
each start. The core cleans it (0.3, 3.1); if the result is not empty
and differs from the effective `name` of this install's device item
(2.5a), one edit (1.12) writes it, with its own "now" (one clock
reading, 0.1). That edit is not a user action: it fills and empties no
undo slot, commits no field (0.7), closes nothing, and in "Folder
unavailable" mode (1.10) it is not made. When it is not made, or 1.12
stops or fails, nothing more is done for it: the name is given again at
the next start. The **other devices** are the install ids, other than
this install's, that are the `d` of the stamp of at least one entry of
the cache (an `(item, field)` with its winning write, 1.5). For each,
its **last change** is the greatest `l` among the stamps of entries
with that `d`. Settings shows, under the heading "Devices", first
"This device: <name>" for this install and then one line per other
device, ordered by last change descending, then id: "<name> · last
change <R>". <name> is the effective `name` of the device item of that
install id, or, when it is `""`, the first 8 characters of the install
id. R counts days back from the start of today S (0.1), as the app
knows no other local midnight: "today" when the last change is at or
after S (also when it is later than now); otherwise, with N the least
integer ≥ 1 for which the last change is at or after S − N × 86400000,
"yesterday" when N = 1 and "N days ago" when N ≥ 2. Settings also
shows "1 conflict copy in the folder" or "N conflict copies in the
folder" when N ≥ 1, N being the number of logs (1.1) whose name is not
exactly `<16 hex>.log` (the conflict copies of a sync tool, and the
copies made by 3.10) among the files listed by the most recent read pass
that could list the folder (0 before the first; a pass that cannot list
it changes nothing).

| | Guarantee | |
|---|---|---|
| S1 | The cache equals what applying the lines read since it was last empty gives, whatever the reading order, whatever lines were damaged, even when two devices share an install id. The cache can be deleted at any time; installs that have read the same lines show the same thing | checked |
| S2 | `(L, C)` is at least the `(l, c)` of every line the install has read since its cache was last empty | checked |
| S3 | An edit, once applied by the install that made it, is what that install shows: also when another device's clock is ahead, and when the app died between writing the line and applying it. Not between two devices that share an install id, and not after the known limit on lost own lines | checked; fails without 1.12 step 2 or with a read pass inside 1.12; fails with the bare clock as stamp |
| S4 | When edits stop and every install eventually reads every line, all installs end up identical and stay so | checked |
| S5 | An edit is applied completely or not at all | holds by 1.4–1.5: one line, one transaction |

**[assumed]** The sync tool does not lose lines: every valid line an install
has flushed eventually appears, in some log, in every install's folder. With
one writer per file this is plain file sync. If two devices do end up with
the same install id (app data cloned, or restored onto another device),
the sync tool keeps both versions as conflict copies, which 1.1 reads.

**[assumed]** App-private storage is not put back to an older state. If
it is (app data restored from a backup onto the same device), the cache
is the older cache again, without a rebuild. Wherever this rule book
speaks of the lines read "since the cache was last empty" (S1, S2), read
"up to the state the cache was put back to, and since"; wherever it says
something lasts "until the cache is rebuilt" or happens when it "is
rebuilt" (1.7, the known limits here and in section 6), a restore counts
as a rebuild.

Known limits.

- A line damaged on disk after it was written is skipped by everyone who
  reads the damaged copy; the edit survives only in caches that applied it
  before, until those caches are rebuilt.
- Two devices with the same install id are one install as far as section 6
  is concerned: the timer guarantees do not hold between them. They can
  also produce two different edits with the same stamp; 1.5 then picks the
  one with the greater value bytes on every device. The model has each
  such device's lines in a file of its own; in reality the sync tool puts
  one device's version in a conflict copy, which 1.7 reads right after the
  own log. If one of them dies between writing a line and applying it,
  and the other's line for the same field has the same or a greater stamp,
  the first one's edit may never be shown (S3 does not hold between them).
- If lines this install made can no longer be read from any log in the
  folder (its own log was lost, shrunk, replaced or left out at a folder
  change, or a line in it was damaged), the install no longer knows those
  lines once its cache is rebuilt or put back to an older state (app
  data restored from a backup). It never knew a line that it had
  written and not yet applied (the app died between steps 5 and 6 of
  1.12, or step 5 failed after the whole line reached the file) when that
  line could then no longer be read from its own log (the line was
  damaged, or the log was lost, shrunk, replaced or left out at a folder
  change, 3.10 step 2). In both cases
  it goes on without those lines. It can give a
  new edit a stamp it already used, and start a timer before the end of
  one of its own earlier segments. If the lost lines come back later, or
  other installs still hold them, an older edit of its own can replace a
  newer one, two of its segments can overlap, and a `run` write it lost
  can outrank its later ones on other installs, so that two timers keep
  running. From then on S3, U1 and the timer guarantees T1–T7 are not claimed
  for that install, nor T6 for the installs that read its lines, nor T7
  for a task that install has timed. Time in which two segments overlap
  is counted once (6.4), but a timer whose stop was lost runs on and can
  record time in which no timer ran.
- Lines from a log that later disappears from the folder, or is replaced
  by a different one, stay in this install's cache until the cache is
  rebuilt; another install that never read them does not have them.
- Every read pass computes a CRC-32 over each log up to its read position,
  and every edit over the own log. At about 150 bytes per edit this is
  reading a few megabytes after years of use.
- A device whose clock is far in the future makes its edits win. Once such a
  line has spread, every install's `L` is pinned to it until real time
  catches up; meanwhile later edits to the same field are ordered by `c`,
  which no longer reflects real time across devices. Nothing corrects this;
  1.14 warns about it.
- An edit refused by 1.12 step 3 (stamp limit reached) is lost; this needs
  a line with `l` or `c` near 2^53, which no working install writes.
- Logs are never compacted (about 150 bytes per edit).

## 2. Items

The kind of an item is decided by its whole id: `t`, `s`, `g`, `r` or
`d` followed by exactly 16 lowercase hex digits is a task, step,
segment, run or device; exactly `settings` is the settings item. Items with any other id, and
fields not listed for an item's kind, are kept in the cache and never
used. For each field the table gives the allowed values and the default
(1.6).

In this section: a **time** is an integer (0.6) with 0 ≤ t < 2^53. A
**day** is a 10-character string `YYYY-MM-DD` that names a real date of
the Gregorian calendar with year 1970–9999 (`2026-02-30` is not a day).
A **time of day** is an integer 0–1439. "16 hex" is a string of exactly 16
lowercase hex digits. An object is allowed only if it has exactly the
members listed, no more and no fewer, each with an allowed value.

2.1 **Task**, id `t` + 16 hex.

| Field | Allowed | Default |
|---|---|---|
| `title` | string of 1–200 characters with no white space at either end | `""` |
| `created` | time | 0 |
| `icon` | one of the icon names (10.6) | `"task"` |
| `prio` | integer: 0 none, 1 low, 2 medium, 3 high | 0 |
| `place` | `null`, or an object `{"day": day, "part": integer 0–3, "start": null or time of day, "at": time}` in which, if `start` is not null, `part` is `partOf(start)` | `null` |
| `pos` | integer 0 ≤ pos < 2^53: the hand position (3.6); 0 = none | 0 |
| `len` | integer 0–1440: planned minutes, 0 = no planned length | 0 |
| `done` | `null` or a time | `null` |
| `kept` | integer 0–1440; see 8.5 | 0 |
| `deleted` | `true` or `false` | `false` |
| `repeat` | `null`, or an object `{"every": e, "until": u}` with `e` one of `"day"`, `"weekday"`, `"week"`, `"month"` and `u` null or a day (2.7) | `null` |
| `occ` | `null`, or an object `{"task": task id, "day": day}` (2.7) | `null` |
| a step id (`s` + 16 hex) | `true` or `false`: that step ticked on this occurrence (2.7) | `false` |

`place = null` means the task is on the To-do list. `part`: 0 anytime,
1 morning, 2 afternoon, 3 evening. `partOf(start)` is 1 for 0–719, 2 for
720–1079, 3 for 1080–1439. `at` is the "now" of the last action of 3.2,
3.6 or 5.6 that placed the task; 3.7 does not change it. Day, part and start are one value, so a start time can never
exist without a day on any device. `pos` orders the task by hand inside
its To-do group (4.1), or inside its part of a day while it has no start
time (4.2); it is written only by 3.6 and 5.6.

2.2 **Step**, id `s` + 16 hex.

| Field | Allowed | Default |
|---|---|---|
| `task` | a string | `""` |
| `title` | as for a task | `""` |
| `icon` | as for a task | `"task"` |
| `pos` | integer 0 ≤ pos < 2^53 | 0 |
| `done` | `true` or `false` | `false` |
| `deleted` | `true` or `false` | `false` |

2.3 **Segment**, id `g` + 16 hex. One field `seg`: an object
`{"task": string, "by": 16 hex, "start": time, "end": time}` with
`end > start`, or the same object with a fifth member `"typed": true`
(a **typed** segment, 6.6). Default `null` (no segment). Written once, never changed,
except by an Undo (7.3) of a typed segment.
"A segment" in section 6 means a segment item whose effective `seg` is not
`null`.

2.4 **Run**, id `r` + install id. One field `run`: `null`, or an object
`{"task": string, "start": time}`. Default `null`. "This install's run" is
the effective `run` of the item `r` + its own install id; "another
install's run" is the effective `run` of any other run item. `task` may
be any string; one that is not the id of a task (`t` + 16 lowercase hex
digits) counts everywhere as a task that is not visible, with `done`
null and `len` 0, so 6.3 rule 2 ends such a timer.

2.5 **Settings**, id `settings`. Field `budget`: an array of exactly 7
integers 0–1440, index 0 = Monday. Default `[480,480,480,480,480,480,480]`.

2.5a **Device**, id `d` + install id. Field `name`: a string of 1 to 200
characters with no white space at either end (a clean title, 3.1).
Default `""` (no name). Only the install with that id writes it (1.15).

2.6 A task is **visible** when its `title` is not `""`, `deleted` is
`false` and it is not a series; an occurrence is visible as 2.7 says. A step is visible when its own `title` is not `""`, its `deleted`
is `false`, and its `task` is the id of a visible task or of a series
whose `title` is not `""` and whose `deleted` is `false`. Everything below
uses visible tasks and steps only, except where a rule says otherwise
(6.3 rule 1, 7.5). Edits to a deleted task are stored and stay hidden.

2.7 **Repeating tasks.** A task that is not an occurrence (below),
whose `repeat` is not null and whose `place` is not null is a **series**.
It is never shown itself; it
holds what its occurrences share. Its `place.day` is its **first day**
F. (A task whose `repeat` is not null and whose `place` is null, as
after two installs set the repeat and put it on the To-do list at the
same time, is not a series: it is a task of the To-do list like any
other, and a series again, with the new first day, once an action puts
it on a day.) Its **rule days**
are F and every day R after F, up to `until` when that is not null (a day
after `until` is not a rule day, nor is F when F is after it), on which: `day`: always;
`weekday`: R is Monday to Friday; `week`: R has the weekday of F;
`month`: R's day of the month is F's, or R is the last day of a month
that has fewer days than F's day of the month.

The **occurrence** of series S on rule day R is the task item whose id is
**occ(S, R)**: `t` followed by the 16 lowercase hex digits of the 64-bit
FNV-1a hash (offset basis `0xcbf29ce484222325`, prime
`0x100000001b3`, one byte at a time: xor, then multiply modulo 2^64) of
the 27 bytes of S (17) followed by R (10). It is that occurrence also
while the cache has no entry for it. An item whose `occ` is
`{"task": S, "day": R}` with occ(S, R) equal to its own id is that
occurrence wherever its place is (so an install finds the occurrences
of a day from the rule days of each series, and the others by their
`occ`). An
occurrence is **visible** when S is a series whose `title` is not `""`
and whose `deleted` is false, R is one of S's rule days, and the
occurrence's own `deleted` is false.

Of its own fields an occurrence uses `occ`, `place`, `pos`, `done`,
`deleted`, and for each step of S the field named by that step's id, its
**tick** on this occurrence. Its `title`, `created`, `icon`, `prio`,
`len`, `kept` and `repeat` are those of S, and its steps (4.3) are
those of S; its own entries for them are kept and never used. An
occurrence with no allowed `place` entry **follows its series**: its
place is `{day: R, part, start, at}` with `part`, `start` and `at` of
S's `place` (1.12 step 1 still compares a write of its `place` with
`null`). Every edit that writes a field of an occurrence, or starts a
timer on it (6.1), writes its `occ`, `{"task": S, "day": R}`, right
before its first write that names the occurrence (or before the `run`
write); this write is not repeated below.

**This one or all.** On an occurrence, 3.3, 3.8 (other than tick and
un-tick), 3.13 and 8.5 write S's fields, and 3.6 and 3.7 write S's
`place` where they say so; every other action writes the occurrence's
own fields. Two installs that act on the same occurrence write to the
same item, so there is never a second task for one day of a series.
The rule days are computed on each device from the cache; no occurrence
is written ahead. (Known limit: a task id that equals occ(S, R) by chance,
about 2^-64 for one pair of ids, is taken for that occurrence.)

## 3. User actions

Each action is one edit (1.12), with its writes in the order the rule
names them. If 1.12 stops without writing, the action has no effect of
any kind (what then happens to the field that was committed is in 0.7).
The two exceptions are in 7.3 and 8.5, and they are for a
write dropped by 1.12 step 1 only: when 1.12 stops at step 2 or 3, or
fails in step 5 or 6, the tap itself does not empty the undo slot or
close the opened note (8.5 can still close the note for its other
reasons). "Timer rule" means: if this install's timer
is on this task, the edit also ends the timer as in 6.2.

3.1 **Clean a title**: remove white space at both ends; if longer than 200
characters keep the first 200 and remove white space at the end again.

3.2 **Create a task** with the content of a create-task input: clean it; if empty do nothing.
Otherwise generate an id and write `created = now`, `title`; and, if it was
created inside a part of a day shown, `place = {day, part, start: null,
at: now}`; if it was created in the input of a To-do group with priority
`q` > 0 (4.1), `prio = q`; if the key of the title has a `U` (8.3),
computed before the edit, `len = U`.

3.3 **Edit** title (clean it; empty: do nothing), icon, priority, or length
(integer minutes; values below 0 become 0, above 1440 become 1440): write
that field. The icon control offers only the icons of 10.6 and the
priority control only 0–3. On an occurrence (2.7) the field written is
its series'.

3.4 **Tick** a task: write `done = now`; timer rule. **Un-tick**: write
`done = null`. Segments stay. On an occurrence these are its own fields
(2.7), as for 3.5.

3.5 **Delete** a task: write `deleted = true`; timer rule. No confirmation
is asked.

3.6 **Put a task somewhere** (done tasks too). The **targets** are the
To-do list and each part `p` of each day `D`. There are two ways: by
dragging the card onto a target, wherever the design canvas shows the
card and the target on one screen, where it is dropped at a **position**:
before a card of the target (the card of another task, or its own), or
at the target's end; and from the task view (10.7), which has a "To-do"
control and a control that puts the task on a chosen day (1970-01-01 to
9999-12-31) and part, with no position. The task's **new place**:

- the To-do list: `null`;
- part `p` of day `D`: if the task is already on `D` in part `p`, its
  place as it is; otherwise `{day: D, part: p, start: s, at: now}` where
  `s` is the task's current `start` if that is not null and
  `partOf(start) = p`, else `null`.

The task is **already there** when it is on the To-do list and the
target is the To-do list, or it is on `D` in part `p` and the target is
part `p` of `D`. Its **hand list** is the tasks other than
itself that the To-do list shows (4.1) with the task's `prio`, or, for part `p` of `D`, that are on `D` in part `p` with `start`
null; in the order of 4.1 or 4.2. Then:

- With no position, or when the new place has a start time: if the task
  is already there, do nothing; otherwise write `place` = the new place,
  then `pos = 0`.
- With a position, when the new place has no start time: the task goes
  into its hand list right after the tasks of that list that the target
  shows before the card it was dropped before (after all of them when it
  was dropped at the end). If the task is already there and the list
  with it is in the order it had, do nothing. Otherwise one edit writes
  `place` = the new place, unless the task is already there, then `pos`
  = 1, 2, 3, … to the tasks of the new hand list from first to last
  (1.12 step 1 drops the unchanged ones).

An occurrence (2.7) is never put on the To-do list: its task view has no
"To-do" control and a drop of its card on the To-do list does nothing.
For an occurrence that follows its series, the task view's control with
the occurrence's own day and another part writes the series' `place`
instead: `{day, part: p, start, at}` with S's `day` and `at`, and `start`
as for the new place above (no `pos`); a drag, and any other day, give
the occurrence its own place as above.

So a task with a start time keeps its place in the order by `start`
(4.2), and a drop never changes `prio`: dropped before a card of
another group of the To-do list, or before a task with a start time,
the task goes to the nearest end of its own hand list. 3.3 and 3.7
leave `pos` as it is.

3.7 **Set a start time** `s` on a task that is on a day: `place` with
`start = s`, `part = partOf(s)`, `day` and `at` unchanged. **Clear** it:
`start = null`, everything else unchanged. A task on the To-do list has no
start-time control. On an occurrence that follows its series (2.7) the
`place` written is the series' (its `day` and `at` unchanged).

3.8 **Steps**. Create (clean the title; empty: do nothing): generate an
id and write `task`, `title`, and `pos` = 1 + the largest `pos` among the
task's visible steps (at most 2^53 − 1), or 1 if there are none. Edit
title (clean it; empty: do nothing) or icon: write that field; the
icon control offers only the icons of 10.6. Tick / un-tick: `done = true /
false`, from the task view or from the card of the task while the card
is unfolded (10.7); both are the same action. On an occurrence (2.7) its
steps are its series', and tick / un-tick write the occurrence's tick of
that step (the field named by the step id) instead of `done`; a new
step's `pos` counts the series' steps. Delete: `deleted = true`. **Move** a step to a new place in the
list of 4.3, given as "before step s" (s another visible step of the
task) or "at the end": one edit that writes `pos` = 1, 2, 3, … to the task's visible
steps, in their new order from first to last (1.12 step 1 drops the
unchanged ones). Moving a step to the place it already has does nothing.
Steps have no Undo.

3.9 **Change a budget** (integer minutes; values below 0 become 0, above
1440 become 1440): write the whole `budget` array.

3.10 **Change the folder** to `F` (Settings). In this order:

1. If `F` is the folder in use (its absolute path equals the stored
   path, compared as text), stop: nothing is done. If `F` cannot be
   listed and written, show "Cannot use this folder" and stop.
2. Copy every log of the current folder into `F`, in order of name. If `F`
   already has a file of that name: with identical bytes, skip it; with
   different bytes, copy it instead under the name
   `<first 16 characters of the name>.from-<now>-<k>.log` (`<now>` and
   `<k>` in decimal digits), `k` = the
   smallest integer ≥ 0 for which no file of that name is in `F`. Flush.
   If writing a copy fails, show "Cannot use this folder" and stop; the
   current folder stays in use, and what was written to `F` so far,
   an incomplete copy included, is left there. A log of the current folder that cannot
   be read to its end is left out, and nothing of it is written to `F`
   (a log is read whole before its copy is written); if the current folder cannot be listed, nothing
   is copied. A same-name file in `F` that cannot be read counts as having
   different bytes.
3. Store `F` as the folder, forget every log's `pos` and `head` (1.7),
   and restart the app: it closes (so 7.4 and 0.7 apply as for any
   closing) and starts again (1.8). The cache is kept. If forgetting
   `pos` and `head` fails as a cache transaction, the cache is deleted
   (1.9) and the app restarts all the same; the read pass of the start
   is then the rebuild.

"Cannot use this folder" is shown in Settings until the user's next
action, whatever that action does. The old folder is left as it is. Because the cache is kept and every
readable log is carried over, nothing shown disappears from this install.
Lines that were in a log left out and had been applied are still in this
install's cache, and reach other installs only if that log gets into `F`
some other way. A line of the own log that was left out before it was
applied is the case of the known limit on lost own lines in section 1.

3.11 **Add a suggested task** (4.5), with the "+" control of a
suggestion that is not added: generate an id and write `created = now`,
`title` and `icon` of the suggestion, and `len`: the `U` (8.3) of the
key of the suggestion's title, computed before the edit, if it has one,
otherwise the `len` of the suggestion (so the task goes on the To-do
list, with no priority; 1.12 step 1 drops an `icon` of `"task"` and a
`len` of 0). When steps 5 and 6 of 1.12 succeeded, the new task,
with the key of its title, becomes an added task (4.5). **Take it
back**, with the control of a suggestion that is added: one edit that
deletes (3.5) every added task that counts and has the suggestion's
key, in order of id (so the line "Deleted <title> · Undo" of 7.5 is
offered).

3.12 **Add a task with the add sheet.** The add sheet (10.2) holds a
**draft**, in memory only: its title input, an icon (a name of 10.6), a
priority 0–3, a place (the To-do list, or a day 1970-01-01 to 9999-12-31
and a part 0–3), a start time (null or a time of day; only on a day, and
then the part is `partOf(start)`), its length input, and a list of
**draft steps**, each a cleaned title (3.1) and a key, an integer that is
1 for the first draft step the sheet gets, 2 for the next and so on, never
reused while the sheet is open. Opening the add sheet from a control that
names a day and part gives the draft that day and part, from one that
names the To-do list the To-do list; it starts with icon `task`, priority
0, no start time, empty inputs and no draft steps. Its controls make no
edit, except "Save":

- the icon control offers the icons of 10.6 and sets the icon; the
  priority control offers 0–3 and sets the priority;
- the "To-do" control puts the draft on the To-do list (no start time);
  the day control puts it on a chosen day and part: the start time stays
  only if it is not null and `partOf(start)` is that part, else it is null;
- the start-time control, only while the draft is on a day, sets the start
  time `s` and the part `partOf(s)`; its clear control sets it to null;
- Enter in the step input: clean its content (3.1); if empty, or the draft
  has 100 draft steps, do nothing; otherwise add a draft step with that
  title and the next key at the end of the list, and the step input is
  empty again (not dirty);
- the delete control of a draft step takes it out of the list;
- **"Cancel"** closes the add sheet; nothing is written;
- **"Save"**: clean the title input's content (3.1); if empty do nothing.
  Otherwise one edit writes, for a new task with a generated id: `created
  = now`, `title`, `icon`, `prio`, `len` = the value of the length input
  (above 1440 becomes 1440; no value: 0), and on a day `place = {day,
  part, start, at: now}` (1.12 step 1 drops an `icon` of `"task"`, a
  `prio` of 0 and a `len` of 0); then, for each draft step in the order of
  the list, for a new step with a generated id, `task`, `title` and `pos`
  = 1, 2, 3, … in that order. The ids are generated in that order, the
  task's first. When steps 5 and 6 of 1.12 succeeded the add sheet
  closes. "Save" is disabled in "Folder unavailable" mode (1.10), as every
  control that makes an edit; the other controls of the add sheet stay
  enabled, its inputs do not (1.10).

A task made with the add sheet has no Undo (U3, as 3.2), and comes after
the tasks of its part or To-do group that were put in order by hand (4.1,
4.2: `pos` 0).

3.13 **Set the repeat**, a control of the task view (10.7) shown for a task
on a day and for an occurrence. It offers Never, Every day, Every
weekday, Every week and Every month (`every` `"day"`, `"weekday"`,
`"week"`, `"month"`). On a task that is not an occurrence, with a rule:
one edit writes `repeat = {"every": e, "until": null}`, then, for its
first occurrence X = occ(T, D) (D the task's day): `occ`, `done` = the
task's `done`, `pos` = the task's `pos`, and `true` to the tick of each
visible step of the task whose `done` is true; timer rule. The task becomes a
series; X shows in its place, and the task view of the task, open while
the control was used, is then X's (its card folded or unfolded as the
task's was). Never does nothing on such a task. On an
occurrence of S on rule day R: a rule writes S's `repeat = {"every": e,
"until": null}`; Never writes S's `repeat = {"every": e, "until": R}`
with S's `every` (the repeat stops after this one). The control shows,
for an occurrence, S's `every`, or Never when `until` is not null and is
not after R; for any other task, Never. No Undo (U3).

## 4. Lists


4.1 To-do list: visible tasks with `place = null` and `done = null`, in
groups under the headings "High", "Medium", "Low", "To-do" (`prio`
3, 2, 1, 0); inside a group first the tasks with `pos` > 0, by `pos`
ascending, then `created` ascending, then id; then the tasks with
`pos` = 0, by `created` ascending, then id. After them a group under
the heading "Done": visible tasks with `place = null` and `done` at or
after the start of today (0.1), by `done` descending, then id. A task
with `place = null` that was ticked before the start of today is not on
the list (it is kept; no view shows it). The four priority groups are
always shown, also with no task; each has its own input for creating a
task (3.2). The "Done" group is shown only when it has a task.
An interface may show the "Done" group folded, its heading only, until
the user opens it.

4.2 A day: visible tasks with `place.day` = that day, in parts 0, 1, 2, 3.
Inside a part: first tasks with a start time, by `start` ascending, then
`place.at` ascending, then id; then tasks without one: first those with
`pos` > 0, by `pos` ascending, then `place.at` ascending, then id; then
those with `pos` = 0, by `place.at` ascending, then id. Done tasks keep
their position. The tasks on a day include the visible occurrences (2.7)
whose place is on it: those of the rule day that follow their series,
and those with an own place on that day.

4.3 Steps of a task: visible steps by `pos` ascending, then id. For an
occurrence (2.7), the steps of its series, each ticked when its tick on
the occurrence is true (where this book reads a step's `done` for a task).

4.4 A card shows the start time only when `start` is not null, and the
length only when `len > 0`.

4.5 **Suggested tasks.** `T` is today. The **recent days** are the 28
days before `T` (`T` − 28 to `T` − 1). A **history task** is a visible
task with `done` not null whose `place.day` is a recent day; the
**latest** of a set of history tasks is the one with the greatest
`place.day`, then the greatest `done`, then the greatest id. Keys are
those of 8.1; the key of a text is computed as that of a title.

Recent days before 1970-01-01 do not exist and hold no task.

The **added tasks** are a list kept in memory only of task ids, each
with a key, emptied when the app starts, when the local date changes
(9.1) and by the "Show other suggestions" control (below); 3.11 adds to
it. An added task **counts** while it is visible, its `place` is null,
its `done` is null and the key of its title equals its key in the list. A key
is **taken** when a visible task with that key that is not an added task
that counts is on the To-do list (4.1, "Done" included) or has
`place.day` ≥ `T`. A key is also taken when it is the key of the `title`
of a series (2.7) whose `title` is not `""` and whose `deleted` is
false, and of which one of these holds: its `repeat.until` is null, its
`repeat.until` is ≥ `T`, or its `place.day` is ≥ `T`. (A series is not
visible, and its occurrence of a day has no entry in the cache until an
edit names it; so a task that still repeats is not suggested from its
own past days, whatever was done to the occurrence of today.) In the
test that leaves a next step out (1 below), a series whose `title` is
not `""` and whose `deleted` is false counts as a visible task with the
key of its `title` and its `created`, for its occurrences.

The **candidates** are, in this order, each a title, an icon, a length
and a reason:

1. Next steps: for each visible task `X` with `done` null that has a
   visible step with `done` true and one with `done` false, and whose
   `place` is null or whose `place.day` is `T` or a recent day; in order
   of `X`'s `created` descending, then id: the title of its first
   visible step with `done` false (4.3), `X`'s icon, length 0, reason
   "Next step of <X's title>". Such a candidate is left out when a
   visible task with the key of its title, other than an added task that
   counts, has a `created` greater than `X`'s `created`.
2. Weekdays: for `W` the weekday of `T`, then of the day after `T` (only
   the first when `T` is 9999-12-31); for each key `K` with history
   tasks on at least 3 recent days whose weekday is `W`, ordered by that
   number of days descending, then by `K` (bytes, ascending): the title,
   icon and `len` of the latest history task with key `K` on a recent
   day whose weekday is `W`, reason "Usual on <W>s" ("Usual on
   Sundays").
3. Parts: for each key `K` and part `p` of 1–3 such that history tasks
   with key `K` are in part `p` on at least 4 recent days, ordered by
   that number of days descending, then `p` ascending, then `K`: the
   title, icon and `len` of the latest history task with key `K` in part
   `p`, reason "Usual in the morning", "Usual in the afternoon" or
   "Usual in the evening".

The **suggestions** are the candidates in that order, leaving out a
candidate whose title's key is taken or is the key of an earlier
candidate kept. A suggestion is **added** when an added task that counts
has its title's key; its control then takes it back (3.11), otherwise
it adds it.

The suggestions are recomputed whenever what is shown is (after every
edit and read pass). They are shown in pages of three: page `k` shows
suggestions 3`k` to 3`k` + 2. The **page** is a number kept in memory
only, 0 when the app starts and when the local date changes; whenever 3
× page is not below the number of suggestions, the page is set to 0.
The "Show other suggestions" control, with `n` the number of
suggestions and `s` the page before it acts: sets the page to `s` + 1
if 3(`s` + 1) < `n`, else to 0; then empties the added tasks. It is not
an edit and makes no change to the items; it stays enabled in "Folder
unavailable" mode (1.10), where the controls of 3.11 are disabled.
Wherever the To-do list is shown (10.2), and while
there is at least one suggestion, it is followed by the heading
"Suggested tasks", the line "From your own history", the "Show other
suggestions" control, and the suggestions of the page shown, each with
its icon, title, reason and its control.

## 5. Does the day fit (`WaypointMove.tla`)

5.1 Budget of a day = `budget[weekday]`. Load = sum of `len` of visible
tasks on it, done or not. Free = budget − load.

5.2 Day line: free > 0 shows "N free"; free = 0 shows "Fits exactly";
free < 0 shows "N over" in amber, N = −free.

5.3 On a day D that is today or later and has free < 0, a task is
**offered** for moving when it is visible, on D, `done` is null, `start` is
null, `len > 0`, and it is not the task of this install's own run. The
destination is the calendar day after D (no task is offered when D is
9999-12-31, which has no day after it). The day total is tappable when at
least one task is offered; tapping it opens the **panel** of D, the list
of D's offers. Each offer shows the task's title and its length text (10.7),
then the lines and the button of 5.4. The panel closes when no task of
its day is offered any more.

5.4 For each offer: `src = free(D) + len`, `dst = free(D + 1) − len`.
First line: `src > 0` "<weekday of D> then has N free"; `src = 0`
"<weekday of D> then fits exactly"; `src < 0` "<weekday of D> is still N
over" in amber. If `dst < 0`, a second amber line "<weekday of D + 1>
would be N over" (N = −dst). The Move button is primary (blue) when
`src ≥ 0` and `dst ≥ 0`; otherwise outlined, and still enabled.

5.5 Offers are listed blue first, then by `len` descending, then id.

5.6 The panel is recomputed after every edit and every read pass. A tap on
Move acts only if the task is still offered at that moment; then it writes
`place = {day: D + 1, part: unchanged, start: null, at: now}`, then
`pos = 0`.

| | Guarantee (all on one device, at the moment of the move) | |
|---|---|---|
| M1 | A start time exists only on a task that has a day | holds on every device by 2.1 |
| M1b | Day totals count every visible task on the day, done or not | checked |
| M1c | The button is blue exactly when the move would leave both days fitting | checked |
| M2 | Move only moves a task that is on an over day, not done, without start time, with a length; it lands on the next day; done, start and length are untouched. Every such task is offered, except the task this install is timing, tasks on days before today, and tasks on 9999-12-31 (the first two conditions are not in the model) | checked |
| M3 | Every offered move makes the over day less over | checked |
| M4 | Right after a blue move, neither day is over | checked; fails if only the source day is looked at |

Not in the model: 5.5, the `at` value, the "own run" condition, "today or
later", and visibility (the model has no deleted or untitled task). A move made on another device at the same time can still leave
D + 1 over.

## 6. Timer and measured time (`WaypointTimer.tla`)

6.1 An install has at most one timer: its own `run` field (2.4).
**Starting** a timer on task X is allowed when X is visible and its `done`
is null. If this install's run is already on X, do nothing. If it is on
another task, that timer is ended (6.2, `x` = now) in the same edit: the
edit then holds the segment write of 6.2, if there is one, and a single
`run` write, the new run (6.2's `run = null` is left out). The new run is
`{task: X, start: max(now, E)}` where `E` is the greatest `end` among
segments that are not typed and whose `by` is this install id, including the one written by this
edit if there is one (0 if none). The timer
keeps running while the app is closed.

6.2 **Ending** this install's timer with wanted end `x`: let
`e = max(run.start, min(x, now))`. In one edit: if `e > run.start`, write a
new segment `{task: run.task, by: install id, start: run.start, end: e}`;
and write `run = null`. A timer ends in exactly these ways:

| Cause | `x` |
|---|---|
| The user stops it | now |
| The user starts a timer on another task here (6.1) | now |
| The user ticks its task here (3.4), same edit | now |
| The user deletes its task here (3.5), same edit | now |
| Correction (6.5) | `run.start + m × 60000` |
| After a read pass (6.3) | see 6.3 |

6.3 **After a read pass**, if this install's `run` is not null, test in
this order and end the timer at the first that holds:

1. Its task's `done` is not null (whether or not the task is visible):
   `x` = that `done` time.
2. Its task is not visible: `x` = now.
3. Some other install's `run` is not null and the stamp of that `run` entry
   in the cache is greater than the stamp of this install's own `run`
   entry: `x` = the `start` in that other `run` (if several, the one with
   the greatest stamp; if two of those have equal stamps, the one whose
   entry is the greater in the order of 1.5).

An install never ends, edits or displays another install's timer. While
the app is in "Folder unavailable" mode 6.3 is not evaluated; it is
evaluated in the pass that ends the mode (1.10).

6.4 **Measured minutes** of a task: take all segments whose `task` is its
id, from all installs; compute the total length in milliseconds of the
union of their `[start, end)` intervals; divide by 60000 and round down.

6.5 **Forgotten timer.** **Elapsed minutes** of the running timer are
`max(0, floor((now − run.start) / 60000))`. Threshold `T`, computed from
the task's `len` each time it is needed: if `len > 0`,
`max(2 × len, len + 30)`; otherwise 120. The install keeps a **snooze** in
app-private storage: `null`, or a pair `(start, minutes)`. The snooze
counts only while `start` equals the current `run.start` (also when that
is a later timer with the same `start`); otherwise it is treated as
`null`. While the timer runs and the app is open, the question
"Did you forget this timer?" is shown when elapsed minutes ≥ the snooze's
`minutes`, or ≥ `T` when there is no snooze. It offers:

- "Still working": snooze = `(run.start, elapsed minutes + T)`;
- "Stop now": end with `x` = now;
- a number field labelled "Minutes actually spent" with a "Save"
  control. On "Save", if the field has a value `m` (0.7) with
  0 ≤ `m` ≤ elapsed minutes at that moment: end with
  `x = run.start + m × 60000`. Otherwise no edit is made and the question
  stays; the field is then empty (0.7).

If the timer ends another way while the question shows, the question is
dismissed.

6.6 **Time entered after the fact.** A task is **untimed today** when it
is visible, its `done` is not null and not before the start of today, no
segment (typed or not, of any install) has its id as `task`, and it is
not the task of this install's run. The task view of such a task shows
a number field labelled "How long did it take?" with a "Save" control;
the field is empty whenever it is not dirty and is committed only by
"Save" (Enter in it does nothing), as the field of 6.5. On "Save", if
the field has a value `m` (0.7) with 1 ≤ `m` ≤ 1440 and the task is
still untimed today: one edit writes a new segment item (generated id)
`seg = {task: X, by: install id, start: max(0, done − m × 60000), end:
done, typed: true}`, with `done` the task's effective `done`; when that
`start` equals `done` no edit is made. Otherwise no edit is made; the
field is then empty (0.7). The field is never prefilled, and it is
discarded when it stops being shown (its task view closes, or the task
stops being untimed today, by a read pass or a date change too). The
question of 6.5 and this field can both be shown; each has its own
"Save". Un-ticking leaves a typed segment as it is; a task that has a
segment is never untimed today again, unless an Undo (7.3) empties it. A typed segment counts
in measured minutes (6.4) like any other; it is not a timer and T1–T7
are about the segments that are not typed (a typed segment may overlap
one of the same install).

| | Guarantee | |
|---|---|---|
| T1 | No install that can make edits times a task it knows to be done (rule 1 of 6.3 and the timer rule of 3.4; rule 2, visibility, is not in the model) | checked, also with clocks that jump (two installs, one tick) |
| T2 | Every segment that is not typed has positive length (a typed one has by 2.3; not in the model) | checked, also with clocks that jump |
| T2b | Every segment that is not typed ends in its install's past. Every timer end uses exactly the `x` of the 6.2 table: a timer ended by rule 1 of 6.3 does not run past the `done` time, one ended by rule 3 not past the other run's `start`, one ended by a correction not past `run.start + m` minutes; rule 3 fires only for a run with a greater stamp, rule 1 only when the task is done in the cache | checked for clocks that do not jump (rule 2 is not in the model and ends at now) |
| T3 | One install's segments that are not typed never overlap (except after the known limit on lost own lines in section 1) | checked, also with tick, un-tick, start again, and with switching tasks. The `max(now, E)` of 6.1 matters only when the clock goes back; that is checked in the three one-install configs with jumping clocks (start again, un-tick, switch) and, for a timer ended by rule 3 or rule 1 of 6.3, in `_jumpsR` and `_jumpsD` |
| T4 | For each install and task, counting segments that are not typed: recorded time + time taken off by a correction or by an event from another device = time its timer ran (see the known limit on a cache rebuild below and the one on lost own lines in section 1). So an install never records time its timer did not run | checked for clocks that do not jump |
| T4b | In purely local use (timers ended only by stopping or ticking here) recorded time is exactly the time the timer ran (same two known limits as T4) | checked for clocks that do not jump |
| T5 | An install's `run` entry always matches its real timer | holds because ending is one edit (S5); checked as a model sanity check |
| T6 | Once every install has read every other install's latest `run` and can make edits, at most one timer is running | checked, also with clocks that jump |
| T7 | When device clocks agree, measured minutes of a task counting only segments that are not typed never exceed the time a timer really ran on it, even if two devices timed it at once | checked with equal clocks |

**[assumed]** for T2b, T4, T4b, T7: a device's clock does not jump.

Typed segments (6.6) are not in the model: 6.1's `E` and 6.3 never read
them. Installs of an earlier version read a typed segment as `null`
(1.6) and show measured minutes and "usually" without it.

None of T1–T7 is claimed for an install after the known limit on lost own
lines in section 1, nor T6 for the installs that read its lines, nor T7
for a task that install has timed; the rows
that name that limit only repeat this.

Known limits.

- If a clock jumps forward while a timer runs, the segment is too long; 6.5
  is the safety net. If it jumps back, time is lost.
- When device clocks disagree by `k`, measured minutes of a task timed on
  both devices can be off by up to `k` per change of device, in either
  direction.
- "Greater stamp" in 6.3 follows device clocks, so a device whose clock is
  ahead wins. A timer ended by 6.3 rule 3 can lose time when the other
  device's clock is behind.
- A timer on an install that is removed, or whose app data is lost, is
  never ended: its time is lost.
- While an install is in "Folder unavailable" mode, or its edit is refused
  by 1.12 step 3, it cannot end its timer; T1 and T6 wait until it can.
- If the cache is rebuilt (1.9) while lines it held cannot be read from
  the folder (a log is missing or cannot be read, or lines were damaged,
  cut off or replaced), 6.3 is evaluated without those lines: a timer can
  then be ended, and time taken off, by a tick that a missing line had
  undone or because the task's title is in a missing line. A segment
  whose line is gone is no longer counted, so T4 and T4b do not hold for
  it.
  Lines that come back are read at a later pass; the ended timer does
  not come back.
- The result can depend on the order in which lines arrive. Example: C
  ticks X at 10:05, B starts a timer at 10:20. If A reads B's line first,
  A's segment runs to 10:20; if it reads C's first, to 10:05. All devices
  still agree on the outcome, since the segment is itself a line.
- A task deleted or emptied of its title on another device ends the timer
  only when this install reads that line, at that moment's "now".
- In the model, stamps are a logical counter; deletion (6.3 rule 2) and
  the 6.5 thresholds are left out. The model delivers lines one at a time:
  `done` values in every order, and one install's `run` values in the
  order they were written, with gaps. So the order of the tests in 6.3
  and "the one with the greatest stamp" are one of the orders it covers,
  not a separate check, and an older `run` value read after a newer one
  (a log read again, 1.7 and 3.10) is not in the model: there the cache
  keeps the newer value (1.5) and rule 3 is tested on the cache.

## 7. Undo (`WaypointUndo.tla`)

7.1 There is one undo slot per task for each of the fields `place`, `len`
and `deleted`, and one for the field `seg` of each segment item written
by 6.6 on this install (its `before` is `null`). A slot is empty or holds `{before, after, stamp}`. When an
edit made by a user action of section 3, 5.6, 6.6 or 8.5 on this install writes
one of these fields (the write survived 1.12 step 1), the slot is set to
`before` = the field's effective value just before the edit, `after` = the
value written, `stamp` = the edit's stamp. One exception: a `place` write
that does not change the task's day (both `null`, or both the same `day`)
empties the slot instead; so does a `place` write made by 3.2. A `len`
write made by 3.2 fills and empties no slot. The
edit of 3.11 that adds a suggested task fills and empties no slot. If the
edit wrote nothing for the field, the slot is left as it is. Undo itself
does not fill a slot.

7.2 Undo is **on offer** for a field when its slot is not empty, the
stamp of that field's entry in the cache equals the slot's `stamp`, and
the raw cache value equals (0.6) the slot's `after`. Nothing else is
tested. So any other write that wins the field, from this or another
install, takes the offer away; a later write of the same value takes it
away because its stamp differs.

7.3 Undo is one edit writing the field back to `before`; it empties the
slot, also when 1.12 step 1 drops the write. (An Undo of `place` leaves
`pos` as it is.)

7.4 Slots live in memory only: never on disk, never in the log. They are
gone when the app closes, and all are emptied when the local date changes.
A slot is also emptied once the clock (0.1) reads at least 10000 (10
seconds) past the `l` of its `stamp`, so an offer shows for about 10
seconds after the change. (`l` is the clock time of the edit unless
another install's clock was ahead; then the offer can stay up to that
much longer, at most what 1.14 allows.)

7.5 Where an offer is shown. `len`, only while the task is visible: on
the task's card (for a series, on the card of each of its visible occurrences), "Changed from N · Undo" (N = `before` as text, 0.4; when
`before` is 0, "Changed from no length · Undo"). `place`, only while the
task is visible: a line at the top of the day (or To-do list) the task
left, "Moved <title> to <weekday of the new day, or 'To-do'> · Undo"; if several are on offer for that day (or for the To-do list), only the one with the greatest slot
stamp. `deleted`, only when `before` is `false`: one line at the bottom of
the screen, "Deleted <title> · Undo", for the delete on offer with the greatest
slot stamp. This line is about a task that is not visible; it uses the
task's effective `title`. `seg`, only while its task is visible: on the
task's card, "Saved N · Undo" (N = the minutes of `after`, `(end −
start) / 60000` rounded down, as text, 0.4).

| | Guarantee | |
|---|---|---|
| U1 | Undo is on offer only for the user's own latest change of that field, while the field still holds exactly that write. Not after an edit to that field failed in step 5 or 6 of 1.12 and its line, once in the log, could later not be read (the known limit on lost own lines in section 1) | checked, including another write with the same stamp |
| U2 | An Undo whose edit was written and applied (steps 5 and 6 of 1.12 succeeded), or whose write step 1 dropped, restores exactly the value before that change, touches no other field, and is then no longer on offer | checked, except an Undo whose write step 1 dropped, which the model cannot reach; the model also checks that every Undo on offer in it can be taken, up to the model's write limit, and then changes something (`UndoLive`), which is a check on the model and not a guarantee about the app: there 7.5, 0.1, 0.7, 1.10 and 1.12 decide whether an offered Undo can be used |
| U3 | Right after a user action other than Undo changes `len` or `deleted`, or moves an existing task to another day or to or from the To-do list, and its edit was written and applied (steps 5 and 6 of 1.12 succeeded), Undo for it is on offer. The same for the typed segment of 6.6. Creating a task (3.2, 3.11), `place` changes within a day and the hand order (`pos`, 3.6) give no Undo | checked, except creating a task, which is not in the model |
| U4 | After the app closes or the date changes, no Undo is on offer | checked; the model also checks that closing or a date change empties something whenever a slot is filled (`ExpireLive`), a check on the model |

## 8. "Usually"

8.1 The **key** of a task is its title after: Unicode NFC normalisation;
replacing each run of white space by one space; replacing every code
point by its Unicode simple lowercase mapping. Normalisation and
lowercasing come from the Unicode library bundled with the app
(`STACK.md`), the same version on every platform, never from the
operating system. Tasks with equal keys are
"tasks like this". Keys are computed on the device and never stored or
synced.

8.2 Samples for a task X: visible tasks other than X with the same key,
`done` not null, and measured minutes ≥ 1; ordered by `done` descending,
then id; the first three. With fewer than two, X has no "usually".
The samples and the `U` of a key K are those of a task with key K that
is not one of its own samples (so of a task that does not exist yet:
3.2, 3.11).

8.3 Otherwise sort the samples' measured minutes; with three, `m` is the
middle one; with two, `m` is the greater (people underestimate more often
than they overestimate). "Usually" `U = min(1440, max(5, floor((m + 2) / 5) × 5))`.

8.4 Note on a card, only for a visible task with `done` null:

- no `U`, `len > 0`: "· guess" in grey;
- no `U`, `len = 0`: no note;
- `U` exists and `|U − len| < 10`: no note;
- `U` exists, `|U − len| ≥ 10`, `kept ≠ U`: "· usually N" in amber, tappable;
- `U` exists, `|U − len| ≥ 10`, `kept = U`: "· usually N" in grey, tappable.

8.5 Tapping the note opens it with "Use N" and "Keep N'" (N' = `len`;
when `len` is 0 the control reads "Keep no length"). N is
the `U` shown when the note was opened. "Use N" writes `len = N`. "Keep"
writes `kept = N`. N' is the task's `len` at each moment. The opened note
closes after either tap, also when 1.12 step 1 drops the write, and
whenever 8.4 no longer gives the task a "usually" note or the task's card
becomes the running card.

8.6 The opened note shows two lines above "Use N" and "Keep N'", in this
order:

1. "Last three times: a · b · c" (three samples) or "Last two times:
   a · b" (two) in grey: the measured minutes (6.4) of the samples of
   8.2, in the order of 8.2, each as text (0.4).
2. Only for a task on a day D, with W the weekday of D and
   `r = free(D) − (N − len)` (5.1): `r > 0` "W would have r free" in
   grey; `r = 0` "W would fit exactly" in grey; `r < 0` "W would be −r
   over" in amber. A task with no day has no second line.

Both lines are recomputed at each moment, as N' is; N is the one of 8.5.

## 9. Midnight

9.1 When the local date changes while the app is open: "today" moves, undo
slots are emptied (7.4), the added tasks of 4.5 are forgotten and its
page is 0, and everything shown is recomputed with the new
"today" (so offers of 5.3 on a day now in the past go away). No edit is
made and the view does not change day.

## 10. What is shown

Layout and styling are on the design canvas. These rules fix the content.

10.1 **Start.** At first run the app, after taking the lock (1.13),
generates the install id (1.2), stores the path of the default folder (1.1) in place of any stored path,
and uses that folder; nothing is asked. A start that finds an
install id and no folder path in app-private storage uses the default
folder too and stores its path. A start that finds no install id is a
first run, whatever else is stored. Every start of the app,
the first and the one after a folder change included, opens the Day view
on today, showing one day, with every card folded (10.7).

10.2 **Views.** Day view: one day (4.2), or three or fourteen days in a row, each
with its day line (5.2; "day total" in 5.3 is the same line), and the
To-do list (4.1) beside them; controls for the previous day, the next day
and "Today", and a control that sets the number of days shown, 1, 3 or 14 (an
interface may set the user's last choice with it right after the start).
The first day shown is the Day view's day, the others are the days after
it, up to 9999-12-31; the Day view has a place for each of the fourteen, in
order. "Previous day" and "next day" move the first day by one day;
"Today" makes today the first day. Days from 1970-01-01 to 9999-12-31 can
be reached and no others. Each day shown is named by two texts: its weekday (0.1), and
`<D> <Month> <YYYY>` with the day of the month without a leading zero and
the English month name ("7 December 2026"). The four parts are always
shown, in order, under the headings "Anytime", "Morning", "Afternoon",
"Evening", also when a part has no task. Settings shows the folder as its
absolute path with a "Change" control. There are controls to go to the
Day view, the To-do view and Settings, and to close the task view, the
panel (5.3) and an opened note (8.5). The **views** are the Day view,
the Month view (10.9), the To-do view and Settings; the task view, the
panel, an opened note and the add sheet (3.12) are shown on top of a view.
There is a control to go to the Month view; going there shows the month
that holds the Day view's first day. The Day view keeps its first day and its number
of days while another view is shown, and shows them again when the user
comes back. A control that would go to the view or day already shown, or
set the number of days already set, does nothing, as
do "previous day" on 1970-01-01 and "next day" on 9999-12-31, the tap
that opens a task view (10.7) on the card of the task whose task view is
open, a tap on the day total of the day whose panel is open, and a tap on the text of a note that is open
(its N stays). A task has one note; it is open or not, and is the same
note whether its text is tapped on the card or in the task view.

**Add sheet.** In the Day view, the Month view and the To-do view an
"Add task" control opens the add sheet (3.12): in the Day view on the
first day shown, part "Anytime"; in the Month view on today, part
"Anytime"; in the To-do view on the To-do list. In the Day view each part
of each day shown also has an "Add task" control that opens the add sheet
on that day and part, and in the Month view each day shown has one that
opens it on that day, part "Anytime". Opening the add sheet closes the
task view, the panel and an opened note; while it is open, an "Add task"
control does nothing (the draft stays as it is). The add sheet closes by
"Cancel", by "Save" (3.12), by going to another day or view, by changing
the number of days shown or the month of the Month view, and by opening a
task view, the panel or a note. When it closes its draft is forgotten and
its inputs are discarded (0.7).

Going to another day or another view, or changing the number of days
shown or the month of the Month view, closes the task view, the panel
and an opened note. Opening a task view
closes the panel, an opened note and any other open task view, so at
most one task view is open. Opening the panel of a day closes the task
view, an opened note and the panel of another day, so at most one panel
is open. Opening a note closes the panel and any other
opened note, so at most one note is open; it also closes the task view,
unless the note was tapped in that task view. Closing the task view
closes a note opened in it. Whatever closes the task view, the panel or
a note in this paragraph closes it as if the user had. Each part of each day shown and
each priority group of the To-do list have an input for creating a task
(3.2); one created in a To-do group's input gets no `place`. Under the To-do list, in both views, the suggested tasks of 4.5. The
Month view has the To-do list beside it too, with its inputs and its
suggested tasks, as the Day view has. To-do view: 4.1. Settings:
the seven budgets (3.9), the folder (3.10), the lines of 1.9 and 1.14,
and the devices and conflict-copy line of 1.15.

10.3 **Timer control.** The **running card** is the card of the task this
install's run is on, while that task's `done` is null. The card of a
visible task with `done` null has a Start control (6.1); on the running
card it is a Stop control instead (6.2, `x` = now). No other card shows
timer state; a done task's card has no timer control and follows 10.5,
also when this install's run is still on it.

10.4 **Running card.** On the running card (10.3), text 2 of 10.7 is
always present and is, with `e` = elapsed minutes (6.5)
and `len` the task's length:

- `len > 0` and `e < len`: "Now · N left", N = `len − e`;
- `len > 0` and `e = len`: "Now · time is up";
- `len > 0` and `e > len`: "Now · N over" in amber, N = `e − len`;
- `len = 0`: "Now · N", N = `e`.

N as text (0.4). The running card, and the task view (10.7) of that
task, also carry the **large timer display**; nothing else shows it. It shows `M:SS`: whole minutes
without an upper limit, a colon, two-digit seconds. It counts down
`len × 60000 − (now − run.start)` while that is positive and `len > 0`;
otherwise it counts up `max(0, now − run.start)`. Seconds are rounded
down. Both refresh at least once a second.

The note of 8.4 is not shown on this card while the timer runs.

10.5 **Measured time.** On the card of a visible task whose `done` is not
null and whose measured minutes (6.4) are N ≥ 1, text 2 of 10.7 is:
if `len > 0`, the length text followed by " · took N"; if `len = 0`,
"took N". Measured minutes are shown nowhere else. A task that is untimed
today (6.6) has text 5 of 10.7.

10.6 **Icons.** The allowed `icon` values, of a task and of a step, are exactly: `task`, `code`,
`cards`, `ask`, `run`, `home`, `mail`, `phone`, `shop`, `book`, `health`,
`people`. Any other value is shown as `task` (1.6). The drawing for each
name is in the design tokens file (`STACK.md`).

10.7 **Card and task view.** A card shows, for a visible task: its icon;
its title; a tick control (3.4), ticked when `done` is not null; its
priority when `prio` > 0, as "High", "Medium" or "Low"; and the texts
below, in this order, joined by " · " when more than one is present:

1. the **start time text**, when `start` is not null: `HH:MM`, 24-hour,
   two digits each (`start` 570 is "09:30");
2. the **length text**, when `len > 0`: `len` as text (0.4). On the
   running card 10.4 gives this text instead; for a done task with
   measured time 10.5 gives it instead;
3. the note of 8.4, written as 8.4 gives it without its leading "· ";
4. the **step text**, when the task has at least one visible step:
   "k/n", `n` = its visible steps, `k` = those with `done` true.
5. "how long?" in grey, on the card of a task that is untimed today
   (6.6); it is not a control (a tap on the card opens the task view,
   where the field of 6.6 is).

**Steps on a card.** The card of a task with at least one visible step
is **folded** or **unfolded**, and has a control that unfolds a folded
card and one that folds an unfolded card. A folded card shows its steps
only as the step text above. An unfolded card also shows the task's
visible steps in the order of 4.3, each with its icon, its title and a tick
control (ticked when `done` is true) for tick / un-tick of 3.8; it has
no other control of 3.8. A card with no visible step has neither control
and shows no steps. Folding is kept per task, in memory only, while the
app runs: a task's card is folded until the user unfolds it, also when it
is shown in another view or on another day, when it has had no visible
step for a while, and when the task view is open; nothing else folds or
unfolds a card, and every start of the app shows every card folded
(10.1). Folding and unfolding are user actions that make no edit (so
they stay enabled in "Folder unavailable" mode, 1.10) and open or close
nothing.

The task view shows everything the task's card shows (the texts above
except text 5,
the tick control, the timer control of 10.3, the large timer display, and
the `len` line of 7.5), except the fold controls and the steps of an
unfolded card, and in addition controls for 3.3 (title, icon,
priority, length), 3.6 (the two controls named there; no "To-do" control
for an occurrence), 3.7 (start time,
only when the task is on a day), 3.13 (repeat), 3.5 (delete), and the task's steps (4.3), each with its icon, with the controls of 3.8. Nothing
else but an unfolded card shows steps, except the title a suggestion of 4.5 takes from one. A card on the To-do list (4.1) also has a delete
control (3.5), so a task is handled from the list without opening it. If the task stops being visible while its task view is
open, the task view closes after that edit or read pass. A tap on a card
anywhere but on one of its controls (the tick control, the timer control,
the "Undo" control of 7.5, the fold controls, the tick control of a step)
or on the text of a tappable note (8.4) opens
the task's task view.

10.8 **Glance.** In every view, the screen also carries the **glance**,
for widgets and notifications of the interface; reading it changes
nothing. It holds: today and the day after today (today alone when today
is 9999-12-31), each with its weekday and date texts (10.2), its day
line (5.2) and the cards of its visible tasks in the order of the Day
view (parts 0 to 3, 4.2), each with its part, its `start` and its `len`,
and with its visible steps in the order of 4.3 whether its card is
folded or not; this install's running card (10.3), wherever its task
is, with its run's `start`; and the next task (10.10). A card of the
glance has the controls of a card: tick (3.4), the tick of a visible
step (3.8), Start or Stop (10.3), and a tap that opens its task view
(10.7). Folding (10.7) does not apply to it.

10.9 **Month view.** The Month view shows one **month**, from January
1970 to December 9999; its title is `<Month> <YYYY>` with the English
month name ("December 2026"). It is a grid of whole weeks, Monday to
Sunday, under the headings "Mon", "Tue", "Wed", "Thu", "Fri", "Sat",
"Sun": from the week that holds the month's first day to the week that
holds its last, four to six weeks. Each place of the grid is one day; a
place whose day is before 1970-01-01 or after 9999-12-31 is empty and
shows nothing. Each day shown shows: the day of the month without a
leading zero ("7"); whether it is in the month shown (the days of the
weeks before and after it are shown too); whether it is today; and every
visible task on that day, in the order of the parts (Anytime, Morning,
Afternoon, Evening) and inside a part in the order of 4.2, each as a
**chip**: its icon, its title, its part, and ticked when `done` is not
null. An
interface that cannot show all of a day's chips shows the first ones and
"+N more", N the number not shown. Controls: "previous month" and "next
month" move the month by one (on January 1970 and December 9999
"previous" and "next" do nothing); "Today" shows the month that holds
today (on that month it does nothing); a tap on a day shown, outside its
chips and its "Add task" control, goes to the Day view with that day as
its first day (the number of days shown stays); a tap on a chip opens the
task's task view (10.7). A chip can be dragged onto a day shown, which
puts the task on that day in its own part (3.6 with no position), or onto
the To-do list beside the month (3.6, the To-do list with no position); a
card of that To-do list can be dragged onto a day shown, which puts it on
that day in part "Anytime". So the chips of a day shown count as cards
shown (10.7) for opening a task view and for 3.6 with no position, and
for nothing else. While another view is shown the Month view keeps no
month (10.2: going there shows the month of the Day view's first day).

10.10 **Next task.** While there is no running card (10.3), the **next
task** is the first visible task on today with `done` null, in the order
of 4.2 through parts 0 to 3, whose `start` is null or not after the
current time of day (the whole minutes from the start of today (0.1)
to the display's "now", rounded down and at most 1439, so on a day a
clock change makes longer or shorter it can differ from the wall clock;
0 when today was replaced by 1970-01-01, 1439 when replaced by
9999-12-31); when no
such task exists, the first visible task on today with `done` null in
that order; otherwise there is none. Wherever the Day
view shows today, that day has, when there is a next task, the line
"Next: <title>" with a Start control (6.1 on that task), below the line
of 7.5 if any. It is recomputed at every refresh and nothing is kept.

## 11. What was run

`./run.sh Module Config`, TLC from tla2tools.jar (rolling release tagged
1.8.0; reports version 2026.12.06). Model checking is exhaustive for these
sizes only; it is not a proof for all sizes.

| Config | Size and bounds | Guarantees it exercises | Distinct states | Result |
|---|---|---|---|---|
| WaypointStore | 2 installs, 2 fields, 2 values, at most 2 lines each, clock 0–1, lines may be lost mid-write or written and not yet applied, any reading order, a line may be read again | S1–S4 | 1,307,648 | pass |
| WaypointStore_clones | 2 devices sharing one install id, each with its own file, 1 field, 2 values, at most 2 lines each, clock 0–1 | S1, S2, S4 (S3 is not claimed between such devices) | 152,580 | pass |
| WaypointStore_careless | as WaypointStore, without 1.12 step 2 and with reads inside an edit | | | S3 fails |
| WaypointStore_wallclock | as WaypointStore, bare device clock as stamp | | | S3 fails |
| WaypointMove | 3 tasks, 2 days (budgets 2 and 3) + To-do, lengths 0–2 | M1b, M1c, M2, M3, M4 | 27,000 | pass |
| WaypointMove_zero | 2 tasks, 3 days (budgets 1, 0, 1: a day with budget 0 as source and as next day) + To-do, lengths 0–2 | M1b, M1c, M2, M3, M4 | 1,764 | pass |
| WaypointMove_3days | 2 tasks, 3 days (budgets 1, 1, 2, so two days in a row can be over) + To-do, lengths 0–2 | M2 "lands on the next day" (can fail only with three days), M1b, M1c, M3, M4 | 1,764 | pass |
| WaypointMove_sourceonly | as WaypointMove, blue looks at the source day only | | | M4 fails |
| WaypointUndo_2tasks | 2 tasks, 2 fields, 2 values, 2 writes per field | U1–U4, also that Undo and its slot touch no other task | 160,000 | pass |
| WaypointUndo | 1 task, 2 fields (`place`, `len`), 3 values (for `place`: one day and two places on another day), 3 writes per field, including another write with the same stamp | U1–U4 | 10,440 | pass |
| WaypointTimer | 2 installs (second clock 2 ahead), 2 tasks, time 0–2, 1 start each, 2 done-changes (tick, un-tick) | T1, T2, T2b, T4, T4b, T5, T6. T3 cannot fail here (one start per install) | 34,394,213 | pass |
| WaypointTimer_skewB | same, first clock 2 ahead | same | 34,394,213 | pass |
| WaypointTimer_noskew | same, clocks agree | same, and T7 | 34,394,213 | pass |
| WaypointTimer_restart | 2 installs (second clock 2 ahead), 1 task, time 0–2, 2 starts each, 1 done-change (tick only) | T1, T2, T2b, T3, T4, T4b, T5, T6 | 42,633,453 | pass |
| WaypointTimer_untick | 1 install, 1 task, time 0–3, 3 starts, 3 done-changes | T1 (local tick only), T2, T2b, T3 with tick, un-tick, start again, T4, T4b, T5 | 51,059 | pass |
| WaypointTimer_untick2 | 2 installs (second clock 2 ahead), 1 task, time 0–1, 2 starts each, 2 done-changes | T1, T2, T2b, T3 with tick, un-tick, start again, T4, T4b, T5, T6 | 63,826,019 | pass |
| WaypointTimer_3dev | 3 installs (clocks 0, 1, 2 ahead), 1 task, time 0–1, 1 start each, no done-changes | T2, T2b, T4, T4b, T5, T6. T1 and T3 cannot fail here | 9,101,133 | pass |
| WaypointTimer_jumps1 | 1 install, clock may jump, 1 task, time 0–3, 3 starts, 1 done-change | T1 (local tick only), T2, T3 including `max(now, E)`, T5 | 4,627,506 | pass |
| WaypointTimer_jumps2 | 2 installs, clocks may jump, 1 task, time 0–2, 1 start each, no done-changes | T2, T5, T6. T1 and T3 cannot fail here | 6,056,514 | pass |
| WaypointTimer_jumps3 | 2 installs, clocks may jump, 1 task, time 0–1, 1 start each, 1 done-change | T1, T2, T5, T6 | 24,779,547 | pass |
| WaypointTimer_switch | 1 install, 2 tasks, time 0–3, 3 starts or switches, 1 done-change | T1 (local tick only), T2, T2b, T3 with switching tasks in one edit, T4, T4b, T5 | 190,178 | pass |
| WaypointTimer_ticks | 2 installs (second clock 2 ahead), 1 task, time 0–1, 1 start each, 3 done-changes | T1, T2, T2b with several ticks (the winning one decides), T4, T4b, T5, T6 | 1,305,239 | pass |
| WaypointTimer_jumpsS | 1 install, clock may jump, 2 tasks, time 0–2, 3 starts or switches, no done-changes | T2, T3 with switching and `max(now, E)`, T5 | 3,743,211 | pass |
| WaypointTimer_jumpsR | 2 installs, clocks may jump, 1 task, time 0, 2 starts; state constraint `BoundR`: the second install publishes one run value, the first at most three | T2, T3 with `max(now, E)` after a timer ended by rule 3 of 6.3 (`E` must count segments written by 6.3 too), T5, T6 | 34,209 | pass |
| WaypointTimer_jumpsD | 2 installs, clocks may jump, 2 tasks, time 0, 2 starts, 1 done-change; state constraint `BoundD`: the second install publishes no run value (it only ticks), the first at most three | T1, T2, T3 with `max(now, E)` after a timer ended by rule 1 of 6.3, T5. T6 cannot fail here | 613,341 | pass |
| WaypointTimer_twotasks | 1 install, 2 tasks, time 0–2, 2 starts or switches, 2 done-changes | T1 (local tick only), T2, T2b, T3, T4, T4b, T5; ticking or un-ticking the other task leaves the timer alone | 29,915 | pass |
| WaypointTimer_switch2 | 2 installs (second clock 2 ahead), 2 tasks, time 0–1, 2 starts or switches each, no done-changes | T2, T2b, T3 with switching, T4, T4b, T5, T6 | 9,992,302 | pass |
| WaypointTimer_jumpsU | 1 install, clock may jump, 1 task, time 0–2, 3 starts, 3 done-changes | T1 (local tick only), T2, T3 with tick, un-tick, start again and `max(now, E)`, T5 | 72,959,370 | pass |

In `WaypointStore` an interrupted write is either a line that never becomes
valid, or a complete line that is in the log and not yet in the cache.
The second covers a line that lost only its final `\n` and was completed
by the repair of 1.8. The repair itself, the resume test, conflict-copy
file names and failed writes (1.10, 1.12 steps 5–6) are not in the model.
Deleting a cache (S1's "can be deleted at any time") is not an action of
the model; it follows from the cache being a function of the lines read.
`StampFresh` checks that an edit's stamp is above every entry of the
writer's cache, since the model's edits write one field where the app's
write several.

Three timer properties are checked only in small configs. A timer ended
by a tick from another device ends at the winning `done` time
(`LearnEndsAtWinner`): `_ticks`. A local tick ends only the timer of that
same task on that same install, and an un-tick ends none
(`TickEndsOnlyOwn`): `_untick`, `_switch`, `_ticks`, `_twotasks`. A corrected timer ends exactly at `run.start + m`
(`CorrectEndsAtM`, the correction clause of T2b): `_untick`, `_switch`,
`_ticks`, `_twotasks`. `_jumpsR` and `_jumpsD` are the only configs in which a timer ended by
6.3 (rule 3 in the first, rule 1 in the second) is followed by a clock
going back and a new start on the same install; the definitions `BoundR`
and `BoundD` were added to the model for them and are used by no other
config. After the other timer configs were run, one line of
the model's `Switch` action was changed (the start of the new run when
the old one wrote no segment); it can differ only when a clock has gone
back and two tasks exist, which among the configs run before the change
is `_jumpsS` alone; `_jumpsS` was run again, and `_jumpsD` was first run,
on the changed model.

Not in `WaypointUndo`: where an offer is shown (7.5), the 10 seconds of
7.4 (in the model a slot just stays until closing or a date change empties
it; emptying it earlier takes offers away, as those do), fields (0.7), a
field going back to an earlier entry (a cache rebuilt while a later line
cannot be read, section 1 limits; a slot that 7.1 or 7.4 failed to empty
could then be on offer again, which only HARNESS layer 4 can see), creating a task (7.1), `before` being the
effective value (7.1), an Undo whose write is dropped (7.3), the field
`deleted` (it follows the same rules as `len`), failed steps of 1.12, and
a user write of the value the field already has (1.12 step 1 drops it and
7.1 leaves the slot as it is; the right behaviour is a step that changes
nothing, so the model has no action for it). Its `place` value 1 stands for a day or the To-do list.

In the timer model a local tick stamps `done` and then `run`, where the
app's edit has one stamp for both (1.12); every stamp is still fresh.
The timer model records every timer end, also one that writes no segment,
with the end that was asked for; T2b's second half is checked on that
record. `WaypointTimer`, `_skewB` and `_noskew` have the same number of states
because, with every end recorded, the clock offset changes the times in a
state and not which actions are possible.

## 12. Export

12.1 Settings has an **"Export…"** control. Using it, the interface asks
the user where to save a file, offering the name
`Waypoint <today>.csv` (`<today>` as in 0.1), and writes there the export
text of 12.2, computed when the user has chosen the place. Export is not a
user action: it makes no edit, commits no field (a dirty field stays
dirty, 0.7) and changes nothing that is shown. It reads the cache as it is
at that moment (1.5), also in "Folder unavailable" mode (1.10). After
writing, the interface says "Exported" when the whole text was written,
and "Could not export" otherwise; a file it could not finish may be left
behind. When the user cancels the choice nothing happens.

12.2 The **export text** is UTF-8: the byte order mark (U+FEFF) followed
by lines, each ending in CR LF (U+000D U+000A). The first line is the
header

`type,id,task,title,icon,priority,day,part,start,length_min,measured_min,done,done_utc,created_utc`

Then one line per visible task (2.6), each directly followed by one line
per visible step of that task, in the order of 4.3. Of the occurrences
of a series (2.7) the export has those the cache has an entry for (an
edit named them: ticked, moved, timed and so on); an occurrence no edit
has named has no line, and a series has none of its own. The tasks are in this
order: first the tasks with a `place`, by `place.day` ascending, inside a
day in the order of 4.2; then the tasks with `place = null`, by `created`
ascending, then id. Each line holds the fourteen fields of 12.3, in the
order of the header, joined by `,`, each written by 12.4.

12.3 **Fields.** Of a task line, from its effective values (1.6): `type`
is `task`; `id` its id; `task` empty; `title` its title; `icon` its icon;
`priority` `none`, `low`, `medium` or `high` for `prio` 0, 1, 2, 3; `day`
`place.day`, empty when `place` is null; `part` `Anytime`, `Morning`,
`Afternoon` or `Evening` for `place.part` 0 to 3, empty when `place` is
null; `start` the start as `HH:MM` (two digits each, `"09:05"` for 545),
empty when `place` or `place.start` is null; `length_min` `len` in
decimal, empty when `len` is 0; `measured_min` its measured minutes (6.4)
in decimal (`0` when it has none); `done` `yes` when `done` is not null,
otherwise empty; `done_utc` the time `done` as UTC
`YYYY-MM-DD HH:MM:SS` (seconds rounded down; the year of the Gregorian
calendar, with more than four digits after 9999), empty when `done` is null;
`created_utc` the time `created` the same way (`1970-01-01 00:00:00` for
0). Of a step line: `type` is `step`; `id` its id; `task` the id of its
task; `title` its title; `icon` its icon; `done` `yes` when its `done` is
true, otherwise empty; every other field empty. Under an occurrence
(2.7) the step lines are those of its series' steps (4.3): `task` is the
occurrence's id, and `done` is `yes` when the step is ticked on that
occurrence. Decimal numbers are as
in 0.4 (no sign, no leading zero).

12.4 **Quoting.** A field that contains none of `,`, `"`, CR and LF is
written as it is (an empty field is written as nothing). Any other field
is written as `"`, then the field with every `"` doubled, then `"` (RFC
4180). Nothing else is changed: titles are written as stored, also one
that starts with `=`, `+`, `-` or `@`.
