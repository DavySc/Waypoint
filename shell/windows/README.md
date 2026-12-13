# Waypoint for Windows (the shell)

Win32, drawn with Direct2D and DirectWrite (`spec/STACK.md`). The shell
draws the `wp_screen` the core returns and passes user actions in; no rule
of `spec/SPEC.md` lives here. docs/PLAN.md: M8, and "Early Windows build
after M4".

```
cmake -S shell/windows -B build/shell          # Linux: the checks only
ctest --test-dir build/shell
cmake -S shell/windows -B build/win -DCMAKE_TOOLCHAIN_FILE=$PWD/cmake/mingw-w64.cmake \
      -DCMAKE_CXX_COMPILER=x86_64-w64-mingw32-g++   # waypoint.exe, cross-built
cmake -S shell/windows -B build/msvc && cmake --build build/msvc --config Release   # on Windows
waypoint.exe --smoke DIR   # clicks through every view, writes DIR\01-day.png ... 08-agenda.png
waypoint.exe --install     # Start Menu + Startup shortcuts; run again from a newer zip to update
waypoint.exe --uninstall   # removes those; never the data
```

CI: `.github/workflows/windows-shell.yml`. Once the app runs on the real
core (`WPW_CORE` defaults to `core`), every merge to main that can change
it publishes the MinGW build as a dated pre-release zip
(`README-release.txt` goes in it), after the smoke test passed under Wine
and on real Windows (MSVC). Builds on the stub are not published: Davy
does not want sample-data previews (2026-12-08); the stub is for
development and the smoke tests.

## Which core

`WPW_CORE=stub` links `stub/stub_core.c` into the app: every
function of `core/include/waypoint.h` over a few sample tasks in memory
(none with `WPW_STUB_EMPTY=1` in the environment), so the views can be
drawn and clicked before the core implements its API. It is not the rule
book and saves nothing. `WPW_CORE=core` (the default) links the real core. The real core
is always built here, with this project's flags, so MSVC and MinGW
problems in it show up before the switch; the checks of the queues, the
screen copy and the layout always run on the stub, whose screens are known.
The default has been `core` since the end of M3; that line is also what
turns on the pre-release. On Windows the build also makes
`waypoint_stub.exe` on the stub's sample data: CI's smoke test runs it
beside `waypoint.exe` to reach what the core does not show yet (the panel,
the undo lines). It is never published.

`--smoke DIR` keeps its app-private data in `DIR\Waypoint`, never in
`%LOCALAPPDATA%`. On a Day view with no tasks (the real core on a new
folder, or the empty stub) it types its tasks, steps and to-dos into the
fields a user types in, so the run also checks that input reaches the core.

## Files

| File | Thread | What |
|---|---|---|
| `src/main.c` | UI | Window, event loop, the text field, clicks, the smoke test |
| `src/ui.c` | UI | Layout: screen + size → display list and hit areas. No Windows; tested on Linux |
| `src/fit.c` | UI | What fits at a window size: sidebar, pane, how many day columns, the minimum size. Tested on Linux |
| `src/drag.c` | UI | Drag and drop: press, drag distance, the drop under the cursor and the action it posts (3.6, 3.8), the ghost and highlight. Tested on Linux (`tests/test_drag.c`) |
| `src/render.cpp` | UI | Direct2D/DirectWrite drawing of the display list; PNG for the smoke test |
| `src/icons.c` | UI | Icon paths (SVG subset) and their parser |
| `src/core_thread.c` | core | Opens the core, applies actions, runs the timed calls, puts screens |
| `src/host_win.c` | core | The four interfaces of `waypoint.h` on Win32 |
| `src/bridge.c` | both | The two queues: the only shared, locked code |
| `src/snapshot.c` | both | Copies a screen into one block the UI thread owns |
| `src/plat_thread.c` | both | Lock, condition, thread: Win32, or pthreads for the Linux checks |
| `src/wtf8.c` | both | UTF-16 → WTF-8 (CONV-11) |
| `src/desk.h` | UI | The desktop around the window (below) |
| `src/watch.c` | UI | Waits for changes in the shared folder (1.8) |
| `src/instance.c` | UI | A second launch brings the running window forward (1.13) |
| `src/placement.c` | UI | The window's place and size between runs |
| `src/install.c` | UI | `--install`, `--uninstall`, the swap of a running exe |
| `src/update.c` | — | The updater's decisions: which release is newer, GitHub's JSON, the checksum files. Tested on Linux (`tests/test_update.c`) |
| `src/updater.c` | UI, and its own process | Finds, downloads, checks and swaps in a newer build (below) |
| `tests/test_desktop.c` | — | The four above, on real Windows (MSVC CI job) |
| `src/tokens.h` | UI | Colours, type, sizes from `design/canvas/Desktop.dc.html` |

## The core thread: the ARCH-3 contract (CONV-12)

The core runs on one thread of its own; the UI thread posts actions to it
and draws the last screen it sent back. STYLE.md ARCH-3's six items:

1. *Alive only while needed.* Not held (CONV-12): the core thread lives as
   long as the app. It ends when the window closes (`WPW_ACT_QUIT`), after
   closing the core.
2. *No memory both sides can write.* An action's texts are allocated by
   the UI thread and freed by the core thread after the queue moved them;
   a screen is copied into one block (`snapshot.c`) that the UI thread then
   owns. Nothing is shared.
3. *Queues are the only locked code.* `bridge.c`; `plat_thread.c` is its lock.
4. *The other thread wakes the main loop through the event loop.* The core
   thread's only call into the UI is `PostMessage(WM_APP_SCREEN)`.
5. *A build check that they do not call each other, both ways.*
   `tools/thread_check.py` over the MinGW objects, with a plant per
   direction (`tools/thread_check_plants.sh`).
6. *A TLA+ model of the queues, and tests under ThreadSanitizer.*
   `model/ShellQueues.tla` (in order, exactly once; never an older screen
   after a newer one; a screen in the slot always has a wake coming; the
   UI settles on its last action), with two planted bugs it must catch
   (`model/check.sh`). `tests/test_bridge.c` and `tests/test_core_thread.c`
   run under TSan in CI; a planted race (no lock in `post`) is caught.

## Updates

A published build (the pre-release zip, `.github/workflows/windows-shell.yml`)
carries its release tag, `windows-YYYYMMDD-HHMM-sha` (its commit's UTC time
and the commit), as `WPW_RELEASE`; every other build has none and never
updates. Each release also carries `Waypoint.exe` and `Waypoint.exe.sha256`.

- **When.** Right at start, then every 24 hours, the app starts
  `Waypoint.exe --update-fetch DIR` (DIR: `%LOCALAPPDATA%\Waypoint\update`).
  The network calls block, so they run in that process (ARCH-4), not on a
  thread (ARCH-3); the event loop waits on its handle beside the folder
  watch (WIN-5).
- **What.** It lists the releases (the GitHub API, no token: 60 calls an
  hour per address is plenty for one a day), picks the newest one newer
  than its own tag that has both files (`update.c`, every URL checked to
  be this repository's release download), and downloads them over HTTPS.
  The exe is kept only when its size is the listed one and its SHA-256
  matches `Waypoint.exe.sha256` and GitHub's own digest of the asset, and
  when it answers `--probe`. Then `next.exe`, and last `next.txt`
  ("tag sha256"). `update.log` says what the last check did.
- **Prompt.** Then a toast, in the Undo toast's look, says "A new version
  of Waypoint is ready" with **Restart** (accent) and **Later**: the
  pattern of desktop apps that update quietly (download in the
  background, offer a restart, never interrupt). Later hides it; the
  build goes in at the next start either way, which with the Startup
  shortcut is the next sign-in at the latest.
- **Swap.** At start (before any window, after the single-instance check)
  or after Restart (the window closed, the core closed, the instance
  mutex released): `next.exe` is checked against `next.txt` again, the
  running exe is renamed to `Waypoint.old.exe` and `next.exe` takes its
  place (`wpw_install_replace`, shared with `--install`), and the new exe
  starts. A second launch meanwhile finds no first instance and simply
  starts. The data folder is never touched.
- **Not yet: signing.** The checks catch a damaged, partial or wrong
  download; they do not stop someone who can publish releases on the
  repository. Code signing (STYLE.md, still open) closes that.
- **Tests.** `tests/test_update.c` (Linux: tags, a real list of releases
  and planted bad ones, the files); `tests/test_desktop.c` (real Windows:
  `--probe`, the swap at start and on Restart, a download with a wrong
  SHA-256 or an older tag is dropped). The download itself is not run in
  CI: the API's limit per address makes it flaky on shared runners.

## Export (SPEC 12)

Settings "Your data" has **Export…**: a save dialog offers
`Waypoint <today>.csv`, then `WPW_ACT_EXPORT` carries the path to the core
thread, which asks `wp_export_text` and writes it with the host's
`write_file` (`wpw_host_win_write_file`). Every later screen carries the
result (`wpw_snapshot.export_seq`/`export_ok`), and Settings says
"Exported" or "Could not export" until another view is shown. What leaves
the device at all is in `docs/PRIVACY.md`.

## Decisions taken here

- **One C++ file.** The SDK declares Direct2D and DirectWrite for C++ only,
  so `render.cpp` is the glue, compiled without exceptions or RTTI; all
  layout is in C (`ui.c`), and so is everything else.
- **Fields are native edit controls.** A click on a field puts a Win32
  `EDIT` over it: typing, IME, clipboard and the field's own undo come
  from Windows, and each change is reported as input (0.7). The rest is
  drawn.
- **Bundled fonts from the exe.** Figtree and Fraunces are resources,
  loaded with DirectWrite's in-memory loader (Windows 10 1803 or later);
  without it the shell falls back to Segoe UI and Georgia.
- **The design decides** (Davy, 2026-12-09): the canvas's layout and
  features are followed, the To-do list beside the day and the "3 days"
  and "Agenda" views included. Those three wait for a core change that
  puts the To-do list and three days on one screen; until then the
  sidebar button opens To-do as a view. Settings, which the canvas does
  not show, is the button at the right of the bar. The task view and the
  panel open on the right, as on the canvas's "Day" board.
- **Hidden for the early build** (PLAN): the timer controls and the large
  timer display, and the question of 6.5. The note of 8.5 and its two
  controls are drawn when the screen has them.
- **Folder changes** (1.8). The core thread puts the folder its host last
  listed (every read pass lists the shared folder) into each screen as
  `watch_folder`; the UI thread arms a `FindFirstChangeNotification` on it
  and waits for it in its event loop (`MsgWaitForMultipleObjectsEx`, one
  handle, WIN-5). A change starts a 250 ms timer that each further change
  restarts, so a burst (a sync tool's temp file, then its rename) is one
  `WPW_ACT_FOLDER_CHANGED`. The 30-second pass stays: it covers missed
  notifications and network folders. The app's own appends trigger the
  watch too: one cheap extra pass after an edit.
- **Shown at the first screen.** The window stays hidden until the first
  screen that is not an exit screen, so a second process that the core
  sends away (1.13) never shows anything.
- **One process per install** (1.13, Davy 2026-12-09: a second launch
  brings the running window to the front). Before any window, a named
  mutex `Local\Waypoint-<key>` (FNV-1a of the app-private directory,
  case-folded) is taken; if it exists, the other process's window (found by
  class and a window property carrying the key) is restored and brought
  forward, and the process exits 0. The lock file stays the truth; the
  mutex is only the fast path.
- **Window place** (Davy 2026-12-09: a file in app-private storage, 1.2
  amended). `Waypoint\window` holds `x y w h maximized` (the normal
  rectangle, workspace coordinates), saved at the end of a move or resize,
  on maximize and restore, at sign-out and on close, never by `--smoke`.
  It is used only when a monitor still shows that rectangle; a size below
  the window's minimum is raised to it; anything damaged gives the default.
- **Install** (Davy 2026-12-09). `--install` copies the running exe to
  `%LOCALAPPDATA%\Programs\Waypoint\Waypoint.exe` and makes Start Menu and
  Startup shortcuts to it, both with the AppUserModelID `DavySc.Waypoint`
  (the process sets the same id, so a pinned taskbar button keeps
  working). From a newer zip it updates: the installed exe, even while it
  runs, is renamed `Waypoint.old.exe` (deleted at the next start) and the
  new one copied in. `--uninstall` removes the shortcuts and the exe and
  never the app-private directory, which holds the data. Tests use the
  hidden `--install-root DIR` and `--data DIR` so they touch nothing of the
  user's.
- **Theme** light by default; the sun or moon button swaps it and the
  choice is kept in `HKCU\Software\Waypoint` (`Dark`). The title bar and
  the window's edge take the app's background (Windows 11).
- **To-do beside the day, and Day / 3 days / Agenda** (Davy 2026-12-09,
  "Yes, beside the day"; the design decides). The Day screen carries the
  To-do list, shown in a sidebar on the left (docked when it fits, else a
  drawer over the day: `fit.h`); its cards have no tick, as in the design.
  The view switch lays out the Day screen's days: Day is the one column,
  3 days a column per day (as many as fit), Agenda a row per day with its
  four parts side by side. Which of the three, and whether the sidebar
  shows, are the shell's own choices, kept in `HKCU\Software\Waypoint`
  (`DaysView`, `Sidebar`); `screen_days()` in `ui.c` is the one place that
  reads the screen's days. The design's "Suggested tasks" (SPEC 4.5) are
  drawn under the To-do list (at the sidebar's foot when there is room):
  heading, "From your own history", a refresh button for "Show other
  suggestions", and the page of three with a + / check button each (3.11).
- **Task view and adding tasks as Davy's reference** (2026-12-10; the
  canvas draws no Windows task view). The task view: a close button; the
  title on a card with the task's icon, which opens the icon menu (10.6);
  "Done" and the card's texts; a card of rows (Time of day, Date, Duration,
  Start time when on a day, Priority) whose choices open in menus drawn
  over the pane (`wpw_menu`): Time of day is "To-do" or a part of the
  task's day (3.6), Date a month of days (3.6, in the task's part, or
  Anytime from To-do) with "No date"; the steps on a card of their own
  (tick, title, grip, remove, "Add a step"); "Delete task". A click outside
  an open menu only closes it; Esc closes it too. A card's step text
  ("k/n") is drawn on its own row after a bar, as on the canvas. Parts
  have no "Add a task" row (the canvas has none): on hover a "+" shows on
  the line between two cards and under the last, and "Nothing planned" is
  one too; a click puts the part's create field (3.2) at that spot. Enter
  there creates the task and then drops it before the card below
  (`create_before` in `core_thread.c`: 3.2 then 3.6 in its own part,
  which writes only `pos`, so no undo is offered).
- **Steps on cards and step icons** (10.7, 3.8; core PR 57). A card with a
  fold control has a strip at its foot: the bar, "k/n" and a chevron, the
  whole strip being the control. Unfolded, each step is a row above the
  strip: its icon (tinted as a task's), its title, its tick. In the task
  view each step's icon sits beside its tick and opens the icon menu for
  that step (`WPW_MENU_STEP_ICON`, `menu_step`).

## Not done yet

Dragging cards (3.6 by drag; the task view's controls do the same) and
moving steps (3.8); the large timer
display and Start/Stop (with M5); design tokens generated from one file
(STACK.md); keyboard navigation between controls.

## Resizing

The window draws inside `WM_SIZE` (`RedrawWindow` with `RDW_UPDATENOW`), so
during a live resize the frame and the content move together; the class
background brush is the theme's background, which is what Windows shows in
a strip a resize uncovers before the app drew it; the render target presents
without waiting for the vertical blank (the window manager composes anyway);
text measurements are remembered (`render.cpp`, a 4096-slot table), since a
layout at every step of a drag measures the same texts again. What shows at
which width is `fit.h`'s four rules; the design draws only 1280 and 1600.
