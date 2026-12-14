# Waypoint for Android (the shell)

Kotlin and Jetpack Compose, calling the core through JNI (`spec/STACK.md`).
The shell draws the `wp_screen` the core returns and passes user actions
in; no rule of `spec/SPEC.md` lives here. docs/PLAN.md: M9.

```
cd shell/android
./gradlew assembleDebug testDebugUnitTest      # the app (NDK r27c) and the Kotlin unit tests
./tools/smoke.sh OUT                           # on an emulator or device: taps through every view, PNGs in OUT
cmake -S . -B ../../build/android-shell && ctest --test-dir ../../build/android-shell   # native checks on Linux
```

CI: `.github/workflows/android-shell.yml` (native checks under ASan/UBSan
and TSan; the Gradle build and unit tests; the smoke test on an API 34
emulator on the real core and on the stub, its PNGs and the debug APK as artifacts). Its
`android-green` job is the one status of that workflow.

## Test builds

Every merge to main that changes the app publishes the release build as
`Waypoint-android-….apk` on a dated GitHub pre-release
(`android-YYYYMMDD-HHMM-sha7`, the workflow's `prerelease` job), after the
smoke test passed and the release build started on the emulator
(`tools/launch.sh`). The version code is the commit's time in minutes, so
each build installs over the last and keeps the app's folder.

They are signed with `app/test-signing.jks` (password `waypoint-test`),
which is in the repository on purpose: Actions secrets cannot be set from
the build threads, and every build must carry one key or Android refuses
the update. Before the app goes to anyone but Davy, a release key kept as
a secret replaces it; Android then needs one uninstall, which deletes the
app's own folder (move the log folder out first, 3.10).

## Updates

Davy chose an in-app check (2026-12-12), like the Windows app's. A test
build (version name "0.1 (android-...)") asks GitHub's release list a
right at start (on its own thread) and then once a day (Updater.kt, no settings toggle).
When a newer `android-*` release has both its APK and its `.sha256`, it
downloads the APK into the app's no-backup folder and checks its size,
the `.sha256` file and GitHub's digest (Updates.kt, unit tested). Then a
toast says "A new version of Waypoint is ready" with Later and Install.
Install writes the APK into a PackageInstaller session; Android asks to
confirm (the first time also to allow installs from Waypoint) and itself
refuses an APK without this app's key. Local and pull request builds
(tag "dev") never check. The real download is not run in CI (GitHub's API
limits); the first proof is a phone on a release picking up the next one.

## Widget and reminders

Davy asked for a home-screen widget and reminder notifications
(2026-12-12), with Tiimo as the example; he chose app-wide rules in
Settings over a reminder time per task. Both draw the **glance** of the
screen (spec 10.8): today and tomorrow, the running card and its start,
and the next task (10.10), in every view, so they never depend on the day
the app shows.

- **Widget** (`widget/TodayWidget.kt`, `res/layout/widget_*.xml`): the
  day's name and day line, a top card with the running task (Now, its
  timer counting down then up as 10.4) or the next one (Next), with Start
  or Stop, Done and the first steps when the widget is tall enough, then
  the day's other open tasks under their parts, as many as fit
  (`WidgetPick.kt`, unit tested). RemoteViews, not Glance: Glance is only
  on Google's Maven and cannot be checked in the cloud container. Colours
  are the app's palette (`ui/Colours.kt`) and follow the app's own light or
  dark choice. Its controls post the app's actions; each new screen
  redraws it. "+" opens the app on today with the "+" sheet.
- **Reminders** (`Reminders.kt` rules, unit tested; `Reminding.kt`):
  before a task with a start time (5 to 60 min, default 10), at its
  start, when a running timer reaches the task's length, and morning,
  afternoon and evening nudges listing that part's open tasks (08:00,
  13:00, 18:00). All on by default; Settings > Reminders turns each off.
  One exact alarm for the next reminder or local midnight; the alarm, a
  restart of the phone or an app update starts the process, which tells
  the core that time passed, waits for the screen and posts what fell due
  since the last check (nothing older than 15 minutes). Notifications
  have Start, Done and Stop, and Start next after the time is up.
  Android 13 and later ask once, at the first start, whether the app may
  notify; the smoke test installs with `-g` so the question never shows.
- **Settings** is laid out as Tiimo's (Davy, 2026-12-12): rows with an
  icon, value and chevron in groups, each opening a page with a back
  button: Day budgets, Reminders, Theme and Folder (`ui/SettingsPages.kt`).

## Which core

The app runs on the real core (`core/`, the default since the end of M3,
as the Windows shell). `-Pwaypoint.core=stub` (CMake `WPA_CORE=stub`)
links the Windows shell's `shell/windows/stub/stub_core.c` instead: sample
tasks in memory, never published; CI's smoke test runs on both, the stub
reaching what the core does not show yet (the panel, undo lines).

## Layers

| Part | Thread | What |
|---|---|---|
| `src/jni.c` | UI | The JNI glue, one thin file (STYLE.md CONV-10): start, post, take the newest screen |
| `src/screen_codec.c` | UI | A taken screen as one byte array for Kotlin (format in its header) |
| `src/host_posix.c` | core | The four interfaces of `waypoint.h` on POSIX files |
| `shell/windows/src/core_thread.c`, `bridge.c`, `snapshot.c`, `plat_thread.c` | both | The Windows shell's core thread and queues, built here unchanged on pthreads |
| `app/.../CoreBridge.kt` | UI | Natives, the action codes, the newest screen as Compose state |
| `app/.../ScreenCodec.kt`, `Screen.kt` | UI | The bytes back into immutable Kotlin values |
| `app/.../ui/*.kt` | UI | Compose: the three views, the task view, panel, note and question; tokens and icons |
| `app/.../WaypointApp.kt`, `MainActivity.kt` | UI | Starts the core once per process; date and time broadcasts; the folder picker; ending the app |

## The core thread: the ARCH-3 contract (CONV-12)

The core thread, its two queues and the screen copy are the Windows
shell's own files (`shell/windows/README.md` has the six items), compiled
for Android unchanged: the same code, so the same TLA+ model
(`shell/windows/model/ShellQueues.tla`), thread-separation check and
ThreadSanitizer tests cover both apps. What is Android's own:

- *Alive only while needed.* The core thread is started once per process
  (`WaypointApp`), not per activity, so turning the phone does not reopen
  the core or retake the lock (1.13). It lives as long as the process.
- *No memory both sides can write.* The UI thread takes a snapshot, encodes
  it to bytes and frees it in one JNI call; Kotlin decodes the bytes into
  immutable values. Action texts are copied out of Java strings into the
  action, which the queue moves.
- *The core thread wakes the UI through the event loop.* Its only call
  into Kotlin is `CoreBridge.onWake`, which posts to the main looper.
  `jni.c` refuses `post` and `take` from any thread but the one that
  started it.
- `tests/test_native.c` runs the POSIX host, the core thread on the core,
  the bridge and the codec end to end under ASan and TSan, including JNI's
  form of text past U+FFFF (CONV-11).

## The format between C and Kotlin

`src/screen_codec.h` defines it. `tests/test_codec.c` checks the encoder's
bytes for a screen that uses every field against `tests/golden/screen.bin`
(and an exit snapshot against `exit.bin`); `ScreenCodecTest.kt` decodes
the same files and checks every value. Change both sides and regenerate
with `test_codec tests/golden --write`.

## Export (SPEC 12)

Settings "Your data" has **Export…** (`ui/DataSection.kt`, `Exporter.kt`):
the system's "create document" screen picks where (any folder or drive the
phone offers), `Act.EXPORT` (47) asks the core thread to write the export
text into the app's cache folder (`wpa_host_write_file`: a temporary file,
then a rename), and once a screen reports it (`nativeExportResult`, kept by
jni.c from the snapshot, no codec change) the file is copied to the chosen
place on a thread of its own. Settings then says "Exported" or "Could not
export". What leaves the device at all is in `docs/PRIVACY.md`.

## Decisions taken here

- Davy (2026-12-12): the bottom bar shows icons, not names (Tiimo as the
  example): a list for To-do, a calendar day for Today, and for Focus a simple
  analog clock (Davy, 2026-12-13; the same "timer" glyph as Windows).
  Each tab keeps its name as its screen-reader label, with the Tab role.
- Timer (Davy, 2026-12-12/13: Tiimo as the example; easy start and finish):
  every card that can start has a one-tap play button; the running card
  has a dark stop and its tick becomes a primary "Done" (3.4 ends the run).
  Focus draws the running task as Tiimo's timer: title and texts centred, a
  wide accent ring around the task's icon, the time large below, then Done
  (primary) and a dark Stop pill. Focus finds the running task wherever it is (the
  glance's running card, 10.8); today shows "Next: <title>" with a one-tap
  Start (10.10), and so does an idle Focus.
- "How long did it take?" (6.6, PR 85): the task view of a task done today
  with no timer shows the core's label, a minutes field and Save (posts
  SAVE_TYPED_MINUTES with the screen's typed_done in stamp.l); a card draws
  "Saved N · Undo" (typed_undo) under its length Undo.
- Davy (2026-12-12): a sideways swipe over the Day view goes to the next
  (left) or previous (right) day, as the week strip's arrows-free swipe goes a
  week. Cards come first: a lifted card and the week strip consume their own
  moves, and Day cards have no swipe of their own (swipe-to-delete is on
  To-do cards only), so the two never clash.

- **One byte array per screen** across JNI rather than building Kotlin
  objects in C: `jni.c` stays thin, both ends are tested against one golden
  file, and Kotlin decodes real UTF-8 (JNI's `NewStringUTF` takes modified
  UTF-8). Text into the core goes as JNI's modified UTF-8, which the core
  accepts (waypoint.h, CONV-11).
- **Action codes are jni.c's own list** (`KINDS`), mirrored by `Act` in
  Kotlin, so a new kind in `shell/windows/src/action.h` cannot shift them.
- **The design is followed** (Davy, 2026-12-09: "that's what the design
  is for"): the phone boards of `design/canvas` (Today, To-do, Focus, the
  dark board, the note and Move flows) set layout, controls and styling.
  Where the rule book asks for a control the boards do not draw, it is
  placed in the boards' style: Settings is the gear beside "+", the task
  view (no board) is a sheet, the Start control of 10.3 is in the task view
  and in Focus (the boards draw none on cards).
- **The bar** is To-do, Today and Focus. Today shows today's Day view.
  Focus shows the running card's task view whole-screen (ring, steps,
  Done, Stop), or a line saying no timer runs.
- **One day on the phone:** the core's Day screen carries 1 or 3 days
  (`days[]`, 10.2); the phone never calls `wp_set_day_count`, so the core
  shows 1 and the app draws `days[0]` (the phone boards draw one day). The
  To-do list the core also sets beside the day is drawn only in the To-do
  tab, as on the boards.
- **The add sheet (3.12)**, as Tiimo's "new task" sheet: the header's "+"
  (today's Anytime) and each part heading's "+" (that part) open it; the
  core holds the draft, so the sheet only posts and draws: title and icon,
  Time of day, Date (the system date picker, "No date" for To-do),
  Duration with quick picks 15/30/45/60, Start time, Priority, draft steps,
  Cancel and "Add task" (offered when the core can save). Back cancels it.
- **The Month view (10.9):** the calendar button beside the gear; a
  Monday-first grid of whole weeks, today's number in the accent, up to
  three task icons a day then "+N"; a tap shows the day, a swipe goes a
  month on or back, Back returns to the Day view. The To-do list the core
  sets beside the month is not drawn on the phone (as beside the day).
- **The Day view:** a week strip goes to
  a day (by the core's previous and next controls) and a swipe moves a
  week; empty parts say "Nothing planned". The panel (5.3) and an opened
  note (8.5) open inside the day and the card, as on the boards; a tap on
  the open note's text closes it.
- **Texts the shell writes** from the screen, where a board shows them and
  the core gives the parts: "k of n done", the counts in part and group
  headings, "n things without a day", the week strip's days, "k / n
  steps" from the card's step text, "<weekday> is <day line>" and "to
  <next weekday>" in the panel.
- **Theme:** light by default; Settings switches light and dark, kept in
  the app's preferences.
- **Fields** are Compose text fields. Every change is reported as input,
  with `before` while an action is waiting (as the Windows shell); the
  field takes the screen's content whenever nothing is waiting.
- **The task view** is laid out as Davy's reference (2026-12-10) and the
  Windows task pane: the title and its icon on a card (the icon opens a
  menu of the 12 icons); Done and the card's texts; a card of rows for
  Time of day (To-do or a part), Date, Duration, Start time and Priority,
  the choices in menus (popups); the steps on a card (tick, title, a grip
  to drag them up or down, remove); Delete. **Date** and **Start time**
  use the system's date and time pickers; the date picker's "No date"
  puts the task on the To-do list.
- **Moving by hand (3.6):** a long press lifts a card (a buzz), which
  follows the finger; a marker shows where it goes. It drops on a part of
  the day (before a card or at the end), on a day of the week strip (its
  part, or Anytime from To-do), on the To-do tab (the list's end) or the
  Today tab (today's Anytime), and in the To-do list within its own
  priority group (Windows does the same). The view scrolls while the card
  is held at its edge. `ui/Drag.kt`; the moves are the core's
  `wp_drop_on_day` / `wp_drop_on_todo`.
- **To-do (Davy's look, 2026-12-10):** every group a pill with a chevron
  that folds it (kept in the app's preferences; Done starts folded), its
  input over its cards, and each card "Today" (as the phone board) and its
  tick. The phone has no hover, so delete is a swipe left (past a third
  of the card), as most phone lists do; Undo is in the toast.
- **The delete Undo (7.5) is a toast** over the bar, as the Windows
  shell's: the core's line and its control as a button; it goes when the
  core's offer goes (10 s).
- **No "+" between cards on the phone:** Davy's reference shows it on
  hover, which a phone does not have; the "+" in the header and on each
  part heading stays, and a new card can be dragged to its place.
- **Fonts** are the Windows shell's `Figtree.ttf` and `Fraunces.ttf`
  (variable fonts), shipped as assets from `shell/windows/fonts`.
- **Folder** (3.10): the default folder is `files/logs` in the app's own
  storage. "Change" asks for all-files access (Android 11+), then shows
  the system's folder picker and passes the chosen folder as a path; the
  core opens it with plain file calls; after access is granted the picker
  opens by itself. That Waypoint and a sync tool (another user id) share
  such a folder is checked on the emulator by `tools/folder_spike.sh`
  (STACK.md open point 1; setup in docs/SYNC.md).
- **No backup**: the install id (1.2) must not be restored onto another
  device; the cache is rebuilt from the folder.
- **Reads:** a read pass whenever a log in the folder changes (`FolderWatch.kt`,
  a `FileObserver` on the folder the core last listed, `wpa_host_watch_folder`),
  the core thread's 30-second read pass, and one when the app comes back to
  the front.

## Not done yet

What the boards show and the core does not give yet (queued with the
core's work, 2026-12-11): Focus's "Now until 15:00", the planned and usual
line, Pause, "+10" and "Next:". Design tokens generated from
one file (STACK.md); a release key; a check by eye on a real phone.
Dragging a Month view chip to another day or to To-do (the Windows shell
does; the core takes it as a move, 10.9).
